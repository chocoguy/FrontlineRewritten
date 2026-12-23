// Checks the soft limiter on the speakers' mix (platform/src/sound/limiter.h)
// without the game, at several rates and channel counts:
//   build/ninja/tests/limitertest/frontline_limitertest

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "limiter.h"
#include "master.h"

namespace {

using frontline::sound::Limiter;

int g_failures;

#define EXPECT(cond, ...)                      \
    do {                                       \
        if (!(cond)) {                         \
            std::printf("  FAIL %s: ", #cond); \
            std::printf(__VA_ARGS__);          \
            std::printf("\n");                 \
            g_failures++;                      \
        }                                      \
    } while (0)

typedef std::vector<std::vector<float>> Signal;  // by channel

int Delay(double rate) { return Limiter(rate).Lookahead() - 1; }

// Runs `in` through a fresh limiter, in blocks of uneven sizes; a frame at a
// time when the gains are wanted.
Signal Run(Signal x, double rate, std::vector<float>* gains = nullptr) {
    Limiter limiter(rate);
    const size_t n = x[0].size();
    for (size_t at = 0, k = 0; at < n; k++) {
        const int count = gains != nullptr ? 1 : (int)std::min<size_t>(k % 3 == 0 ? 512 : 37 * (k % 3), n - at);
        float* p[Limiter::kChannels];
        for (size_t c = 0; c < x.size(); c++) {
            p[c] = &x[c][at];
        }
        limiter.Process(p, (int)x.size(), count);
        if (gains != nullptr) {
            gains->push_back(limiter.Gain());
        }
        at += count;
    }
    return x;
}

Signal Sine(int frames, double rate, double amplitude, double hz, std::vector<double> scales) {
    Signal s(scales.size());
    for (size_t c = 0; c < scales.size(); c++) {
        for (int i = 0; i < frames; i++) {
            s[c].push_back((float)(amplitude * scales[c] * std::sin(2 * M_PI * hz * i / rate)));
        }
    }
    return s;
}

void QuietIsUnchanged(double rate) {
    std::printf("%.0f Hz, quiet: delayed, not changed\n", rate);
    const Signal in = Sine((int)rate, rate, 20000, 440, {1.0, 0.7});
    const Signal out = Run(in, rate);
    const int delay = Delay(rate);
    int differing = 0;
    for (size_t i = 0; i < in[0].size(); i++) {
        for (int c = 0; c < 2; c++) {
            differing += out[c][i] != (i < (size_t)delay ? 0.0f : in[c][i - delay]);
        }
    }
    EXPECT(differing == 0, "%d samples changed", differing);
    EXPECT(std::fabs(delay / rate - 0.0015) < 0.0001, "%d frames late", delay);
}

void LoudStaysUnderCeiling(double rate, int channels) {
    std::printf("%.0f Hz, %d channels, loud: never past the ceiling\n", rate, channels);
    // Twice full scale, with a sudden step, square-ish bursts and noise.
    Signal s = Sine((int)rate, rate, 65000, 100, std::vector<double>(channels, 1.0));
    const int n = (int)rate;
    for (int i = n / 2; i < n / 2 + 400; i++) {
        s[0][i] = (i & 8) ? 90000.0f : -90000.0f;
        s[channels - 1][i] = -s[0][i];
    }
    srand(1);
    for (int i = 0; i < n; i += 997) {
        s[channels / 2][i] = (float)(rand() % 200000 - 100000);
    }
    const Signal out = Run(s, rate);
    float most = 0.0f;
    for (const auto& channel : out) {
        for (float v : channel) {
            most = std::max(most, std::fabs(v));
        }
    }
    EXPECT(most <= Limiter::kCeiling * 1.0001f, "%f", most);
    EXPECT(most > Limiter::kCeiling * 0.95f, "turned down too far: %f", most);
}

void Linked() {
    std::printf("one gain for every channel\n");
    const double rate = 48000;
    const Signal out = Run(Sine(12000, rate, 50000, 200, {0.25, 1.0, 0.5, 0.0, -0.1, 0.8}), rate);
    int bad = 0;
    for (size_t i = Delay(rate); i < out[0].size(); i++) {
        bad += std::fabs(out[0][i] - out[1][i] * 0.25f) > 0.1f || std::fabs(out[4][i] + out[1][i] * 0.1f) > 0.1f ||
               out[3][i] != 0.0f;
    }
    EXPECT(bad == 0, "%d frames with the channels turned down differently", bad);
}

void AttackAndRelease(double rate) {
    std::printf("%.0f Hz, timing: down before the peak, back up over about 80 ms\n", rate);
    const int n = (int)rate, peak = n / 4, delay = Delay(rate);
    Signal s(2, std::vector<float>(2 * n, 1000.0f));
    s[0][peak] = s[1][peak] = 61868.0f;  // needs a gain of 1/2
    std::vector<float> gains;
    const Signal out = Run(s, rate, &gains);
    EXPECT(std::fabs(out[0][peak + delay]) <= Limiter::kCeiling * 1.0001f, "peak came out at %f", out[0][peak + delay]);
    // Nothing turned down before the lookahead saw it.
    EXPECT(gains[peak - 1] == 1.0f, "gain %f before the peak", gains[peak - 1]);
    // About 63% of the way back after one release time constant, all the way after a few.
    const int release = (int)(Limiter::kReleaseSeconds * rate);
    const float mid = gains[peak + delay + release];
    EXPECT(mid > 0.75f && mid < 0.9f, "gain %f one time constant on", mid);
    EXPECT(gains[peak + delay + 12 * release] == 1.0f, "gain %f long after", gains[peak + delay + 12 * release]);
    // And then exact again.
    EXPECT(out[0][2 * n - 1] == 1000.0f, "sample %f long after", out[0][2 * n - 1]);
}

// The master: as it comes with nothing asked, louder with a gain, never past the
// ceiling, and with the squeeze less of the rest turned down.
void Loudness() {
    std::printf("loudness\n");
    using frontline::sound::Master;
    const double rate = 48000;
    const auto run = [&](Signal x, float gain, float squeeze, float* least = nullptr) {
        Master m;
        m.SetRate(rate);
        m.Set(gain, squeeze);
        for (size_t at = 0; at < x[0].size(); at += 480) {
            float* p[2] = {&x[0][at], &x[1][at]};
            m.Process(p, 2, (int)std::min<size_t>(480, x[0].size() - at));
            if (least != nullptr && at > rate / 2) {
                *least = std::min(*least, m.Gain());
            }
        }
        return x;
    };
    const auto peak = [&](const Signal& x) {
        float most = 0;
        for (size_t i = (size_t)rate / 2; i < x[0].size(); i++) {
            most = std::max(most, std::fabs(x[0][i]));
        }
        return most;
    };
    const Signal quiet = Sine(48000, rate, 5000, 440, {1.0, -0.5}), loud = Sine(48000, rate, 55000, 440, {1.0, 1.0});
    EXPECT(run(quiet, 1, 1) == Run(quiet, rate), "a master that's asked nothing does something");
    const float twice = peak(run(quiet, 2, 1));
    EXPECT(std::fabs(twice - 10000) < 20, "twice as loud is %f of 5000", twice);
    const float rounded = peak(run(quiet, 2, 2));
    EXPECT(std::fabs(rounded - 10000) < 20, "a quiet sound is squeezed to %f", rounded);
    float plain = 1, squeezed = 1;
    const float a = peak(run(loud, 1, 1, &plain)), b = peak(run(loud, 1, 2, &squeezed));
    EXPECT(a <= Limiter::kCeiling * 1.0001f && b <= Limiter::kCeiling * 1.0001f && b > Limiter::kCeiling * 0.9f, "peaks %f %f", a, b);
    EXPECT(plain < 0.57f && squeezed > 0.99f, "limited to %f, squeezed to %f", plain, squeezed);
    // The rounding only ever goes up, and without a corner.
    float before = 0, step = 1;
    for (float x = 0; x < 70000; x += 10) {
        const float y = Master::Round(x, 2), now = (y - before) / 10;
        EXPECT(x == 0 || (now >= -1e-3f && now < step + 0.01f), "at %.0f it rises by %f after %f", x, now, step);
        EXPECT(Master::Round(-x, 2) == -y, "not the same below 0");
        step = x == 0 ? 1 : now;
        before = y;
    }
}

}  // namespace

int main() {
    for (double rate : {32000.0, 44100.0, 48000.0, 192000.0}) {
        QuietIsUnchanged(rate);
        AttackAndRelease(rate);
    }
    for (int channels : {1, 2, 6}) {
        LoudStaysUnderCeiling(48000, channels);
    }
    LoudStaysUnderCeiling(24000, 2);
    Linked();
    Loudness();
    if (g_failures != 0) {
        std::printf("%d failures\n", g_failures);
        return 1;
    }
    std::printf("all passed\n");
    return 0;
}
