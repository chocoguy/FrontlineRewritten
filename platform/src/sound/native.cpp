// The game's calls (frontline/sound.h) into the one mixer, and what
// FRONTLINE_MIXER=both measures.
//
// - FRONTLINE_MIXER=old|new|both (default old): which mixers run. Both plays
//   the old ones; the new one gets the same commands, and each 5 ms its voices
//   are subtracted from the old ones' at the same point: the DSP's voices and
//   EA's CPU mixer's apart, since those are a frame out of step. A line a
//   second says how loud the difference was, and what the voices' ends and
//   positions differed by.
//   FRONTLINE_MIXER_TRACE=1 names each frame that's off by more than 8 (of
//   32768), and FRONTLINE_MIXER_DUMP=<prefix> records both: <prefix>-dsp.f32
//   and -cpu.f32, six 32-bit floats a frame at 32 kHz (left, right and
//   surround, the old mixer's and then the new one's).
// - FRONTLINE_RESAMPLE=linear|sinc: sinc, but linear with both, as the old
//   mixers do.
//
// Everything here runs on the game's side of the baton, the mixing too.

#include "native.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

#include "mixer.h"

namespace {

using frontline::sound::kFrame;
using frontline::sound::kSpeakers;
using frontline::sound::kVoices;
using frontline::sound::Mixer;

// In static memory: operator new on a game thread may be the game's.
alignas(Mixer) unsigned char g_storage[sizeof(Mixer)];
Mixer* g_mixer;

float g_out[kSpeakers][kFrame];

// Both: what a second's frames differed by.
struct Difference {
    double signal, noise;  // sums of squares
    float worst;
    int frames;  // that had sound
};
Difference g_groups[2], g_total[2];
int g_ends, g_lateEnds, g_positions, g_worstPosition, g_calls;
int g_totalEnds, g_totalLate, g_totalWorstPosition;

void Render(int first, int end) {
    std::memset(g_out, 0, sizeof(g_out));
    float* speakers[kSpeakers];
    for (int s = 0; s < kSpeakers; s++) {
        speakers[s] = g_out[s];
    }
    g_mixer->Render(speakers, kFrame, first, end);
}

float Sample(const uint8_t* p) { return (float)(int16_t)(p[0] << 8 | p[1]); }

// The console's third speaker, from the two behind.
float Surround(int i) {
    return (g_out[NATIVE_SPEAKER_BACK_LEFT][i] + g_out[NATIVE_SPEAKER_BACK_RIGHT][i]) * (float)M_SQRT1_2;
}

double Decibels(double sumOfSquares, int frames) {
    return frames == 0 || sumOfSquares <= 0.0 ? -999.0
                                              : 10.0 * std::log10(sumOfSquares / (frames * kFrame) / (32768.0 * 32768.0));
}

void Report(const char* name, const Difference& d) {
    std::fprintf(stderr, " %s: %.1f dB, difference %.1f dB, worst %.1f |", name, Decibels(d.signal, d.frames),
                 Decibels(d.noise, d.frames), d.worst);
}

}  // namespace

namespace frontline::sound {

void Start() {
    if (g_mixer != nullptr || NativeSoundMixer() == NATIVE_MIXER_OLD) {
        return;
    }
    const char* env = std::getenv("FRONTLINE_RESAMPLE");
    const bool linear = env != nullptr ? std::strcmp(env, "linear") == 0 : NativeSoundMixer() == NATIVE_MIXER_BOTH;
    g_mixer = new (g_storage) Mixer(32000.0, linear ? Resampling::kLinear : Resampling::kSinc);
}

void RenderFrame(int32_t* left, int32_t* right, int32_t* surround) {
    Render(0, kVoices);
    for (int i = 0; i < kFrame; i++) {
        left[i] += (int32_t)std::lrintf(g_out[NATIVE_SPEAKER_LEFT][i]);
        right[i] += (int32_t)std::lrintf(g_out[NATIVE_SPEAKER_RIGHT][i]);
        surround[i] += (int32_t)std::lrintf(Surround(i));
    }
}

void Reset() {
    if (g_mixer != nullptr) {
        g_mixer->Reset();
    }
}

}  // namespace frontline::sound

extern "C" {

int NativeSoundMixer(void) {
    static const int mixer = [] {
        const char* env = std::getenv("FRONTLINE_MIXER");
        return env == nullptr                ? NATIVE_MIXER_OLD
               : std::strcmp(env, "new") == 0  ? NATIVE_MIXER_NEW
               : std::strcmp(env, "both") == 0 ? NATIVE_MIXER_BOTH
                                               : NATIVE_MIXER_OLD;
    }();
    return mixer;
}

void NativeSoundStart(int voice, const NativeSound* sound) { g_mixer->Start(voice, *sound); }
void NativeSoundStop(int voice, int ramp) { g_mixer->Stop(voice, ramp); }
void NativeSoundVolume(int voice, float volume, int ramp) { g_mixer->Volume(voice, volume, ramp); }
void NativeSoundPan(int voice, const float pan[NATIVE_SPEAKERS], int ramp) { g_mixer->Pan(voice, pan, ramp); }
void NativeSoundRate(int voice, double rate) { g_mixer->Rate(voice, rate); }
int NativeSoundSpace(int voice) { return g_mixer->Space(voice); }
int NativeSoundEnded(int voice) { return g_mixer->Ended(voice); }
int NativeSoundPosition(int voice) { return g_mixer->Position(voice); }

void NativeSoundFeed(int voice, const void* packet, int samples, int xa) {
    const uint8_t* data = static_cast<const uint8_t*>(packet);
    float block[frontline::sound::kXaBlockSamples];
    float h1 = 0.0f, h2 = 0.0f;
    if (xa) {
        h1 = Sample(data);
        h2 = Sample(data + 2);
        data += 4;
    }
    for (int at = 0; at < samples; at += frontline::sound::kXaBlockSamples) {
        const int n = std::min(samples - at, frontline::sound::kXaBlockSamples);
        if (xa) {
            frontline::sound::DecodeXaBlock(data, block, h1, h2);
            data += frontline::sound::kXaBlockBytes;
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

// The mixing has the baton too, so no frame is being mixed: carrying out the
// waiting stops is enough.
void NativeSoundRelease(void) {
    if (g_mixer != nullptr) {
        g_mixer->Commands();
    }
}

void NativeSoundCompare(int first, int end, const int* left, const int* right, const int* surround) {
    const int group = first == 0 ? 0 : 1;
    Render(first, end);
    Difference d = {};
    static FILE* dumps[2];
    static const char* const prefix = std::getenv("FRONTLINE_MIXER_DUMP");
    if (prefix != nullptr && dumps[group] == nullptr) {
        char path[1024];
        std::snprintf(path, sizeof(path), "%s-%s.f32", prefix, group == 0 ? "dsp" : "cpu");
        dumps[group] = std::fopen(path, "wb");
    }
    for (int i = 0; i < kFrame; i++) {
        const float ours[3] = {g_out[NATIVE_SPEAKER_LEFT][i], g_out[NATIVE_SPEAKER_RIGHT][i], Surround(i)};
        const int theirs[3] = {left[i], right[i], surround != nullptr ? surround[i] : 0};
        if (dumps[group] != nullptr) {
            const float old[3] = {(float)theirs[0], (float)theirs[1], (float)theirs[2]};
            std::fwrite(old, sizeof(float), 3, dumps[group]);
            std::fwrite(ours, sizeof(float), 3, dumps[group]);
        }
        for (int s = 0; s < 3; s++) {
            const float off = std::fabs(ours[s] - (float)theirs[s]);
            d.signal += (double)theirs[s] * theirs[s];
            d.noise += (double)off * off;
            d.worst = std::max(d.worst, off);
        }
    }
    if (d.signal > 0.0 || d.noise > 0.0) {
        for (Difference* sum : {&g_groups[group], &g_total[group]}) {
            sum->signal += d.signal;
            sum->noise += d.noise;
            sum->worst = std::max(sum->worst, d.worst);
            sum->frames++;
        }
        static const bool trace = std::getenv("FRONTLINE_MIXER_TRACE") != nullptr;
        if (trace && d.worst > 8.0f) {
            std::fprintf(stderr, "[mixer] frame %d, %s: off by %.0f\n", g_calls, group == 0 ? "DSP" : "CPU", d.worst);
        }
    }
    if (++g_calls % 400 == 0) {  // twice a frame: a second
        std::fprintf(stderr, "[mixer] %d s |", g_calls / 400);
        Report("DSP", g_groups[0]);
        Report("CPU", g_groups[1]);
        g_totalEnds += g_ends;
        g_totalLate += g_lateEnds;
        g_totalWorstPosition = std::max(g_totalWorstPosition, g_worstPosition);
        std::fprintf(stderr, " %d ends, %d not together | %d positions, worst %d off | %u commands lost\n", g_ends,
                     g_lateEnds, g_positions, g_worstPosition, g_mixer->Lost());
        g_groups[0] = g_groups[1] = {};
        g_ends = g_lateEnds = g_positions = g_worstPosition = 0;
        if (g_calls % 4000 == 0) {
            std::fprintf(stderr, "[mixer] so far |");
            Report("DSP", g_total[0]);
            Report("CPU", g_total[1]);
            std::fprintf(stderr, " %d ends, %d not together | positions worst %d off\n", g_totalEnds, g_totalLate,
                         g_totalWorstPosition);
        }
    }
}

void NativeSoundCompareEnd(int voice) {
    g_ends++;
    g_lateEnds += !g_mixer->Ended(voice);
}

void NativeSoundComparePosition(int voice, int position) {
    g_positions++;
    g_worstPosition = std::max(g_worstPosition, std::abs(position - g_mixer->Position(voice)));
}

}  // extern "C"
