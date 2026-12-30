// See engine.h. Also the game's calls (frontline/sound.h).
//
// - FRONTLINE_AUDIO_TRACE=1 prints each voice's start.
// - FRONTLINE_AUDIO_LOG=1 prints a line a second on the sound's health: how
//   many voices ran, how far over full scale the mix went and how hard the
//   limiter turned it down; how long new sounds waited for the mixer; and how
//   the device asked: the longest wait between two buffers, the longest one
//   took to mix. A buffer that takes longer to mix than to play is a gap.
// - FRONTLINE_AUDIO_DUMP=<file.wav> records what is played (16 bits, at the
//   device's rate), headless too: in stereo, or with FRONTLINE_SPEAKERS=6 all
//   of 5.1's channels.
// - FRONTLINE_SPEAKERS=6 without a device (headless): the output has 5.1, so
//   the Surround setting uses it.
// - FRONTLINE_REVERB=only plays the room's echoes without the sounds themselves.
// - FRONTLINE_1999_RATES=<Hz>,<Hz> are 1999 mode's low rates: of sounds and
//   speech, and of streams (music, long dialogue, films). 11025,18900.
// - FRONTLINE_LIMITER=off clips instead, for comparison.

#include "engine.h"

#include <os/lock.h>
#include <time.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

#include "master.h"
#include "mixer.h"

namespace frontline::sound {

namespace {

constexpr int kBlock = 512;
constexpr int kStalled = kTicksPerSecond / 5;  // ticks without a buffer before the clock takes over

os_unfair_lock g_lock = OS_UNFAIR_LOCK_INIT;
struct Locked {
    Locked() { os_unfair_lock_lock(&g_lock); }
    ~Locked() { os_unfair_lock_unlock(&g_lock); }
};

// In static memory: operator new on a game thread may be the game's.
alignas(Mixer) unsigned char g_storage[sizeof(Mixer)];
Mixer* g_mixer;
bool g_device;

// Under the lock.
Output g_output;
Master g_master;
float g_speakers[kSpeakers][kBlock];
// A jump to another moment (LoadMixer): the level each speaker was left at, and
// how much of the crossfade is still to come.
constexpr int kJumpFrames = 256;
float g_lastLevel[kSpeakers], g_leftAt[kSpeakers];
int g_jump;

std::atomic<uint32_t> g_buffers;  // the device has asked for
std::atomic<int> g_numSpeakers{2};

// The log's second, under the lock.
struct Health {
    int voices;
    float peak, behind, gain;
    int blocks, limited;
    uint64_t lastBuffer, longestGap, longestMix;  // ns
    int bufferFrames, buffers;
};
Health g_health;
bool g_log, g_trace, g_limit = true;

uint64_t Now() { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW); }

// The recording: frames from whoever mixes to the clock, which writes them.
constexpr uint32_t kDumpRing = 1u << 17;
FILE* g_dump;
int g_dumpChannels = 2;
int16_t g_dumpRing[kDumpRing][kSpeakers];
std::atomic<uint32_t> g_dumpWritten, g_dumpRead;
uint32_t g_dumpFrames;

void WriteLE(uint32_t v, int bytes) {
    for (int i = 0; i < bytes; i++) {
        std::fputc((int)(v >> (i * 8)) & 0xFF, g_dump);
    }
}

void WriteDumpHeader(uint32_t rate) {
    std::fseek(g_dump, 0, SEEK_SET);
    std::fwrite("RIFF", 1, 4, g_dump);
    const uint32_t frame = (uint32_t)g_dumpChannels * 2, extra = g_dumpChannels > 2 ? 24 : 0;
    WriteLE(36 + extra + g_dumpFrames * frame, 4);
    std::fwrite("WAVEfmt ", 1, 8, g_dump);
    WriteLE(16 + extra, 4);
    WriteLE(extra != 0 ? 0xFFFE : 1, 2);  // PCM, by its GUID below with more than two channels
    WriteLE((uint32_t)g_dumpChannels, 2);
    WriteLE(rate, 4);
    WriteLE(rate * frame, 4);
    WriteLE(frame, 2);
    WriteLE(16, 2);
    if (extra != 0) {
        WriteLE(22, 2);
        WriteLE(16, 2);
        WriteLE(0x60F, 4);  // front left, right, center, sub, side left, right
        std::fwrite("\x01\0\0\0\0\0\x10\0\x80\0\0\xAA\0\x38\x9B\x71", 1, 16, g_dump);
    }
    std::fwrite("data", 1, 4, g_dump);
    WriteLE(g_dumpFrames * frame, 4);
    std::fseek(g_dump, 0, SEEK_END);
    std::fflush(g_dump);
}

void WriteDump() {
    static int ticks;
    uint32_t read = g_dumpRead.load(std::memory_order_relaxed);
    const uint32_t written = g_dumpWritten.load(std::memory_order_acquire);
    for (; read != written; read++, g_dumpFrames++) {
        std::fwrite(g_dumpRing[read % kDumpRing], 2, g_dumpChannels, g_dump);  // (little-endian, as this Mac)
    }
    g_dumpRead.store(read, std::memory_order_release);
    if (++ticks % kTicksPerSecond == 0) {
        double rate;
        {
            Locked lock;
            rate = g_output.rate;
        }
        WriteDumpHeader((uint32_t)std::lround(rate));
    }
}

// What two speakers get of six: the ones behind and the center, 3 dB down.
float Fold(const float* front, const float* back, const float* center, int i) {
    return front[i] + (back[i] + center[i]) * (float)M_SQRT1_2;
}

void RecordFrames(const float* const* speakers, int numSpeakers, int frames) {
    const uint32_t written = g_dumpWritten.load(std::memory_order_relaxed);
    if (kDumpRing - (written - g_dumpRead.load(std::memory_order_acquire)) < (uint32_t)frames) {
        return;  // the clock stands still
    }
    for (int i = 0; i < frames; i++) {
        int16_t* out = g_dumpRing[(written + i) % kDumpRing];
        float x[kSpeakers] = {};
        for (int s = 0; s < numSpeakers; s++) {
            x[s] = speakers[s][i];
        }
        if (numSpeakers > g_dumpChannels) {
            for (int side = 0; side < 2; side++) {
                x[side] = Fold(speakers[side], speakers[NATIVE_SPEAKER_BACK_LEFT + side], speakers[NATIVE_SPEAKER_CENTER], i);
            }
        }
        for (int c = 0; c < g_dumpChannels; c++) {
            out[c] = (int16_t)std::lrintf(std::clamp(x[c] * 32768.0f, -32768.0f, 32767.0f));
        }
    }
    g_dumpWritten.store(written + frames, std::memory_order_release);
}

float Peak(const float* x, int n) {
    float peak = 0.0f;
    for (int i = 0; i < n; i++) {
        peak = std::max(peak, std::fabs(x[i]));
    }
    return peak;
}

void RenderLocked(float* const* output, int frames) {
    const int numSpeakers = g_output.surround ? kSpeakers : 2;
    for (int at = 0; at < frames; at += kBlock) {
        const int n = std::min(kBlock, frames - at);
        float* speakers[kSpeakers];
        for (int s = 0; s < kSpeakers; s++) {
            speakers[s] = g_speakers[s];
            std::memset(g_speakers[s], 0, n * sizeof(float));
        }
        g_mixer->Render(speakers, n);
        for (int i = 0; i < n && g_jump > 0; i++, g_jump--) {
            const float old = (float)g_jump / kJumpFrames;
            for (int s = 0; s < kSpeakers; s++) {
                g_speakers[s][i] += (g_leftAt[s] - g_speakers[s][i]) * old;
            }
        }
        for (int s = 0; s < kSpeakers; s++) {
            g_lastLevel[s] = g_speakers[s][n - 1];
        }

        float* out[kSpeakers];
        for (int s = 0; s < numSpeakers; s++) {
            out[s] = output[s] + at;
        }
        if (!g_output.surround) {
            // The game pans for two speakers then, but for the moment after a
            // device with more has gone.
            for (int side = 0; side < 2; side++) {
                for (int i = 0; i < n; i++) {
                    out[side][i] = Fold(g_speakers[side], g_speakers[NATIVE_SPEAKER_BACK_LEFT + side],
                                        g_speakers[NATIVE_SPEAKER_CENTER], i);
                }
            }
        } else {
            for (int s = 0; s < kSpeakers; s++) {
                std::memcpy(out[s], g_speakers[s], n * sizeof(float));
            }
            for (int i = 0; i < n && !g_output.center; i++) {
                const float center = out[NATIVE_SPEAKER_CENTER][i] * (float)M_SQRT1_2;
                out[NATIVE_SPEAKER_LEFT][i] += center;
                out[NATIVE_SPEAKER_RIGHT][i] += center;
                out[NATIVE_SPEAKER_CENTER][i] = 0.0f;
            }
        }
        if (g_log) {
            Health& h = g_health;
            h.voices = std::max(h.voices, g_mixer->Playing());
            for (int s = 0; s < numSpeakers; s++) {
                h.peak = std::max(h.peak, Peak(out[s], n));
            }
            h.behind = std::max({h.behind, Peak(g_speakers[NATIVE_SPEAKER_BACK_LEFT], n),
                                 Peak(g_speakers[NATIVE_SPEAKER_BACK_RIGHT], n)});
        }
        g_master.Process(out, numSpeakers, n, g_limit);
        if (g_log && g_limit) {
            g_health.gain = std::min(g_health.gain, g_master.Gain());
            g_health.limited += g_master.Gain() < 1.0f;
            g_health.blocks++;
        }
        for (int s = 0; s < numSpeakers; s++) {
            for (int i = 0; i < n; i++) {
                out[s][i] = std::clamp(out[s][i] * (1.0f / 32768.0f), -1.0f, 1.0f);
            }
        }
        if (g_dump != nullptr) {
            RecordFrames(out, numSpeakers, n);
        }
    }
}

void PrintHealth(bool device) {
    Health h;
    double rate;
    Mixer::Waits waits;
    {
        Locked lock;
        h = g_health;
        g_health = {};
        g_health.gain = 1.0f;
        g_health.lastBuffer = h.lastBuffer;
        rate = g_output.rate;
        waits = g_mixer->TakeWaits();
    }
    static int seconds;
    std::fprintf(stderr,
                 "[audio] %4d s | %2d voices | mix peak %.2fx full scale (behind %.2fx, %d speakers), limiter least gain %.2f "
                 "(%d/%d blocks) | %d starts waited %.1f ms, %.1f most, %u commands lost | ",
                 ++seconds, h.voices, h.peak / 32768.0f, h.behind / 32768.0f, g_numSpeakers.load(), h.gain, h.limited, h.blocks, waits.count,
                 waits.count > 0 ? waits.sum / waits.count : 0.0, waits.most, g_mixer->Lost());
    if (device && h.buffers > 0) {
        std::fprintf(stderr, "%d buffers of %d at %.0f Hz (%.1f ms), %.1f ms apart most, %.2f ms to mix most\n", h.buffers,
                     h.bufferFrames, rate, h.bufferFrames * 1000.0 / rate, h.longestGap * 1e-6, h.longestMix * 1e-6);
    } else {
        std::fprintf(stderr, "no output device: mixed on the game's clock\n");
    }
}

}  // namespace

void StartEngine(bool device) {
    if (g_mixer != nullptr) {
        return;
    }
    const char* limiter = std::getenv("FRONTLINE_LIMITER");
    g_limit = limiter == nullptr || std::strcmp(limiter, "off") != 0;
    g_log = std::getenv("FRONTLINE_AUDIO_LOG") != nullptr;
    g_trace = std::getenv("FRONTLINE_AUDIO_TRACE") != nullptr;
    g_health.gain = 1.0f;
    const char* speakers = std::getenv("FRONTLINE_SPEAKERS");
    g_dumpChannels = speakers != nullptr && std::atoi(speakers) == kSpeakers ? kSpeakers : 2;
    if (const char* path = std::getenv("FRONTLINE_AUDIO_DUMP")) {
        g_dump = std::fopen(path, "wb");
        if (g_dump != nullptr) {
            WriteDumpHeader((uint32_t)g_output.rate);
        }
    }
    g_device = device;
    g_master.SetRate(g_output.rate);
    g_mixer = new (g_storage) Mixer(g_output.rate, Resampling::kSinc);
    const char* reverb = std::getenv("FRONTLINE_REVERB");
    g_mixer->OnlyRoom(reverb != nullptr && std::strcmp(reverb, "only") == 0);
}

void SetCrunch(bool on) {
    double sounds = 11025.0, streams = 18900.0;
    if (const char* rates = std::getenv("FRONTLINE_1999_RATES")) {
        std::sscanf(rates, "%lf,%lf", &sounds, &streams);
    }
    const auto rate = [on](double hz) { return on ? std::clamp(hz, 4000.0, 48000.0) : 0.0; };
    Locked lock;
    g_mixer->SetCrunch(rate(sounds), rate(streams));
}

void SetOutput(const Output& output) {
    Locked lock;
    if (output.rate != g_output.rate) {
        g_mixer->SetRate(output.rate);
        g_master.SetRate(output.rate);
    } else if (output.surround != g_output.surround) {
        g_master.SetRate(output.rate);
    }
    g_output = output;
    g_numSpeakers.store(output.surround ? kSpeakers : 2);
}

void Render(float* const* speakers, int frames) {
    const uint64_t began = g_log ? Now() : 0;
    Locked lock;
    RenderLocked(speakers, frames);
    if (g_log) {
        Health& h = g_health;
        if (h.lastBuffer != 0) {
            h.longestGap = std::max(h.longestGap, began - h.lastBuffer);
        }
        h.lastBuffer = began;
        h.longestMix = std::max(h.longestMix, Now() - began);
        h.bufferFrames = frames;
        h.buffers++;
    }
    g_buffers.fetch_add(1, std::memory_order_relaxed);
}

void Tick() {
    static uint32_t seen;
    static int still, ticks;
    static double owed;  // frames
    const uint32_t buffers = g_buffers.load(std::memory_order_relaxed);
    still = buffers == seen ? still + 1 : 0;
    seen = buffers;
    const bool device = g_device && still <= kStalled;
    if (!device) {
        static float unheard[kSpeakers][2048];
        float* speakers[kSpeakers];
        for (int s = 0; s < kSpeakers; s++) {
            speakers[s] = unheard[s];
        }
        Locked lock;
        owed += g_output.rate / kTicksPerSecond;
        const int frames = std::min((int)owed, 2048);
        owed -= (int)owed;
        RenderLocked(speakers, frames);
    }
    if (g_dump != nullptr) {
        WriteDump();
    }
    if (g_log && ++ticks % kTicksPerSecond == 0) {
        PrintHealth(device);
    }
}

// The rate it was at, then the mixer's bytes: it's one flat object, whose only
// pointers are to samples.
constexpr size_t kMixerAt = 64;
static_assert(kMixerAt % alignof(Mixer) == 0 || alignof(Mixer) > 64);

size_t MixerSize() { return kMixerAt + sizeof(Mixer); }

void SaveMixer(void* copy) {
    Locked lock;
    const double rate = g_mixer != nullptr ? g_output.rate : 0.0;
    std::memcpy(copy, &rate, sizeof(rate));
    if (g_mixer != nullptr) {
        std::memcpy(static_cast<uint8_t*>(copy) + kMixerAt, g_storage, sizeof(Mixer));
    }
}

void HoldMixer() { os_unfair_lock_lock(&g_lock); }
void LetMixerGo() { os_unfair_lock_unlock(&g_lock); }

void LoadMixer(const void* copy) {
    double rate;
    std::memcpy(&rate, copy, sizeof(rate));
    if (g_mixer == nullptr || rate == 0.0) {
        return;
    }
    std::memcpy(g_storage, static_cast<const uint8_t*>(copy) + kMixerAt, sizeof(Mixer));
    if (rate != g_output.rate) {
        g_mixer->SetRate(g_output.rate);  // another device since
    }
    std::copy(g_lastLevel, g_lastLevel + kSpeakers, g_leftAt);
    g_jump = kJumpFrames;
}

void ResetEngine() {
    if (g_mixer != nullptr) {
        Locked lock;
        g_mixer->Reset();
        g_master.Reset();
    }
}

}  // namespace frontline::sound

namespace {

using namespace frontline::sound;

float Sample(const uint8_t* p) { return (float)(int16_t)(p[0] << 8 | p[1]); }

}  // namespace

extern "C" {

void NativeSoundStart(int voice, const NativeSound* sound) {
    if (g_trace) {
        std::fprintf(stderr, "[sound] voice %d: %s, %d samples at %.0f Hz%s\n", voice,
                     sound->format == NATIVE_SOUND_ADPCM ? "ADPCM"
                     : sound->format == NATIVE_SOUND_XA  ? "XA"
                                                         : "stream",
                     sound->samples, sound->rate, sound->loopEnd >= 0 ? ", looping" : "");
    }
    g_mixer->Start(voice, *sound);
}

void NativeSoundStop(int voice, int ramp) { g_mixer->Stop(voice, ramp); }
void NativeSoundVolume(int voice, float volume, int ramp) { g_mixer->Volume(voice, volume, ramp); }
void NativeSoundPan(int voice, const float pan[NATIVE_SPEAKERS], int ramp) { g_mixer->Pan(voice, pan, ramp); }
void NativeSoundRate(int voice, double rate) { g_mixer->Rate(voice, rate); }
void NativeSoundTone(int voice, float cutoff, int ramp) { g_mixer->Tone(voice, cutoff, ramp); }
void NativeSoundSend(int voice, float send, int ramp) { g_mixer->Send(voice, send, ramp); }
void NativeSoundRoom(const NativeRoom* room) {
    if (g_mixer != nullptr) {
        g_mixer->Room(*room);
    }
}
void NativeSoundMaster(float gain, float squeeze) {
    Locked lock;
    g_master.Set(gain, squeeze);
}
int NativeSoundSpace(int voice) { return g_mixer->Space(voice); }
int NativeSoundEnded(int voice) { return g_mixer->Ended(voice); }
int NativeSoundPosition(int voice) { return g_mixer->Position(voice); }
int NativeSoundSpeakers(void) { return g_numSpeakers.load(); }
void NativeSoundPanAround(int azimuth, float pan[NATIVE_SPEAKERS]) {
    PanAround((azimuth & 0xFFFF) * (360.0 / 0x10000), pan);
}

void NativeSoundFeed(int voice, const void* packet, int samples, int xa) {
    const uint8_t* data = static_cast<const uint8_t*>(packet);
    float block[kXaBlockSamples];
    float h1 = 0.0f, h2 = 0.0f;
    if (xa) {
        h1 = Sample(data);
        h2 = Sample(data + 2);
        data += 4;
    }
    for (int at = 0; at < samples; at += kXaBlockSamples) {
        const int n = std::min(samples - at, kXaBlockSamples);
        if (xa) {
            DecodeXaBlock(data, block, h1, h2);
            data += kXaBlockBytes;
        } else {
            for (int i = 0; i < n; i++, data += 2) {
                block[i] = Sample(data);
            }
        }
        if (g_mixer->Feed(voice, block, n) != n) {
            static bool told;
            if (!told) {
                std::fprintf(stderr, "frontline: sound: no room for a stream's packet of %d samples\n", samples);
                told = true;
            }
            return;
        }
    }
}

// No render is under way while the lock is held, so carrying out the waiting
// stops here is enough: the next render won't read those samples.
void NativeSoundRelease(void) {
    if (g_mixer != nullptr) {
        Locked lock;
        g_mixer->Commands();
    }
}

}  // extern "C"
