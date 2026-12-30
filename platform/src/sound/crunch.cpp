#include "crunch.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace frontline::sound {

namespace {

constexpr int kFilters[5][2] = {{0, 0}, {60, 0}, {115, -52}, {98, -55}, {122, -60}};  // of 64ths

constexpr int kPhases = 256;
float g_bell[kPhases][4];

int Predict(int filter, int h1, int h2) { return (kFilters[filter][0] * h1 + kFilters[filter][1] * h2 + 32) >> 6; }

}  // namespace

void BuildCrunch() {
    static bool built;
    if (built) {
        return;
    }
    built = true;
    for (int p = 0; p < kPhases; p++) {
        CrunchShares((p + 0.5) / kPhases, g_bell[p]);
    }
}

// A low sinc under a Blackman window two samples to either side. With this cutoff
// it's the console's table to within a hundredth (the test has some of its values).
void CrunchShares(double at, float shares[4]) {
    double bell[4], sum = 0.0;
    for (int t = 0; t < 4; t++) {
        const double x = t - 1 - at, a = 0.514 * M_PI * x;
        const double window = 0.42 + 0.5 * std::cos(M_PI * x / 2) + 0.08 * std::cos(M_PI * x);
        bell[t] = std::fabs(x) >= 2 ? 0.0 : window * (std::fabs(a) < 1e-9 ? 1.0 : std::sin(a) / a);
        sum += bell[t];
    }
    for (int t = 0; t < 4; t++) {
        shares[t] = (float)(bell[t] / sum);
    }
}

SpuBlock CrunchSamples(const float* in, float* out, int& h1, int& h2) {
    int x[kCrunchBlock];
    for (int i = 0; i < kCrunchBlock; i++) {
        x[i] = (int)std::lrintf(std::clamp(in[i], -32768.0f, 32767.0f));
    }
    SpuBlock best = {};
    int64_t least = INT64_MAX;
    int bestOut[kCrunchBlock];
    for (int f = 0; f < 5 && least > 0; f++) {
        // The finest step with which what the guess leaves still fits in 4 bits
        // (guessing from the sound itself; what comes out is a little off it).
        int most = 0;
        for (int i = 0, a = h1, b = h2; i < kCrunchBlock; i++) {
            const int rest = x[i] - Predict(f, a, b);
            most = std::max(most, rest < 0 ? ~rest : rest);  // (down to -8, up to 7)
            b = a;
            a = x[i];
        }
        SpuBlock block;
        block.filter = f;
        block.shift = 12;
        while (block.shift > 0 && most >= 8 << (12 - block.shift)) {
            block.shift--;
        }
        const int down = 12 - block.shift, half = (1 << down) >> 1;
        int y[kCrunchBlock], a = h1, b = h2;
        int64_t error = 0;
        for (int i = 0; i < kCrunchBlock && error < least; i++) {
            const int guess = Predict(f, a, b);
            const int bits = std::clamp((x[i] - guess + half) >> down, -8, 7);
            y[i] = std::clamp(bits * (1 << down) + guess, -32768, 32767);
            block.bits[i] = (int8_t)bits;
            error += (int64_t)(y[i] - x[i]) * (y[i] - x[i]);
            b = a;
            a = y[i];
        }
        if (error < least) {
            least = error;
            best = block;
            std::memcpy(bestOut, y, sizeof(y));
        }
    }
    for (int i = 0; i < kCrunchBlock; i++) {
        out[i] = (float)bestOut[i];
    }
    h1 = bestOut[kCrunchBlock - 1];
    h2 = bestOut[kCrunchBlock - 2];
    return best;
}

int Crunch::Ready(uint64_t step, int most) const {
    constexpr uint64_t kEnd = (uint64_t)kCrunchBlock << 32;
    return m_phase >= kEnd ? 0 : (int)std::min<uint64_t>((kEnd - m_phase + step - 1) / step, most);
}

void Crunch::Put(const float* in) {
    std::memmove(m_low, m_low + kCrunchBlock, sizeof(float) * (kTaps - 1));
    CrunchSamples(in, m_low + kTaps - 1, m_h1, m_h2);
    m_phase -= (uint64_t)kCrunchBlock << 32;
}

void Crunch::Take(uint64_t step, float* out, int count) {
    for (int i = 0; i < count; i++, m_phase += step) {
        const float* p = m_low + (m_phase >> 32);
        const float* bell = g_bell[(uint32_t)m_phase >> 24];
        out[i] = p[0] * bell[0] + p[1] * bell[1] + p[2] * bell[2] + p[3] * bell[3];
    }
}

bool Crunch::Silent() const {
    for (float v : m_low) {
        if (v != 0.0f) {
            return false;
        }
    }
    return true;
}

}  // namespace frontline::sound
