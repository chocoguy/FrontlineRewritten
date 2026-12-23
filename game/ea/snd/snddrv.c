#include "ea/snd/snddrv.h"
#include "ea/snd/spktplay.h"
#include "audio/Placement.h"
#include "frontline/sound.h"
#include <string.h>

// The driver over the native mixer, which runs on the output device's thread:
// the library's voices are the mixer's, by number. The library itself ticks 100
// times a second on a thread of its own, woken by the sound's clock.

SNDDRV snddrv;

// Gains move over 5 ms, and a stopped sound fades out in 2 (1/32000 s). A stream
// takes packets while it has room for the longest (they have about 1,500
// samples), so it holds 4,000 to 8,000 samples: 90 ms at the least.
enum { GAIN_RAMP = 160, STOP_RAMP = 64, STREAM_ROOM = 4096 };

// The samples' formats (SNDVOICE::unk_0x1E); PCM16 is anything else, and only in streams.
enum { FORMAT_XA = 10, FORMAT_ADPCM = 0x12 };

void SNDDRV_dmcallback(u32 req);

static NativeRoom room;  // the mixer's (audio/Surroundings.h)

static inline CHANPUB* chanpub(int voice) {
    return &sndgs.voices[voice];
}

// Takes a free transfer slot (or reuses `slot`) and queues the transfer to ARAM.
static inline void postdma(int slot, u32 priority, u32 src, u32 dst, u32 len) {
    BOOL old = OSDisableInterrupts();
    u32 owner;
    if (slot == -1) {
        owner = snddrv.dmaId;
        BOOL old2 = OSDisableInterrupts();
        for (slot = 0; slot < 64; slot++) {
            if (snddrv.dma[slot].id == -1) {
                break;
            }
        }
        snddrv.dma[slot].id = owner;
        OSRestoreInterrupts(old2);
        owner = snddrv.dmaId;
        snddrv.dma[slot].priority = priority;
        snddrv.dma[slot].src = src;
        snddrv.dma[slot].dst = dst;
        snddrv.dma[slot].len = (len + 31) & ~31;
        snddrv.dma[slot].time = sndgs.serverTicks;
    } else {
        owner = snddrv.dma[slot].id;
    }
    ARQPostRequest(&snddrv.dma[slot].req, owner, ARQ_TYPE_MRAM_TO_ARAM, priority, src, dst, (len + 31) & ~31,
                   SNDDRV_dmcallback);
    OSRestoreInterrupts(old);
    snddrv.dmaId++;
}

void SNDDRV_dmcallback(u32 req) {
    ARQRequest* r = ADDR_TO_PTR(ARQRequest, req);
    for (int i = 0; i < 64; i++) {
        if (snddrv.dma[i].id == (s32)r->owner) {
            snddrv.dma[i].id = -1;
            return;
        }
    }
}

// The sound's clock (an interrupt).
static void SNDDRV_tick() {
    snddrv.ticks++;
    OSWakeupThread(&snddrv.queue);
}

static void SNDDRV_thread(void*) {
    for (;;) {
        BOOL old = OSDisableInterrupts();
        while (snddrv.ticks == 0) {
            OSSleepThread(&snddrv.queue);
        }
        snddrv.ticks--;
        OSRestoreInterrupts(old);
        SNDI_mutexlock();
        SNDSYSI_100hzserver();
        SNDI_mutexunlock();
    }
}

int SNDPLATFORM_outputcaps() {
    SNDSYSOPTS* o = &sndgs.opts;
    o->hw.maxSwVoices = 0;
    o->hw.maxHwVoices = NATIVE_SOUND_VOICES;
    o->hw.unk_0x0 = 32000;
    o->hw.unk_0x2 = 32000;
    o->hw.minSpeakers = 1;
    o->hw.maxSpeakers = 3;
    o->caps.unk_0x29[1] = 1;
    // The patches name a render mode, the DSP's (0x200) or EA's CPU mixer's (4). One mixer plays both.
    o->hw.numRenderModes = 2;
    o->hw.renderModes[0] = 0x220;
    o->hw.renderModes[1] = 0x24;
    o->caps.numRenderModes = 2;
    o->caps.renderModes[0] = 0x220;
    o->caps.renderModes[1] = 0x24;
    o->caps.numSwVoices = 0;
    o->caps.numHwVoices = NATIVE_SOUND_VOICES;
    o->caps.maxPacketPlayers = 8;
    o->caps.rate = 32000;
    o->caps.speakers = 2;
    o->caps.initAram = 1;
    u32 base = ARGetBaseAddress() + 0x100;
    o->caps.aramBase = base;
    // Rewritten: everything below the animation pool, the top 8 MB (game/anim/
    // AnimDatabase.cpp): 8 MB on the console's 16, 56 on the port's 64.
    o->caps.aramSize = (ARGetSize() - 0x800000) - base;
    o->caps.unk_0x14 = 10;
    *(u32*)&o->caps.speakerAz[0][0] = 0;
    o->caps.speakerAz[1][0] = 0x4000;
    o->caps.speakerAz[1][1] = 0xC000;
    o->caps.speakerAz[2][0] = 0x4000;
    o->caps.speakerAz[2][1] = 0x8000;
    o->caps.speakerAz[2][2] = 0xC000;
    return 0;
}

// Clamps the requested setup to the hardware. Once running only the current setup is kept.
int SNDPLATFORM_outputset() {
    SNDSYSCAPS caps = sndgs.opts.caps;
    if (sndgs.inited) {
        sndgs.opts.caps = sndgs.caps;
    }
    caps.rate = 32000;
    if (caps.speakers < sndgs.opts.hw.minSpeakers) {
        caps.speakers = sndgs.opts.hw.minSpeakers;
    }
    if (caps.speakers > sndgs.opts.hw.maxSpeakers) {
        caps.speakers = sndgs.opts.hw.maxSpeakers;
    }
    if (caps.numSwVoices > sndgs.opts.hw.maxSwVoices) {
        caps.numSwVoices = sndgs.opts.hw.maxSwVoices;
    }
    if (caps.numHwVoices > sndgs.opts.hw.maxHwVoices) {
        caps.numHwVoices = sndgs.opts.hw.maxHwVoices;
    }
    if (caps.maxPacketPlayers > 32) {
        caps.maxPacketPlayers = 32;
    }
    u8 n = sndgs.opts.caps.unk_0x14;
    if (n < 1) {
        n = 1;
    } else if (n > 200) {
        n = 200;
    }
    sndgs.opts.caps.unk_0x14 = n;
    if (sndgs.inited) {
        return 0;
    }
    sndgs.numVoices = caps.numSwVoices + caps.numHwVoices;
    sndgs.opts.caps = caps;
    return 0;
}

int SNDPLATFORM_init() {
    static int araminited = 0;
    int i;

    if (sndgs.opts.caps.initAram && !araminited) {
        ARInit(NULL, 0);
        ARQInit();
        araminited = 1;
    }
    for (i = 0; i < 64; i++) {
        snddrv.dma[i].id = -1;
    }
    if (sndgs.opts.aramalloc == NULL || sndgs.opts.aramfree == NULL) {
        SNDARAM_init(sndgs.opts.caps.maxBanks + 32);
        SNDARAM_setpool(sndgs.opts.caps.aramBase, sndgs.opts.caps.aramSize);
    }
    memset(snddrv.voices, 0, sizeof(snddrv.voices));
    memset(&room, 0, sizeof(room));
    NativeSoundRoom(&room);
    snddrv.ticks = 0;
    OSCreateThread(&snddrv.thread, (void* (*)(void*))SNDDRV_thread, NULL, snddrv.stack + sizeof(snddrv.stack),
                   sizeof(snddrv.stack), 1, 1);
    OSInitThreadQueue(&snddrv.queue);
    OSResumeThread(&snddrv.thread);
    sndgs.inited = 1;
    NativeSoundClock(SNDDRV_tick);
    return 0;
}

// (The sounds are stopped already: SNDSYS_restore.)
int SNDPLATFORM_restore() {
    NativeSoundClock(NULL);
    NativeSoundRelease();
    SNDARAM_restore();
    while (sndgs.critical) {
        SNDSYS_leavecritical();
    }
    OSCancelThread(&snddrv.thread);
    return 0;
}

// Whether the sound setting is Mono, and how many speakers the pans are for.
static bool mono;
static int speakers = 2;

// The sound's volume and its channels' pans.
static void setgains(int voice, int ramp) {
    CHANPUB* v = chanpub(voice);
    float volume = (float)((s8)v->unk_0x45 * (s8)v->unk_0x53) / (127.0f * 127.0f);
    // A mono sound's azimuth, by where it is and where the player looks now.
    u16 azimuth = 0;
    bool placed = false;
    if (v->channels == 1) {
        SNDDRVVOICE* d = &snddrv.voices[voice];
        placed = frontline::placement::Azimuth(d->event, v->azimuth, &d->place, &azimuth);
        d->azimuth = azimuth;
        frontline::placement::Trace(ramp == 0 ? "starts" : "pans", voice, d->event, v->azimuth, d->place, placed, azimuth,
                                     volume);
    }
    const float gain = snddrv.voices[voice].gain;
    for (int i = 0; i < v->channels; i++) {
        float pan[NATIVE_SPEAKERS] = {0.0f};
        if (mono) {
            pan[NATIVE_SPEAKER_LEFT] = pan[NATIVE_SPEAKER_RIGHT] = 0.75f;
        } else if (v->channels > 1) {
            pan[i == 0 ? NATIVE_SPEAKER_LEFT : NATIVE_SPEAKER_RIGHT] = 1.0f;
        } else if (speakers > 2 && placed) {
            NativeSoundPanAround(azimuth, pan);
        } else {
            // Sounds without a place (the menus', the player's own) are between
            // left and right, not in the center speaker.
            s16 vols[4];
            SNDI_aztospkrvol(azimuth, vols);
            pan[NATIVE_SPEAKER_RIGHT] = vols[0] / 32767.0f;
            pan[NATIVE_SPEAKER_LEFT] = vols[1] / 32767.0f;
        }
        NativeSoundVolume(v->chanVoice[i], volume * gain, ramp);
        NativeSoundPan(v->chanVoice[i], pan, ramp);
    }
}

// Every sound's pans again, for other speakers.
static void repan() {
    speakers = NativeSoundSpeakers();
    for (int i = 0; i < sndgs.numVoices; i++) {
        if (snddrv.voices[i].active && snddrv.voices[i].channel == 0) {
            setgains(i, GAIN_RAMP);
        }
    }
}

void SNDDRV_setoutput(bool one, bool surround) {
    mono = one;
    NativeSoundSurround(surround);
    if (sndgs.inited) {
        repan();
    }
}

// What the walls and the distance do to a sound; whether its volume is another.
static bool muffle(int voice, int ramp) {
    CHANPUB* v = chanpub(voice);
    SNDDRVVOICE* d = &snddrv.voices[voice];
    const frontline::surroundings::Air air = frontline::placement::Through(d->event);
    if (ramp == 0 || air.cutoff > d->cutoff * 1.02f || air.cutoff < d->cutoff * 0.98f) {
        d->cutoff = air.cutoff;
        for (int i = 0; i < v->channels; i++) {
            NativeSoundTone(v->chanVoice[i], air.cutoff, ramp);
        }
    }
    const float echo = frontline::placement::Echo(d->event);
    if (echo > d->echo * 1.05f || echo < d->echo * 0.95f) {
        d->echo = echo;
        for (int i = 0; i < v->channels; i++) {
            NativeSoundSend(v->chanVoice[i], echo, ramp);
        }
    }
    const float gain = air.gain * frontline::placement::Boost(d->event);
    if (ramp == 0 || gain > d->gain * 1.02f || gain < d->gain * 0.98f) {
        d->gain = gain;
        return true;
    }
    return false;
}

// The room the player is in, when it has changed.
static void setroom() {
    NativeRoom now = frontline::surroundings::Room();
    now.mono = mono;
    if (now.level > room.level * 1.02f || now.level < room.level * 0.98f || now.decay > room.decay * 1.02f ||
        now.decay < room.decay * 0.98f || now.size != room.size || now.mono != room.mono) {
        room = now;
        NativeSoundRoom(&room);
    }
}

static void muffle() {
    for (int i = 0; i < sndgs.numVoices; i++) {
        SNDDRVVOICE* d = &snddrv.voices[i];
        if (d->active && d->event >= 0 && d->channel == 0 && muffle(i, 2 * GAIN_RAMP)) {
            setgains(i, 2 * GAIN_RAMP);
        }
    }
}

// Turns the sounds that stay where they are as the player turns and moves.
static void turnsounds() {
    for (int i = 0; i < sndgs.numVoices; i++) {
        SNDDRVVOICE* d = &snddrv.voices[i];
        if (d->active && d->event >= 0 && chanpub(i)->channels == 1) {
            u16 azimuth;
            frontline::placement::Azimuth(d->event, chanpub(i)->azimuth, &d->place, &azimuth);
            s16 moved = (s16)(azimuth - d->azimuth);
            if (moved > 64 || moved < -64) {  // a third of a degree
                setgains(i, GAIN_RAMP);
            }
        }
    }
}

// Keeps a stream's channels fed (`voice` is its first). They take their packets
// together: the player frees one when the last channel (its master) asks for
// the next.
static void feedstream(int voice) {
    CHANPUB* v = chanpub(voice);
    const SNDDRVVOICE* d = &snddrv.voices[voice];
    int i;
    for (;;) {
        int space = NativeSoundSpace(voice);
        for (i = 1; i < v->channels; i++) {
            int other = NativeSoundSpace(v->chanVoice[i]);
            space = other < space ? other : space;
        }
        if (space < STREAM_ROOM) {
            break;
        }
        int any = 0;
        for (i = 0; i < v->channels; i++) {
            int samples = 0;
            int flag;
            int data = SNDPKTPLAYI_get(d->player, i, &samples, &flag);
            if (data != 0 && data != -1) {
                NativeSoundFeed(v->chanVoice[i], ADDR_TO_PTR(u8, data), samples, d->xa);
                any = 1;
            }
        }
        if (!any) {
            break;
        }
    }
    for (i = 0; i < v->channels; i++) {
        SNDDRVVOICE* c = &snddrv.voices[v->chanVoice[i]];
        int played = NativeSoundPosition(v->chanVoice[i]);
        if (played > c->freed) {
            SNDPKTPLAYI_freeframes(d->player, i, played - c->freed);
            c->freed = played;
        }
    }
}

// Each tick: feeds the streams, and frees the voices whose sound has ended.
void iSNDserve() {
    if (NativeSoundSpeakers() != speakers) {
        repan();  // another device, or the setting has taken hold
    }
    for (int i = 0; i < sndgs.numVoices; i++) {
        SNDDRVVOICE* d = &snddrv.voices[i];
        if (!d->active) {
            continue;
        }
        if (d->player >= 0) {
            if (d->channel == 0) {
                feedstream(i);
            }
        } else if (NativeSoundEnded(i)) {
            d->active = false;
            SNDVOICEI_free(i);
        } else if (d->stopAt != 0 && (s32)(sndgs.serverTicks - d->stopAt) >= 0) {
            SNDPLATFORM_stop(i);
        }
    }
    SNDPKTPLAYI_flushcallbackdata();
    turnsounds();
    muffle();
    setroom();
}

// Any voice plays any sound.
void SNDPLATFORM_getvoicerange(int, int* lo, int* hi) {
    *lo = 0;
    *hi = sndgs.numVoices;
}

// Points the timbre's ARAM address at where its bank's samples were put.
int SNDPLATFORM_asyncresolvetimbre(SNDIPATCHHEADER* header, char* aram, int* state) {
    if (*state == 0) {
        *state = header->offset[0];
    }
    *header->aramAddr = (s32)PTR_TO_ADDR(aram) + (header->offset[0] - *state);
    return 0;
}

static double rateof(const CHANPUB* v) {
    return (double)v->rate * v->pitchMult2 / 4096.0;
}

static void begin(int voice, int channel, int player, const NativeSound* sound, int late) {
    SNDDRVVOICE* d = &snddrv.voices[voice];
    memset(d, 0, sizeof(*d));
    d->active = true;
    d->player = player;
    d->channel = channel;
    d->event = frontline::placement::g_running;
    d->place = -1;
    d->gain = 1.0f;
    d->cutoff = NATIVE_SOUND_OPEN;
    d->late = late;
    NativeSoundStart(voice, sound);
}

int SNDPLATFORM_playtimbre(SNDIPATCHHEADER* header, void* bank, int voice, int, int, int, int) {
    CHANPUB* v = chanpub(voice);
    v->rate = header->rate;
    v->endFrame = header->samples;
    v->channels = header->channels;
    // From far off: silence first, at the sound's own rate.
    const int late = (int)(frontline::placement::Delay(frontline::placement::g_running) * 100.0f + 0.5f);
    for (int i = 0; i < v->channels; i++) {
        NativeSound sound;
        memset(&sound, 0, sizeof(sound));
        sound.samples = header->samples;
        sound.loopStart = sound.loopEnd = -1;
        sound.rate = rateof(v);
        sound.start = -(int)(late * 0.01 * sound.rate);
        if (v->unk_0x1E == FORMAT_ADPCM) {
            // In ARAM, the channels one after the other.
            sound.format = NATIVE_SOUND_ADPCM;
            sound.data = (const u8*)NativeSoundMemory(*header->aramAddr) + (u32)(header->samples + 13) / 14 * 8 * i;
            memcpy(sound.coefs, header->adpcm[i], sizeof(sound.coefs));
            if (header->loopEnd > 0) {
                sound.loopStart = header->loopStart;
                sound.loopEnd = header->loopEnd;
                memcpy(sound.loopHistory, header->adpcmLoop[i], sizeof(sound.loopHistory));
            }
        } else if (v->unk_0x1E == FORMAT_XA) {
            sound.format = NATIVE_SOUND_XA;
            sound.data = (const u8*)bank + header->offset[i];
        } else {
            return -9;  // no bank on the disc has another (tools/audio.py)
        }
        begin(v->chanVoice[i], i, -1, &sound, late);
    }
    muffle(voice, 0);
    setgains(voice, 0);
    return 0;
}

int SNDPLATFORM_packetoverhead() {
    return 0;
}

int SNDPLATFORM_packetplaycreate(int, void*) {
    return 0;
}

int SNDPLATFORM_packetplay(int player, int voice, int, int, int, int, SNDSAMPLEFORMAT* format, void**) {
    CHANPUB* v = chanpub(voice);
    v->rate = format->rate;
    v->endFrame = 0;
    v->channels = format->channels;
    for (int i = 0; i < v->channels; i++) {
        NativeSound sound;
        memset(&sound, 0, sizeof(sound));
        sound.format = NATIVE_SOUND_STREAM;
        sound.loopStart = sound.loopEnd = -1;
        sound.rate = rateof(v);
        begin(v->chanVoice[i], i, player, &sound, 0);
        snddrv.voices[v->chanVoice[i]].xa = format->unk_0x3 == FORMAT_XA;
    }
    muffle(voice, 0);
    setgains(voice, 0);
    return 0;
}

int SNDPLATFORM_packetplaydestroy(int player) {
    for (int i = 0; i < sndgs.numVoices; i++) {
        SNDDRVVOICE* d = &snddrv.voices[i];
        if (d->active && d->player == player) {
            d->active = false;
            NativeSoundStop(i, STOP_RAMP);
        }
    }
    return 0;
}

int SNDPLATFORM_outputlatency() {
    return -15;
}

void SNDPLATFORM_setvol(int voice) {
    setgains(voice, GAIN_RAMP);
}

void SNDPLATFORM_setdrylevel(int voice) {
    setgains(voice, GAIN_RAMP);
}

void SNDPLATFORM_set3dpos(int voice) {
    setgains(voice, GAIN_RAMP);
}

int SNDPLATFORM_setpitch(int voice) {
    CHANPUB* v = chanpub(voice);
    for (int i = 0; i < v->channels; i++) {
        NativeSoundRate(v->chanVoice[i], rateof(v));
    }
    return 0;
}

// The sample a bank's sound is at; -1 for a stream.
int SNDPLATFORM_getcurframe(int voice) {
    const SNDDRVVOICE* d = &snddrv.voices[voice];
    return d->active && d->player < 0 ? NativeSoundPosition(voice) : -1;
}

// A sound that started late stops as late, so bursts and tails keep their
// length: the voice stays taken till then. A second stop is at once.
int SNDPLATFORM_stop(int voice) {
    CHANPUB* v = chanpub(voice);
    SNDDRVVOICE* first = &snddrv.voices[voice];
    if (first->active && first->late > 0 && first->stopAt == 0) {
        first->stopAt = sndgs.serverTicks + first->late;
        if (first->stopAt == 0) {
            first->stopAt = 1;
        }
        return 0;
    }
    for (int i = 0; i < v->channels; i++) {
        SNDDRVVOICE* d = &snddrv.voices[v->chanVoice[i]];
        if (d->active) {
            d->active = false;
            NativeSoundStop(v->chanVoice[i], STOP_RAMP);
            SNDVOICEI_free(v->chanVoice[i]);
        }
    }
    return 0;
}

void SNDDRV_stopnow(int handle) {
    SNDstop(handle);
    SNDstop(handle);
}

void* SNDPLATFORM_memalloc(int type, int size) {
    size = (size + 31) & ~31;
    if (sndgs.opts.aramalloc != NULL) {
        return ADDR_TO_PTR(void, sndgs.opts.aramalloc(size));
    }
    return ADDR_TO_PTR(void, SNDARAM_alloc(size));
}

int SNDPLATFORM_memfree(int type, unsigned int addr) {
    if (sndgs.opts.aramfree != NULL) {
        sndgs.opts.aramfree(addr);
        return 0;
    }
    SNDARAM_free(addr);
    return 0;
}

// Queues a transfer to ARAM. Returns its handle.
int SNDPLATFORM_download(int type, void* src, void* dest, int size) {
    DCFlushRange(src, size);
    int handle = snddrv.dmaId;
    postdma(-1, ARQ_PRIORITY_LOW, (u32)PTR_TO_ADDR(src), (u32)PTR_TO_ADDR(dest), size);
    return handle;
}

// 1 once the transfer is done; a transfer pending for over two seconds is queued again.
int SNDPLATFORM_downloadcomplete(int handle) {
    BOOL old = OSDisableInterrupts();
    for (int i = 0; i < 64; i++) {
        if (snddrv.dma[i].id != -1 && snddrv.dma[i].id == handle) {
            if (sndgs.serverTicks - snddrv.dma[i].time > 200) {
                OSRestoreInterrupts(old);
                BOOL old2 = OSDisableInterrupts();
                for (int j = 0; j < 64; j++) {
                    if (snddrv.dma[j].id == handle) {
                        ARQRemoveRequest(&snddrv.dma[j].req);
                        postdma(j, snddrv.dma[j].priority, snddrv.dma[j].src, snddrv.dma[j].dst, snddrv.dma[j].len);
                    }
                }
                OSRestoreInterrupts(old2);
            } else {
                OSRestoreInterrupts(old);
            }
            return 0;
        }
    }
    OSRestoreInterrupts(old);
    return 1;
}

void SNDI_mutexalloc() {
    OSInitMutex(&snddrv.mutex);
}

void SNDI_mutexfree() {
}

void SNDI_mutexlock() {
    OSLockMutex(&snddrv.mutex);
}

void SNDI_mutexunlock() {
    OSUnlockMutex(&snddrv.mutex);
}
