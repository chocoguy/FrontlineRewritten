#include "resample.h"

#include <cmath>

namespace frontline::sound {

namespace {

constexpr int kPhases = 256;
constexpr int kSteps = 13;  // cutoffs for steps up to 1, 2^(1/4), 2^(2/4) ... 8
constexpr double kCutoff = 0.93;  // of the lower rate's highest frequency
constexpr double kBeta = 7.0;  // the Kaiser window's: about 70 dB down

typedef float Four __attribute__((vector_size(16)));

alignas(16) float g_table[kSteps][kPhases + 1][kTaps];
float g_maxStep[kSteps];

double Bessel0(double x) {
    double sum = 1.0, term = 1.0;
    for (int k = 1; k < 32; k++) {
        term *= (x / (2 * k)) * (x / (2 * k));
        sum += term;
    }
    return sum;
}

float Sum(Four v) { return v[0] + v[1] + v[2] + v[3]; }

}  // namespace

void BuildResampler() {
    static bool built;
    if (built) {
        return;
    }
    built = true;
    for (int s = 0; s < kSteps; s++) {
        g_maxStep[s] = (float)std::exp2(s / 4.0);
        const double cutoff = kCutoff / g_maxStep[s];
        for (int p = 0; p <= kPhases; p++) {
            double sum = 0.0, taps[kTaps];
            for (int t = 0; t < kTaps; t++) {
                const double x = (t - kBefore) - (double)p / kPhases;
                const double edge = x / (kTaps / 2);
                const double window = std::fabs(edge) >= 1.0 ? 0.0 : Bessel0(kBeta * std::sqrt(1.0 - edge * edge));
                const double a = M_PI * cutoff * x;
                taps[t] = window * (std::fabs(a) < 1e-9 ? 1.0 : std::sin(a) / a);
                sum += taps[t];
            }
            for (int t = 0; t < kTaps; t++) {
                g_table[s][p][t] = (float)(taps[t] / sum);
            }
        }
    }
}

void Resample(Resampling kind, const float* in, unsigned long long phase, unsigned long long step, float* out,
              int count) {
    if (kind == Resampling::kLinear) {
        for (int i = 0; i < count; i++, phase += step) {
            const float* p = in + (phase >> 32);
            out[i] = p[0] + (p[1] - p[0]) * ((float)(unsigned)phase * 0x1p-32f);
        }
        return;
    }
    const float ratio = (float)((double)step * 0x1p-32);
    int s = 0;
    while (s < kSteps - 1 && ratio > g_maxStep[s] * 1.0001f) {
        s++;
    }
    for (int i = 0; i < count; i++, phase += step) {
        const float* p = in + (phase >> 32) - kBefore;
        const float at = (float)(unsigned)phase * (kPhases * 0x1p-32f);
        int row = (int)at;
        row = row < kPhases ? row : kPhases - 1;
        const float blend = at - (float)row;
        const float* a = g_table[s][row];
        const float* b = g_table[s][row + 1];
        Four sumA = {}, sumB = {};
        for (int t = 0; t < kTaps; t += 4) {
            Four v;
            __builtin_memcpy(&v, p + t, sizeof(v));
            sumA += v * *(const Four*)(a + t);
            sumB += v * *(const Four*)(b + t);
        }
        const float x = Sum(sumA);
        out[i] = x + (Sum(sumB) - x) * blend;
    }
}

}  // namespace frontline::sound
