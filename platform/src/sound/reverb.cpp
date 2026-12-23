#include "reverb.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace frontline::sound {

namespace {

constexpr float kSpeedOfSound = 343.0f;
constexpr float kSmallest = 3.5f, kBiggest = 18.0f;  // m: a smaller room's few echoes would ring like a pipe
constexpr float kOtherSize = 1.3f;     // so much bigger or smaller is another room
constexpr float kSilence = 0.1f;       // of 32768
constexpr double kBrightAt = 5000.0;   // Hz: where NativeRoom::bright counts
constexpr double kLowest = 100.0;      // Hz: below, nothing rings (a paused sound holds its last sample)
constexpr float kDiffusion = 0.6f;

int NextPrime(int n) {
    for (n |= 1;; n += 2) {
        bool prime = true;
        for (int d = 3; d * d <= n && prime; d += 2) {
            prime = n % d != 0;
        }
        if (prime) {
            return n;
        }
    }
}

// Which lines a speaker hears turned over: four rows of the 16 x 16 Hadamard
// matrix, so no two speakers hear the same.
bool Turned(int row, int line) { return __builtin_popcount(row & line) & 1; }

}  // namespace

void Reverb::SetRate(double rate) {
    m_rate = rate;
    for (Room& r : m_rooms) {
        r.on = false;
        r.size = 0.0f;
        r.input = 0.0f;
    }
    m_steady = 0.0f;
}

void Reverb::Reset() {
    SetRate(m_rate);
    m_room = {};
    m_level = m_decay = m_bright = 0.0f;
}

// A silent room of a size. The lines are the paths between its walls, from
// half the usual one to half again as long.
void Reverb::Begin(Room& r, float size) {
    r.size = size;
    r.on = false;
    r.still = 0;
    r.longest = 0;
    const double path = size / kSpeedOfSound * m_rate;
    for (int i = 0; i < kLines; i++) {
        // Evenly spread as ratios, but for a little disorder.
        const double at = (i + 0.35 * std::sin(i * 2.4)) / (kLines - 1);
        int n = NextPrime((int)(path * 0.55 * std::pow(1.5 / 0.55, at)));
        n = std::clamp(n, kBlock, kLongest);
        r.length[i] = n;
        r.at[i] = 0;
        r.low[i] = 0.0f;
        r.longest = std::max(r.longest, n);
        std::memset(r.line[i], 0, n * sizeof(float));
    }
    static const double kMs[kDiffusers] = {1.7, 2.6, 3.7, 5.3};
    for (int i = 0; i < kDiffusers; i++) {
        const int n = NextPrime((int)(kMs[i] * 1e-3 * m_rate * std::sqrt(size / kSmallest)));
        r.diffuserLength[i] = std::min(n, kLongestDiffuser);
        r.diffuserAt[i] = 0;
        std::memset(r.diffuser[i], 0, r.diffuserLength[i] * sizeof(float));
    }
    Tune(r);
}

// What each line loses, for the decay: 60 dB in m_decay seconds, and in m_bright
// of that at kBrightAt, by a one-pole low-pass.
void Reverb::Tune(Room& r) {
    const double c = std::cos(2.0 * M_PI * kBrightAt / m_rate);
    const double decay = std::max(m_decay, 0.05f), bright = std::clamp(m_bright, 0.1f, 0.99f);
    for (int i = 0; i < kLines; i++) {
        const double seconds = r.length[i] / m_rate;
        const double gain = std::pow(10.0, -3.0 * seconds / decay);
        const double high = std::pow(10.0, -3.0 * seconds / (decay * bright)) / gain;
        const double b = (1.0 - high * high * c) / (1.0 - high * high);
        const double pole = b - std::sqrt(b * b - 1.0);
        r.gain[i] = (float)(gain * (1.0 - pole));
        r.pole[i] = (float)pole;
    }
}

void Reverb::Play(Room& r, const float* in, float target, float* const* speakers, int offset, int frames) {
    // So that the echoes together hold m_level of the sound's power whatever the
    // decay: the lines go round every `path`, `kept` of the power at a time, and
    // are heard after that. Over the power of what two speakers hear of four
    // (engine.cpp's Fold), 3; or of one.
    const float path = r.size / kSpeedOfSound;
    const float kept = std::pow(10.0f, -6.0f * path / std::max(m_decay, 0.05f));
    const float level = m_level * std::sqrt((1.0f - kept) / (std::max(kept, 0.01f) * (m_room.mono ? 2.0f : 3.0f)));
    const float step = (float)(frames / (0.05 * m_rate));

    float x[kBlock];
    float loudest = 0.0f;
    const float from = r.input;
    r.input += std::clamp(target - r.input, -step, step);
    for (int k = 0; k < frames; k++) {
        x[k] = in[k] * level * (from + (r.input - from) * (float)(k + 1) / (float)frames);
        loudest = std::max(loudest, std::fabs(x[k]));
    }
    if (!r.on && loudest < kSilence) {
        return;
    }
    r.on = true;

    for (int d = 0; d < kDiffusers; d++) {
        float* buffer = r.diffuser[d];
        const int length = r.diffuserLength[d];
        int at = r.diffuserAt[d];
        for (int k = 0; k < frames; k++) {
            const float was = buffer[at];
            const float now = x[k] + kDiffusion * was;
            buffer[at] = now;
            x[k] = was - kDiffusion * now;
            at = at + 1 == length ? 0 : at + 1;
        }
        r.diffuserAt[d] = at;
    }

    float y[kLines][kBlock];
    for (int i = 0; i < kLines; i++) {
        const int first = std::min(frames, r.length[i] - r.at[i]);
        std::memcpy(y[i], r.line[i] + r.at[i], first * sizeof(float));
        std::memcpy(y[i] + first, r.line[i], (frames - first) * sizeof(float));
        float low = r.low[i];
        const float gain = r.gain[i], pole = r.pole[i];
        for (int k = 0; k < frames; k++) {
            low = gain * y[i][k] + pole * low;
            y[i][k] = low;
        }
        r.low[i] = low;
    }

    const auto hear = [&](int row, float* out) {
        for (int i = 0; i < kLines; i++) {
            if (Turned(row, i)) {
                for (int k = 0; k < frames; k++) {
                    out[k] -= y[i][k];
                }
            } else {
                for (int k = 0; k < frames; k++) {
                    out[k] += y[i][k];
                }
            }
        }
    };
    if (m_room.mono) {
        float one[kBlock] = {};
        hear(5, one);
        for (int k = 0; k < frames; k++) {
            speakers[NATIVE_SPEAKER_LEFT][offset + k] += one[k];
            speakers[NATIVE_SPEAKER_RIGHT][offset + k] += one[k];
        }
    } else {
        hear(5, speakers[NATIVE_SPEAKER_LEFT] + offset);
        hear(10, speakers[NATIVE_SPEAKER_RIGHT] + offset);
        hear(3, speakers[NATIVE_SPEAKER_BACK_LEFT] + offset);
        hear(12, speakers[NATIVE_SPEAKER_BACK_RIGHT] + offset);
    }

    // The mix: a Hadamard matrix, which loses nothing.
    for (int half = 1; half < kLines; half *= 2) {
        for (int i = 0; i < kLines; i++) {
            if (i & half) {
                continue;
            }
            float* a = y[i];
            float* b = y[i + half];
            for (int k = 0; k < frames; k++) {
                const float sum = a[k] + b[k];
                b[k] = a[k] - b[k];
                a[k] = sum;
            }
        }
    }
    for (int i = 0; i < kLines; i++) {
        const float sign = Turned(9, i) ? -0.25f : 0.25f;
        for (int k = 0; k < frames; k++) {
            y[i][k] = 0.25f * y[i][k] + sign * x[k];
            loudest = std::max(loudest, std::fabs(y[i][k]));
        }
        const int first = std::min(frames, r.length[i] - r.at[i]);
        std::memcpy(r.line[i] + r.at[i], y[i], first * sizeof(float));
        std::memcpy(r.line[i], y[i] + first, (frames - first) * sizeof(float));
        r.at[i] = (r.at[i] + frames) % r.length[i];
    }

    r.still = loudest < kSilence ? r.still + frames : 0;
    if (r.still > r.longest) {
        Begin(r, r.size);  // all the lines are silent: nothing left to do
    }
}

void Reverb::Process(const float* in, float* const speakers[NATIVE_SPEAKERS], int frames) {
    if (m_room.level <= 0.0f && m_level <= 0.0f && Quiet()) {
        return;
    }
    const float steady = (float)(1.0 - std::exp(-2.0 * M_PI * kLowest / m_rate));
    for (int at = 0; at < frames; at += kBlock) {
        const int n = std::min(kBlock, frames - at);

        const float size = std::clamp(m_room.size, kSmallest, kBiggest);
        Room* now = &m_rooms[m_now];
        const bool first = now->size == 0.0f;
        if (first) {
            m_level = m_room.level;
            m_decay = m_room.decay;
            m_bright = m_room.bright;
            Begin(*now, size);
            now->input = 1.0f;
        } else if (Room& other = m_rooms[m_now ^ 1];
                   (size > now->size * kOtherSize || size * kOtherSize < now->size) && !other.on) {
            // (Still ringing from the last change, it has to wait.)
            Begin(other, size);
            m_now ^= 1;
            now = &other;
        }

        // Over a twentieth of a second, so no change can be heard as one.
        const float move = std::min(1.0f, (float)(n / (0.05 * m_rate)));
        m_level += (m_room.level - m_level) * move;
        if (m_room.level <= 0.0f && m_level < 1e-4f) {
            m_level = 0.0f;
        }
        const float decay = m_decay + (m_room.decay - m_decay) * move, bright = m_bright + (m_room.bright - m_bright) * move;
        if (std::fabs(decay - m_decay) > 1e-4f || std::fabs(bright - m_bright) > 1e-4f) {
            m_decay = decay;
            m_bright = bright;
            for (Room& r : m_rooms) {
                if (r.size > 0.0f) {
                    Tune(r);
                }
            }
        }

        float x[kBlock];
        for (int k = 0; k < n; k++) {
            m_steady += steady * (in[at + k] - m_steady);
            x[k] = in[at + k] - m_steady;
        }
        for (int i = 0; i < 2; i++) {
            Room& r = m_rooms[i];
            if (r.size > 0.0f) {
                Play(r, x, i == m_now ? 1.0f : 0.0f, speakers, at, n);
            }
        }
    }
}

}  // namespace frontline::sound
