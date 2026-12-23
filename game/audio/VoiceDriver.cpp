#include "audio/VoiceDriver.h"

#include <string.h>

#include "ea/snd/spktplay.h"

namespace frontline {
namespace voices {

namespace {

// Gains move over 5 ms, and a stopped sound fades out in 2. A stream takes
// packets while it has room for the longest (they have about 1,500 samples),
// so it holds 4,000 to 8,000 samples: 90 ms at the least.
enum { kGainRamp = 160, kStopRamp = 64, kStreamRoom = 4096 };

struct VoiceState {
    bool active;    // started and not yet stopped or freed
    s8 player;      // the packet player feeding it, or -1
    u8 channel;     // which of its sound's channels it plays
    bool xa;        // a stream's packets are EA-XA, not PCM16
    int freed;      // a stream's samples given back to its player
};
VoiceState s_voices[NATIVE_SOUND_VOICES];
bool s_starting;

inline SNDVOICE* Voice(int voice) { return &sndgs.voices[voice]; }

// The library's per-speaker volumes (SNDI_aztospkrvol) as the mixer's speakers:
// right, left, or with three right, behind, left.
void ToSpeakers(const f32 vols[3], float pan[NATIVE_SPEAKERS]) {
    memset(pan, 0, sizeof(float) * NATIVE_SPEAKERS);
    pan[NATIVE_SPEAKER_RIGHT] = vols[0];
    if (sndgs.opts.caps.speakers == 3) {
        pan[NATIVE_SPEAKER_BACK_LEFT] = pan[NATIVE_SPEAKER_BACK_RIGHT] = vols[1] * 0.70710678f;
        pan[NATIVE_SPEAKER_LEFT] = vols[2];
    } else {
        pan[NATIVE_SPEAKER_LEFT] = vols[1];
    }
}

double RateOf(const SNDVOICE* v) { return (double)v->rate * v->pitchMult2 / 4096.0; }

// Keeps a stream's channels fed. They take their packets together: the player
// frees one when the last channel (its master) asks for the next.
void FeedStream(int voice) {
    SNDVOICE* v = Voice(voice);
    const VoiceState& s = s_voices[voice];
    for (;;) {
        int space = NativeSoundSpace(voice);
        for (int i = 1; i < v->channels; i++) {
            const int other = NativeSoundSpace(v->chanVoice[i]);
            space = other < space ? other : space;
        }
        if (space < kStreamRoom) {
            break;
        }
        bool any = false;
        for (int i = 0; i < v->channels; i++) {
            int samples = 0;
            int flag;
            const int data = SNDPKTPLAYI_get(s.player, i, &samples, &flag);
            if (data != 0 && data != -1) {
                NativeSoundFeed(v->chanVoice[i], ADDR_TO_PTR(u8, data), samples, s.xa);
                any = true;
            }
        }
        if (!any) {
            break;
        }
    }
    for (int i = 0; i < v->channels; i++) {
        VoiceState& c = s_voices[v->chanVoice[i]];
        const int played = NativeSoundPosition(v->chanVoice[i]);
        if (played > c.freed) {
            SNDPKTPLAYI_freeframes(c.player, i, played - c.freed);
            c.freed = played;
        }
    }
}

void Begin(int voice, int channel, const NativeSound& sound) {
    VoiceState& s = s_voices[voice];
    memset(&s, 0, sizeof(s));
    s.active = true;
    s.player = -1;
    s.channel = channel;
    NativeSoundStart(voice, &sound);
}

void SetGains(int voice, int ramp) {
    SNDVOICE* v = Voice(voice);
    const float volume = (float)((s8)v->unk_0x45 * (s8)v->unk_0x53) / (127.0f * 127.0f);
    for (int i = 0; i < v->channels; i++) {
        const int c = v->chanVoice[i];
        const s16* from = snddrv.voices[c].vols;
        const f32 vols[3] = {from[0] / 32767.0f, from[1] / 32767.0f, from[2] / 32767.0f};
        float pan[NATIVE_SPEAKERS];
        ToSpeakers(vols, pan);
        NativeSoundVolume(c, volume, ramp);
        NativeSoundPan(c, pan, ramp);
    }
}

// The sample an ADPCM address (in nibbles from the sound's start) stands for.
int SampleAt(int nibble) { return nibble / 16 * 14 + nibble % 16 - 2; }

}  // namespace

void Init() {
    memset(s_voices, 0, sizeof(s_voices));
    s_starting = false;
}

int Play(SNDIPATCHHEADER* header, void* bank, int voice) {
    SNDVOICE* v = Voice(voice);
    const u32 stride = (u32)(header->samples + 13) / 14 * 8;  // ADPCM channels follow each other
    for (int i = 0; i < v->channels; i++) {
        NativeSound sound;
        memset(&sound, 0, sizeof(sound));
        sound.samples = header->samples;
        sound.loopStart = sound.loopEnd = -1;
        sound.rate = RateOf(v);
        if (v->unk_0x1E == 0x12) {
            sound.format = NATIVE_SOUND_ADPCM;
            sound.data = (const u8*)NativeSoundMemory(*header->aramAddr) + stride * i;
            memcpy(sound.coefs, header->adpcm[i], sizeof(sound.coefs));
            if (header->loopEnd > 0) {
                sound.loopStart = header->loopStart;
                sound.loopEnd = header->loopEnd;
                memcpy(sound.loopHistory, header->adpcmLoop[i], sizeof(sound.loopHistory));
            }
        } else if (v->unk_0x1E == 10) {
            sound.format = NATIVE_SOUND_XA;
            sound.data = (const u8*)bank + header->offset[i];
        } else {
            return -9;  // the disc's banks have no other (tools/audio.py)
        }
        Begin(v->chanVoice[i], i, sound);
    }
    SNDPLATFORM_set3dpos(voice);
    SetGains(voice, 0);
    return 0;
}

int PlayPackets(int player, int voice, SNDSAMPLEFORMAT* format) {
    SNDVOICE* v = Voice(voice);
    for (int i = 0; i < format->channels; i++) {
        NativeSound sound;
        memset(&sound, 0, sizeof(sound));
        sound.format = NATIVE_SOUND_STREAM;
        sound.loopStart = sound.loopEnd = -1;
        sound.rate = RateOf(v);
        Begin(v->chanVoice[i], i, sound);
        s_voices[v->chanVoice[i]].player = player;
        s_voices[v->chanVoice[i]].xa = format->unk_0x3 == 10;
    }
    SNDPLATFORM_set3dpos(voice);
    SetGains(voice, 0);
    return 0;
}

void SetGains(int voice) { SetGains(voice, kGainRamp); }

void SetRate(int voice) {
    SNDVOICE* v = Voice(voice);
    for (int i = 0; i < v->channels; i++) {
        NativeSoundRate(v->chanVoice[i], RateOf(v));
    }
}

int Position(int voice) {
    const VoiceState& s = s_voices[voice];
    return s.active && s.player < 0 ? NativeSoundPosition(voice) : -1;
}

void Stop(int voice) {
    SNDVOICE* v = Voice(voice);
    for (int i = 0; i < v->channels; i++) {
        const int c = v->chanVoice[i];
        if (s_voices[c].active) {
            s_voices[c].active = false;
            NativeSoundStop(c, kStopRamp);
            SNDVOICEI_free(c);
        }
    }
}

void Serve() {
    for (int i = 0; i < sndgs.numVoices; i++) {
        VoiceState& s = s_voices[i];
        if (!s.active) {
            continue;
        }
        if (s.player >= 0) {
            if (s.channel == 0) {
                FeedStream(i);
            }
        } else if (NativeSoundEnded(i)) {
            s.active = false;
            SNDVOICEI_free(i);
        }
    }
    SNDPKTPLAYI_flushcallbackdata();
}

// Both mixers ---------------------------------------------------------------------

void MirrorDspStart(int voice, AXVPB* p, u32 current, u32 loop, u32 end, bool loops) {
    if (p->pb.addr.format != 0) {
        return;
    }
    NativeSound sound;
    memset(&sound, 0, sizeof(sound));
    const u32 base = current - 2;  // past the first block's header
    sound.format = NATIVE_SOUND_ADPCM;
    sound.data = NativeSoundMemory(base / 2);
    sound.start = -2;  // the DSP's resampler starts from two samples of silence
    const int last = SampleAt((int)(end - base));
    sound.samples = last + 1;
    sound.loopStart = loops ? SampleAt((int)(loop - base)) : -1;
    sound.loopEnd = loops ? last : -1;
    memcpy(sound.coefs, p->pb.adpcm.a, sizeof(sound.coefs));
    sound.loopHistory[0] = (s16)p->pb.adpcmLoop.loop_yn1;
    sound.loopHistory[1] = (s16)p->pb.adpcmLoop.loop_yn2;
    sound.rate = (p->pb.src.ratioHi << 16 | p->pb.src.ratioLo) * 32000.0 / 65536.0;
    NativeSoundStart(voice, &sound);
}

void MirrorDspRate(int voice, AXVPB* p) {
    NativeSoundRate(voice, (p->pb.src.ratioHi << 16 | p->pb.src.ratioLo) * 32000.0 / 65536.0);
}

// The DSP holds `from` for the first frame and adds delta after each of a
// server tick's 320; the mixer moves before each.
void MirrorDspVolume(int voice, int from, int delta) {
    NativeSoundVolume(voice, (from - delta) / 32768.0f, 0);
    NativeSoundVolume(voice, (from + 319 * delta) / 32768.0f, 320);
}

void MirrorDspPan(int voice, const int from[3], const int delta[3]) {
    f32 a[3], b[3];
    float pan[NATIVE_SPEAKERS];
    for (int i = 0; i < 3; i++) {
        a[i] = (from[i] - delta[i]) / 32768.0f;
        b[i] = (from[i] + 319 * delta[i]) / 32768.0f;
    }
    ToSpeakers(a, pan);
    NativeSoundPan(voice, pan, 0);
    ToSpeakers(b, pan);
    NativeSoundPan(voice, pan, 320);
}

void MirrorCpuStart(int voice, SNDIPATCHHEADER* header, void* bank, int channel) {
    NativeSound sound;
    memset(&sound, 0, sizeof(sound));
    sound.format = NATIVE_SOUND_XA;
    sound.data = (const u8*)bank + header->offset[channel];
    sound.samples = header->samples;
    sound.loopStart = sound.loopEnd = -1;
    sound.rate = 32000;
    NativeSoundStart(voice, &sound);
}

void MirrorCpuStream(int voice) {
    NativeSound sound;
    memset(&sound, 0, sizeof(sound));
    sound.format = NATIVE_SOUND_STREAM;
    sound.start = -4;  // EA's resampler puts its history first once it has run dry, as at a start
    sound.loopStart = sound.loopEnd = -1;
    sound.rate = 32000;
    NativeSoundStart(voice, &sound);
}

void MirrorCpuRate(int voice, u32 pitch) { NativeSoundRate(voice, pitch * 32000.0 / 65536.0); }

void MirrorStarting(bool starting) { s_starting = starting; }

void MirrorCpuGains(int voice, const f32 gains[3]) {
    float pan[NATIVE_SPEAKERS];
    ToSpeakers(gains, pan);
    NativeSoundVolume(voice, 1.0f, 0);
    // EA's ramp is 16 frames, each 1/17 of the way, then all of it.
    NativeSoundPan(voice, pan, s_starting ? 0 : 17);
}

void MirrorPacket(int player, int channel, const u8* data, int samples, bool xa) {
    if (Mirroring() && data != NULL && sndpps.players[player] != NULL) {
        const int v = SNDVOICEI_get(sndpps.players[player]->voice);
        if (v >= 0) {
            NativeSoundFeed(Voice(v)->chanVoice[channel], data, samples, xa);
        }
    }
}

}  // namespace voices
}  // namespace frontline
