// Checks the native mixer (platform/src/sound/) without the game: the codecs,
// loops, pitch, gains, ends, stops and streams, the resampler's quality, and
// the queues with a game thread and a mixing thread at once.
//   build/ninja/tests/mixertest/frontline_mixertest

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <thread>
#include <vector>

#include "crunch.h"
#include "mixer.h"
#include "speakers.h"
#include "test.h"

using namespace frontline::sound;

int g_failures;
void EngineChecks(bool crunched);  // engine.cpp

namespace {

// The speakers' buffers.
struct Out {
    std::vector<float> data[kSpeakers];
    void Render(Mixer& m, int frames, int block = 160) {
        float* p[kSpeakers];
        for (int at = 0; at < frames; at += block) {
            const int n = std::min(block, frames - at);
            for (int s = 0; s < kSpeakers; s++) {
                data[s].resize(data[s].size() + n);
                p[s] = data[s].data() + data[s].size() - n;
            }
            m.Render(p, n);
        }
    }
    const std::vector<float>& Left() const { return data[NATIVE_SPEAKER_LEFT]; }
};

std::unique_ptr<Mixer> Make(double rate, Resampling kind) { return std::make_unique<Mixer>(rate, kind); }

// ADPCM blocks whose samples are the nibbles themselves times 2^scale (filter 0
// with no prediction): sample i is Nibble(i) << scale.
int Nibble(int i) { return i * 5 % 16 - 8; }
std::vector<uint8_t> Plain(int samples, int scale) {
    std::vector<uint8_t> out((samples + 13) / 14 * 8);
    for (int i = 0; i < samples; i++) {
        uint8_t* block = &out[i / 14 * 8];
        block[0] = (uint8_t)scale;
        block[1 + i % 14 / 2] |= (Nibble(i) & 0xF) << (i & 1 ? 0 : 4);
    }
    return out;
}

NativeSound Adpcm(const std::vector<uint8_t>& data, int samples, double rate) {
    NativeSound s = {};
    s.format = NATIVE_SOUND_ADPCM;
    s.data = data.data();
    s.samples = samples;
    s.loopStart = s.loopEnd = -1;
    s.rate = rate;
    return s;
}

const float kLeft[kSpeakers] = {1.0f};

void Play(Mixer& m, int voice, const NativeSound& s) {
    m.Start(voice, s);
    m.Volume(voice, 1.0f, 0);
    m.Pan(voice, kLeft, 0);
}

void Codecs() {
    std::printf("codecs\n");
    // ADPCM with prediction, against the recurrence written out.
    std::vector<uint8_t> data(8 * 40);
    uint32_t r = 1;
    for (uint8_t& b : data) {
        b = (uint8_t)((r = r * 1103515245 + 12345) >> 16);
    }
    NativeSound s = Adpcm(data, 14 * 40, 32000);
    for (int i = 0; i < 16; i++) {
        s.coefs[i] = (short)((i * 977) % 3000 - 1000);
    }
    for (size_t b = 0; b < data.size(); b += 8) {
        data[b] &= 0x7B;
    }
    AdpcmDecoder d;
    d.Start(s);
    std::vector<float> got(14 * 40 + 5);
    int n = 0;
    for (int run : {1, 13, 14, 3, 100, 1000}) {  // in uneven runs
        n += d.Read(got.data() + n, std::min(run, (int)got.size() - n));
    }
    EXPECT(n == 14 * 40, "%d samples", n);
    int h1 = 0, h2 = 0, wrong = 0;
    for (int i = 0; i < n; i++) {
        const uint8_t* b = &data[i / 14 * 8];
        int nibble = i & 1 ? b[1 + i % 14 / 2] & 15 : b[1 + i % 14 / 2] >> 4;
        nibble -= nibble >= 8 ? 16 : 0;
        const int f = b[0] >> 4;
        int v = nibble * (1 << (b[0] & 15)) + ((1024 + s.coefs[f * 2] * h1 + s.coefs[f * 2 + 1] * h2) >> 11);
        v = v < -32768 ? -32768 : v > 32767 ? 32767 : v;
        wrong += got[i] != (float)v;
        h2 = h1;
        h1 = v;
    }
    EXPECT(wrong == 0, "%d of %d ADPCM samples wrong", wrong, n);

    // XA: filter 0, shift 12 gives the nibbles; filter 1 leaks by 15/16.
    std::vector<uint8_t> xa(30);
    xa[0] = 0x0C;
    for (int i = 1; i < 15; i++) {
        xa[i] = 0x18;  // 1, -8
    }
    xa[15] = 0x1C;  // then nothing but the last sample dying away
    NativeSound x = {};
    x.format = NATIVE_SOUND_XA;
    x.data = xa.data();
    x.samples = 50;
    XaDecoder dec;
    dec.Start(x);
    std::vector<float> f(60);
    n = dec.Read(f.data(), 7);
    n += dec.Read(f.data() + n, 60 - n);
    EXPECT(n == 50, "%d samples", n);
    EXPECT(f[0] == 1.0f && f[1] == -8.0f && f[27] == -8.0f, "%f %f %f", f[0], f[1], f[27]);
    EXPECT(f[28] == -7.5f && std::fabs(f[29] + 7.03125f) < 1e-5f, "%f %f", f[28], f[29]);
}

void Exact() {
    std::printf("a sound at the output's rate\n");
    const int kSamples = 1000;
    const std::vector<uint8_t> data = Plain(kSamples, 8);
    auto m = Make(32000, Resampling::kLinear);
    Play(*m, 3, Adpcm(data, kSamples, 32000));
    EXPECT(!m->Ended(3), "ended before it began");
    Out out;
    out.Render(*m, 960);
    EXPECT(!m->Ended(3) && m->Position(3) == 960, "at %d", m->Position(3));
    out.Render(*m, 340, 113);
    EXPECT(m->Ended(3), "at %d", m->Position(3));
    int wrong = 0;
    for (int i = 0; i < 1300; i++) {
        wrong += out.Left()[i] != (i < kSamples ? (float)(Nibble(i) * 256) : 0.0f);
    }
    EXPECT(wrong == 0, "%d samples wrong", wrong);
    for (int s = 1; s < kSpeakers; s++) {
        for (float v : out.data[s]) {
            wrong += v != 0.0f;
        }
    }
    EXPECT(wrong == 0, "sound in a speaker it isn't panned to");

    // Silence first.
    NativeSound late = Adpcm(data, kSamples, 32000);
    late.start = -200;
    Play(*m, 3, late);
    Out after;
    after.Render(*m, 400);
    EXPECT(after.Left()[199] == 0.0f && after.Left()[200] == (float)(Nibble(0) * 256) &&
               after.Left()[300] == (float)(Nibble(100) * 256),
           "%f %f", after.Left()[199], after.Left()[200]);
    EXPECT(m->Position(3) == 200, "at %d", m->Position(3));
}

void Loops() {
    std::printf("loops\n");
    const int kSamples = 300, kFrom = 101, kTo = 250;
    const std::vector<uint8_t> data = Plain(kSamples, 8);
    NativeSound s = Adpcm(data, kSamples, 32000);
    s.loopStart = kFrom;
    s.loopEnd = kTo;
    auto m = Make(32000, Resampling::kLinear);
    Play(*m, 0, s);
    Out out;
    out.Render(*m, 5000, 77);
    int wrong = 0, at = 0;
    for (int i = 0; i < 5000; i++) {
        wrong += out.Left()[i] != (float)(Nibble(at) * 256);
        at = at == kTo ? kFrom : at + 1;
    }
    EXPECT(wrong == 0, "%d samples wrong", wrong);
    EXPECT(!m->Ended(0) && m->Position(0) == at, "at %d, not %d", m->Position(0), at);
}

void Gains() {
    std::printf("gains, ramps and stops\n");
    // A steady level: a stream of ones.
    auto m = Make(32000, Resampling::kLinear);
    NativeSound s = {};
    s.format = NATIVE_SOUND_STREAM;
    s.rate = 32000;
    m->Start(5, s);
    const std::vector<float> ones(4000, 1.0f);
    EXPECT(m->Feed(5, ones.data(), 4000) == 4000, "no room");
    m->Volume(5, 0.5f, 0);
    float pan[kSpeakers] = {};
    pan[NATIVE_SPEAKER_RIGHT] = 1.0f;
    m->Pan(5, pan, 0);
    Out out;
    out.Render(*m, 160);
    const auto& right = out.data[NATIVE_SPEAKER_RIGHT];
    EXPECT(right[10] == 0.5f, "%f", right[10]);
    m->Volume(5, 1.0f, 320);
    out.Render(*m, 480);
    EXPECT(std::fabs(right[160] - (0.5f + 0.5f / 320)) < 1e-5f, "first ramped frame %f", right[160]);
    EXPECT(std::fabs(right[160 + 159] - 0.75f) < 1e-4f, "half way %f", right[319]);
    EXPECT(right[160 + 319] == 1.0f && right[639] == 1.0f, "arrived at %f", right[479]);
    // A stop fades the last level out.
    m->Stop(5, 17);
    out.Render(*m, 160);
    EXPECT(std::fabs(right[640] - 16.0f / 17) < 1e-5f && std::fabs(right[655] - 1.0f / 17) < 1e-5f && right[656] == 0.0f,
           "%f %f %f", right[640], right[655], right[656]);
    EXPECT(m->Ended(5), "still playing");
    // A sound started at once on the same voice, over what's fading.
    const std::vector<uint8_t> data = Plain(100, 4);
    m->Start(5, s);
    m->Feed(5, ones.data(), 100);
    m->Volume(5, 1.0f, 0);
    m->Pan(5, pan, 0);
    Out again;
    again.Render(*m, 20);
    m->Stop(5, 100);
    m->Start(5, Adpcm(data, 100, 32000));
    again.Render(*m, 50);
    EXPECT(std::fabs(again.data[NATIVE_SPEAKER_RIGHT][20] - 0.99f) < 1e-5f, "%f", again.data[NATIVE_SPEAKER_RIGHT][20]);
}

// The tone filter: what it lets through, and that it starts, moves and opens
// again without a step.
void Tones() {
    std::printf("tones\n");
    const auto level = [](double hz, float cutoff) {
        auto m = Make(48000, Resampling::kSinc);
        NativeSound s = {};
        s.format = NATIVE_SOUND_STREAM;
        s.rate = 48000;
        std::vector<float> sine(7000);
        for (int i = 0; i < 7000; i++) {
            sine[i] = (float)std::sin(2 * M_PI * hz * i / 48000);
        }
        m->Start(3, s);
        m->Tone(3, cutoff, 0);
        m->Volume(3, 1.0f, 0);
        m->Pan(3, kLeft, 0);
        m->Feed(3, sine.data(), 7000);
        Out out;
        out.Render(*m, 6400);
        double sum = 0;
        for (int i = 1600; i < 6400; i++) {
            sum += out.Left()[i] * out.Left()[i];
        }
        return 10 * std::log10(sum / 4800 * 2);
    };
    EXPECT(std::fabs(level(100, 1000)) < 0.05, "100 Hz under 1000: %f dB", level(100, 1000));
    EXPECT(std::fabs(level(1000, 1000) + 3.01) < 0.1, "at the cutoff: %f dB", level(1000, 1000));
    EXPECT(std::fabs(level(4000, 1000) + 24.3) < 0.7, "two octaves above: %f dB", level(4000, 1000));
    EXPECT(std::fabs(level(12000, NATIVE_SOUND_OPEN)) < 0.05, "open: %f dB", level(12000, NATIVE_SOUND_OPEN));

    // Open is exactly as without: the same sound twice.
    const std::vector<uint8_t> data = Plain(3000, 6);
    auto a = Make(48000, Resampling::kSinc), b = Make(48000, Resampling::kSinc);
    Play(*a, 0, Adpcm(data, 3000, 32000));
    Play(*b, 0, Adpcm(data, 3000, 32000));
    b->Tone(0, 50000.0f, 0);
    Out outA, outB;
    outA.Render(*a, 4000);
    outB.Render(*b, 4000);
    EXPECT(outA.Left() == outB.Left(), "open changes the sound");

    // A steady level stays one through every change, of the output's rate too.
    auto m = Make(48000, Resampling::kSinc);
    NativeSound s = {};
    s.format = NATIVE_SOUND_STREAM;
    s.rate = 32000;
    const std::vector<float> ones(8000, 1.0f);
    m->Start(5, s);
    m->Volume(5, 1.0f, 0);
    m->Pan(5, kLeft, 0);
    m->Feed(5, ones.data(), 8000);
    Out out;
    out.Render(*m, 640);
    m->Tone(5, 500.0f, 320);
    out.Render(*m, 1600);
    m->Tone(5, NATIVE_SOUND_OPEN, 320);
    out.Render(*m, 1600);
    m->Tone(5, 2000.0f, 0);
    m->SetRate(44100);
    out.Render(*m, 640);
    float off = 0;
    for (size_t i = 200; i < out.Left().size(); i++) {
        off = std::max(off, std::fabs(out.Left()[i] - 1.0f));
    }
    EXPECT(off < 0.002f, "a steady level moves by %f", off);

    // A late start: silence first, as long as asked, then the sound whole.
    auto late = Make(32000, Resampling::kLinear), now = Make(32000, Resampling::kLinear);
    NativeSound sound = Adpcm(data, 3000, 32000);
    Play(*now, 0, sound);
    sound.start = -1000;
    Play(*late, 0, sound);
    Out outLate, outNow;
    outNow.Render(*now, 3000);
    outLate.Render(*late, 4000);
    int wrong = 0;
    for (int i = 0; i < 4000; i++) {
        wrong += outLate.Left()[i] != (i < 1000 ? 0.0f : outNow.Left()[i - 1000]);
    }
    EXPECT(wrong == 0, "%d samples of a late sound wrong", wrong);
}

// Paused (its rate 0), a sound fades out rather than hold its last sample, and
// goes on where it was.
void Pauses() {
    std::printf("pauses\n");
    auto m = Make(48000, Resampling::kSinc);
    NativeSound s = {};
    s.format = NATIVE_SOUND_STREAM;
    s.rate = 48000;
    std::vector<float> sine(8000);
    for (int i = 0; i < 8000; i++) {
        sine[i] = 10000.0f * (float)std::cos(2 * M_PI * 100 * i / 48000);
    }
    m->Start(4, s);
    m->Volume(4, 1.0f, 0);
    m->Pan(4, kLeft, 0);
    m->Feed(4, sine.data(), 8000);
    Out out;
    out.Render(*m, 960);  // two whole turns: at the top
    m->Rate(4, 0.0);
    out.Render(*m, 4800);
    const int at = m->Position(4);
    m->Rate(4, 48000.0);
    out.Render(*m, 2400);
    const auto& x = out.Left();
    float step = 0;
    for (size_t i = 100; i < x.size(); i++) {
        step = std::max(step, std::fabs(x[i] - x[i - 1]));
    }
    EXPECT(step < 200.0f, "it clicks: a step of %.0f", step);
    EXPECT(std::fabs(x[1100]) > 1.0f && x[960 + 300] == 0.0f && x[5700] == 0.0f, "paused, it's at %f", x[5700]);
    EXPECT(m->Position(4) > at, "it doesn't go on");
    float off = 0;
    for (size_t i = 5760 + 300; i < x.size(); i++) {
        off = std::max(off, std::fabs(x[i] - sine[i - 4800]));
    }
    EXPECT(off < 20.0f, "afterwards it's off by %f", off);
}

// The room's echoes of a sound: noise (or a tone at `hz`) for `burst` seconds,
// then what rings, as two speakers hear it.
struct Echoes {
    std::vector<float> side[2];
    std::vector<float> back;
    double power;  // of all the echoes, over the sound's own
    double rate;

    // What's left after `at` seconds (Schroeder's backward sum), in dB.
    double Left(double at) const {
        double all = 0, after = 0;
        for (const auto& x : side) {
            for (size_t i = 0; i < x.size(); i++) {
                const double e = (double)x[i] * x[i];
                all += e;
                after += i >= at * rate ? e : 0;
            }
        }
        return 10 * std::log10(after / all);
    }
};

Echoes Echo(const NativeRoom& room, double rate, double hz = 0, double burst = 0.02) {
    auto m = Make(rate, Resampling::kSinc);
    m->OnlyRoom(true);
    m->Room(room);
    NativeSound s = {};
    s.format = NATIVE_SOUND_STREAM;
    s.rate = rate;
    const int n = (int)(burst * rate);
    std::vector<float> x(n);
    uint32_t r = 7;
    double own = 0;
    for (int i = 0; i < n; i++) {
        if (i % (int)(rate / 44100) == 0) {  // (as much below 22 kHz at any rate)
            r = r * 1664525 + 1013904223;
        }
        x[i] = hz > 0 ? 8000.0f * (float)(std::sin(2 * M_PI * hz * i / rate) * std::sin(M_PI * i / n)) : (float)(int32_t)r * (8000.0f / 0x1p31f);
        own += (double)x[i] * x[i];
    }
    m->Start(2, s);
    m->Volume(2, 1.0f, 0);
    m->Send(2, 1.0f, 0);
    m->Pan(2, kLeft, 0);
    m->Feed(2, x.data(), n);
    Out out;
    out.Render(*m, (int)(rate * (room.decay * 1.3 + 0.3)), 480);
    Echoes e;
    e.rate = rate;
    double sum = 0;
    for (int side = 0; side < 2; side++) {
        const auto &front = out.data[side], &back = out.data[NATIVE_SPEAKER_BACK_LEFT + side];
        for (size_t i = 0; i < front.size(); i++) {
            e.side[side].push_back(front[i] + back[i] * (float)M_SQRT1_2);
            sum += (double)e.side[side][i] * e.side[side][i];
        }
    }
    e.back = out.data[NATIVE_SPEAKER_BACK_LEFT];
    e.power = sum / own;
    return e;
}

void Room() {
    std::printf("the room\n");
    // As long and as strong as asked, in a small room, a hall and a street, at
    // any output's rate.
    for (double rate : {44100.0, 48000.0, 96000.0}) {
        for (const NativeRoom& room : {NativeRoom{0.5f, 0.4f, 0.99f, 3.0f, 0}, NativeRoom{0.5f, 1.2f, 0.99f, 4.0f, 0},
                                       NativeRoom{0.5f, 3.0f, 0.99f, 12.0f, 0}, NativeRoom{0.5f, 1.0f, 0.99f, 25.0f, 0}}) {
            const Echoes e = Echo(room, rate);
            // (From 5 dB down to 35, as rooms are measured.)
            double t5 = 0, t35 = 0;
            for (double at = 0.0; at < room.decay * 1.2; at += 0.005) {
                const double left = e.Left(at);
                t5 = left > -5 ? at : t5;
                t35 = left > -35 ? at : t35;
            }
            const double decay = (t35 - t5) * 2, power = 10 * std::log10(e.power / 0.25);
            EXPECT(std::fabs(decay / room.decay - 1) < 0.15, "%.0f Hz, %.0f m: %.2f s for %.2f", rate, room.size, decay, room.decay);
            EXPECT(std::fabs(power) < 2.0, "%.0f Hz, %.0f m, %.1f s: %.1f dB off its strength", rate, room.size, room.decay, power);
            // Dense: like noise, not single echoes, once each path is walked
            // twice. (Of noise a third lies past its deviation.)
            const int from = (int)((0.02 + 4 * std::max(room.size, 3.5f) / 343) * rate), window = (int)(0.04 * rate);
            double square = 0;
            int past = 0;
            for (int i = 0; i < window; i++) {
                square += (double)e.side[0][from + i] * e.side[0][from + i];
            }
            for (int i = 0; i < window; i++) {
                past += (double)e.side[0][from + i] * e.side[0][from + i] > square / window;
            }
            EXPECT(past > window * 0.26, "%.0f Hz, %.0f m: density %.2f", rate, room.size, past / (window * 0.317));
        }
    }
    // Treble fades sooner.
    const NativeRoom hall = {0.5f, 2.0f, 0.5f, 8.0f, 0};
    const double low = Echo(hall, 48000, 500, 0.05).Left(0.5), high = Echo(hall, 48000, 5000, 0.05).Left(0.5);
    EXPECT(std::fabs(low + 14) < 3 && std::fabs(high + 28) < 5, "half a second later 500 Hz is at %.1f dB, 5 kHz at %.1f", low, high);

    // Both sides hear another echo, mono the same, and none behind.
    Echoes e = Echo(hall, 48000);
    double both = 0, own = 0;
    for (size_t i = 0; i < e.side[0].size(); i++) {
        both += (double)e.side[0][i] * e.side[1][i];
        own += (double)e.side[0][i] * e.side[0][i];
    }
    EXPECT(std::fabs(both / own) < 0.2, "the sides are %.2f alike", both / own);
    NativeRoom mono = hall;
    mono.mono = 1;
    const double wide = e.power;
    e = Echo(mono, 48000);
    EXPECT(e.side[0] == e.side[1] && e.back == std::vector<float>(e.back.size(), 0.0f), "mono isn't");
    EXPECT(std::fabs(10 * std::log10(e.power / wide)) < 1, "mono is %.1f dB off", 10 * std::log10(e.power / wide));

    // What isn't sent isn't touched, bit for bit; what no room is, neither.
    const std::vector<uint8_t> data = Plain(3000, 6);
    Out outs[3];
    for (int i = 0; i < 3; i++) {
        auto m = Make(48000, Resampling::kSinc);
        if (i == 1) {
            m->Room(hall);
        }
        Play(*m, 0, Adpcm(data, 3000, 32000));
        m->Send(0, i == 2 ? 1.0f : 0.0f, 0);
        outs[i].Render(*m, 5000);
    }
    EXPECT(outs[0].data[0] == outs[1].data[0] && outs[0].data[0] == outs[2].data[0], "a dry sound has changed");

    // Another room: what rings goes on as it was, but for the new sounds'. Then
    // silence, and not a trace of a level that was held.
    auto stays = Make(48000, Resampling::kSinc), moves = Make(48000, Resampling::kSinc);
    Out outStays, outMoves;
    for (auto [m, out] : {std::pair{stays.get(), &outStays}, std::pair{moves.get(), &outMoves}}) {
        m->OnlyRoom(true);
        m->Room(hall);
        Play(*m, 0, Adpcm(data, 3000, 32000));
        m->Send(0, 1.0f, 0);
        out->Render(*m, 9600);
    }
    NativeRoom cell = hall;
    cell.size = 3.0f;
    moves->Room(cell);
    outStays.Render(*stays, 19200);
    outMoves.Render(*moves, 19200);
    float off = 0;
    for (size_t i = 0; i < outStays.Left().size(); i++) {
        off = std::max(off, std::fabs(outStays.Left()[i] - outMoves.Left()[i]));
    }
    EXPECT(off < 1.0f, "another room changes what rings by %f", off);
    Out rest;
    rest.Render(*moves, 48000 * 6);
    EXPECT(rest.Left().back() == 0.0f, "never silent: %g", rest.Left().back());

    auto held = Make(48000, Resampling::kSinc);
    held->OnlyRoom(true);
    held->Room(hall);
    NativeSound s = {};
    s.format = NATIVE_SOUND_STREAM;
    s.rate = 48000;
    const std::vector<float> ones(8000, 10000.0f);
    held->Start(1, s);
    held->Volume(1, 1.0f, 0);
    held->Send(1, 1.0f, 0);
    Out steady;
    for (int i = 0; i < 30; i++) {
        held->Feed(1, ones.data(), 4800);
        steady.Render(*held, 4800);
    }
    float left = 0;
    for (size_t i = steady.Left().size() - 4800; i < steady.Left().size(); i++) {
        left = std::max(left, std::fabs(steady.Left()[i]));
    }
    EXPECT(left < 30.0f, "a level held for three seconds rings at %f", left);

    // What it costs: both rooms ringing.
    static Reverb reverb;
    reverb.SetRate(48000);
    std::vector<float> noise(480), sides[kSpeakers];
    float* p[kSpeakers];
    for (int i = 0; i < kSpeakers; i++) {
        sides[i].resize(480);
        p[i] = sides[i].data();
    }
    for (int i = 0; i < 480; i++) {
        noise[i] = (float)(i * 7919 % 4001 - 2000);
    }
    const auto began = std::chrono::steady_clock::now();
    for (int i = 0; i < 1000; i++) {
        reverb.Set(i / 50 % 2 ? hall : cell);
        reverb.Process(noise.data(), p, 480);
    }
    const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
    std::printf("  10 s of it took %.0f ms\n", took * 1000);
}

void Streams() {
    std::printf("streams\n");
    auto m = Make(32000, Resampling::kLinear);
    NativeSound s = {};
    s.format = NATIVE_SOUND_STREAM;
    s.rate = 32000;
    float next = 1.0f;
    std::vector<float> chunk;
    auto feed = [&](int n) {
        chunk.resize(n);
        for (float& v : chunk) {
            v = next++;
        }
        const int took = m->Feed(9, chunk.data(), n);
        next -= (float)(n - took);
        return took;
    };
    Play(*m, 9, s);
    Out out;
    for (int i = 0; i < 100; i++) {  // more than the ring holds, in all
        feed(700);
        out.Render(*m, 480);
    }
    int wrong = 0;
    for (size_t i = 0; i < out.Left().size(); i++) {
        wrong += out.Left()[i] != (float)(i + 1);
    }
    EXPECT(wrong == 0, "%d samples wrong", wrong);
    // Runs dry: silence, not an end; then goes on.
    out.Render(*m, 32000);
    EXPECT(!m->Ended(9) && out.Left().back() == 0.0f, "ended");
    const int played = m->Position(9);
    EXPECT(played == (int)next - 1, "played %d of %d", played, (int)next - 1);
    feed(1000);
    Out more;
    more.Render(*m, 500);
    EXPECT(more.Left()[499] != 0.0f, "nothing after running dry");
    // Started again: what the first left unplayed is dropped.
    Play(*m, 9, s);
    next = 5.0f;
    feed(100);
    Out fresh;
    fresh.Render(*m, 50);
    EXPECT(fresh.Left()[0] == 5.0f, "%f", fresh.Left()[0]);
}

// How much of `x` isn't the best-fitting tone at `hz`, in dB below it.
double Impurity(const std::vector<float>& x, size_t from, double hz, double rate, double* level) {
    double sc = 0, ss = 0, cc = 0, xs = 0, xc = 0;
    for (size_t i = from; i < x.size(); i++) {
        const double w = 2 * M_PI * hz * (double)i / rate, a = std::sin(w), b = std::cos(w);
        ss += a * a, cc += b * b, sc += a * b, xs += x[i] * a, xc += x[i] * b;
    }
    const double det = ss * cc - sc * sc, A = (xs * cc - xc * sc) / det, B = (xc * ss - xs * sc) / det;
    double tone = 0, rest = 0;
    for (size_t i = from; i < x.size(); i++) {
        const double w = 2 * M_PI * hz * (double)i / rate, t = A * std::sin(w) + B * std::cos(w);
        tone += t * t;
        rest += (x[i] - t) * (x[i] - t);
    }
    *level = std::hypot(A, B);
    return 10 * std::log10(rest / tone);
}

// Plays a tone as a stream, resampled.
double Tone(Resampling kind, double hz, double from, double to, double* level) {
    auto m = Make(to, kind);
    NativeSound s = {};
    s.format = NATIVE_SOUND_STREAM;
    s.rate = from;
    Play(*m, 1, s);
    Out out;
    double t = 0;
    for (int i = 0; i < 40; i++) {
        std::vector<float> in(m->Space(1));
        for (float& v : in) {
            v = (float)(10000.0 * std::sin(2 * M_PI * hz * t++ / from));
        }
        m->Feed(1, in.data(), (int)in.size());
        out.Render(*m, 400);
    }
    return Impurity(out.Left(), 400, hz, to, level);
}

void Quality() {
    std::printf("resampling\n");
    double level;
    double off = Tone(Resampling::kSinc, 1000, 22050, 48000, &level);
    EXPECT(off < -75 && std::fabs(level - 10000) < 20, "1 kHz, 22.05 to 48 kHz: %.1f dB, level %.0f", off, level);
    off = Tone(Resampling::kSinc, 12000, 32000, 48000, &level);
    EXPECT(off < -60 && std::fabs(level - 10000) < 300, "12 kHz, 32 to 48 kHz: %.1f dB, level %.0f", off, level);
    const double linear = Tone(Resampling::kLinear, 12000, 32000, 48000, &level);
    EXPECT(linear > off + 30, "linear is as good: %.1f dB", linear);
    // Down: what the output can't hold must go, not fold back.
    Tone(Resampling::kSinc, 1000, 48000, 32000, &level);
    EXPECT(std::fabs(level - 10000) < 30, "1 kHz, 48 to 32 kHz: level %.0f", level);
    auto m = Make(32000, Resampling::kSinc);
    NativeSound s = {};
    s.format = NATIVE_SOUND_STREAM;
    s.rate = 48000;
    Play(*m, 0, s);
    std::vector<float> in(8000);
    for (size_t i = 0; i < in.size(); i++) {
        in[i] = (float)(10000.0 * std::sin(2 * M_PI * 22000 * (double)i / 48000));
    }
    m->Feed(0, in.data(), 8000);
    Out out;
    out.Render(*m, 5000);
    float most = 0;
    for (size_t i = 200; i < 5000; i++) {
        most = std::max(most, std::fabs(out.Left()[i]));
    }
    EXPECT(most < 30, "22 kHz folds back at %.0f of 10000", most);
}

// 1999 mode's compression, against the format written out.
void Compression() {
    std::printf("1999 mode's compression\n");
    static const int kF[5][2] = {{0, 0}, {60, 0}, {115, -52}, {98, -55}, {122, -60}};
    // A block taken apart with one filter and one step, the 4 bits by the way:
    // what the console plays for them.
    const auto play = [](int filter, int shift, int nibble, int h1, int h2) {
        const int v = ((nibble * 4096) >> shift) + ((h1 * kF[filter][0] + h2 * kF[filter][1] + 32) >> 6);
        return v < -32768 ? -32768 : v > 32767 ? 32767 : v;
    };
    BuildCrunch();
    // The interpolation, against values of the console's own table (of 32768ths).
    static const struct {
        double at;
        int shares[4];
    } kTable[] = {{0.0, {0x12C7, 0x59B3, 0x1307, -1}}, {0.25, {-1, -1, 0x26AD, 0x27}}, {0.5, {0x19C, 0x3DEF, 0x3E4C, 0x1A8}},
                  {0.75, {-1, -1, 0x520C, 0x6FD}}};
    for (const auto& row : kTable) {
        float shares[4];
        CrunchShares(row.at, shares);
        for (int t = 0; t < 4; t++) {
            if (row.shares[t] >= 0) {
                EXPECT(std::fabs(shares[t] - row.shares[t] / 32768.0) < 0.01, "at %.2f, sample %d: %.4f, not %.4f", row.at, t,
                       shares[t], row.shares[t] / 32768.0);
            }
        }
    }
    uint32_t r = 3;
    for (int kind = 0; kind < 5; kind++) {
        int h1 = 0, h2 = 0, wrong = 0, used[5] = {};
        double signal = 0, noise = 0, bestNoise = 0;
        for (int b = 0; b < 400; b++) {
            float in[kCrunchBlock], out[kCrunchBlock];
            for (int i = 0; i < kCrunchBlock; i++) {
                const int t = b * kCrunchBlock + i;
                r = r * 1664525 + 1013904223;
                const double hiss = (int32_t)r / 0x1p31;
                in[i] = (float)(kind == 0   ? 12000 * std::sin(t * 0.1)
                                : kind == 1 ? 40000 * std::sin(t * 1.9)  // past full scale
                                : kind == 2 ? 9000 * hiss
                                : kind == 3 ? 20 * std::sin(t * 0.3) + 3 * hiss
                                            : 0);
            }
            const int before1 = h1, before2 = h2;
            const SpuBlock block = CrunchSamples(in, out, h1, h2);
            used[block.filter]++;
            int a = before1, c = before2;
            double error = 0;
            for (int i = 0; i < kCrunchBlock; i++) {
                const int v = play(block.filter, block.shift, block.bits[i], a, c);
                wrong += out[i] != (float)v || block.bits[i] < -8 || block.bits[i] > 7 || block.shift < 0 || block.shift > 12;
                c = a;
                a = v;
                const double x = std::fmin(std::fmax(in[i], -32768.0), 32767.0);
                error += (v - x) * (v - x);
                signal += x * x;
            }
            wrong += h1 != a || h2 != c;
            // The best there is: every filter with every step.
            double least = 1e30;
            for (int f = 0; f < 5; f++) {
                for (int s = 0; s <= 12; s++) {
                    int p = before1, q = before2;
                    double sum = 0;
                    for (int i = 0; i < kCrunchBlock; i++) {
                        const double x = std::fmin(std::fmax(in[i], -32768.0), 32767.0);
                        int v = 0;
                        double off = 1e30;
                        for (int n = -8; n < 8; n++) {
                            const int y = play(f, s, n, p, q);
                            if (std::fabs(y - x) < off) {
                                off = std::fabs(y - x);
                                v = y;
                            }
                        }
                        sum += off * off;
                        q = p;
                        p = v;
                    }
                    least = std::min(least, sum);
                }
            }
            noise += error;
            bestNoise += least;
        }
        EXPECT(wrong == 0, "kind %d: %d samples aren't what the console would play", kind, wrong);
        if (kind == 4) {
            EXPECT(noise == 0, "silence isn't");
            continue;
        }
        const double ratio = 10 * std::log10(signal / noise), loss = 10 * std::log10(noise / bestNoise);
        std::printf("  kind %d: %.1f dB of noise below the sound, %.1f dB more than the least; filters %d %d %d %d %d\n", kind, ratio,
                    loss, used[0], used[1], used[2], used[3], used[4]);
        // (Of the quietest, whose noise is rounding, more is lost by not trying every step.)
        EXPECT(ratio > 14 && loss < (kind == 3 ? 5 : 2), "kind %d: %.1f dB, %.1f from the best", kind, ratio, loss);
    }
}

// 1999 mode's voices: all of a voice's ways, through the compression.
void Crunched() {
    std::printf("1999 mode's voices\n");
    const auto make = [](double rate = 48000, double low = 11025) {
        auto m = Make(rate, Resampling::kSinc);
        m->SetCrunch(low, low);
        return m;
    };
    NativeSound stream = {};
    stream.format = NATIVE_SOUND_STREAM;
    stream.rate = 32000;

    // Set back, it's as if it had never been.
    const std::vector<uint8_t> noise = Plain(6000, 10);
    {
        auto a = Make(48000, Resampling::kSinc), b = make();
        b->SetCrunch(0, 0);
        Out outA, outB;
        for (auto [m, out] : {std::pair{a.get(), &outA}, std::pair{b.get(), &outB}}) {
            Play(*m, 0, Adpcm(noise, 6000, 32000));
            out->Render(*m, 12000);
        }
        EXPECT(outA.Left() == outB.Left(), "off, it still changes the sound");
    }

    // A tone keeps its pitch and its loudness, and gains some dirt. The rate
    // of each kind of voice is its own.
    const auto tone = [&](double hz, double low, double rate, double* level) {
        auto m = Make(rate, Resampling::kSinc);
        m->SetCrunch(1000, low);
        Play(*m, 1, stream);
        Out out;
        double t = 0;
        for (int i = 0; i < 60; i++) {
            std::vector<float> in(m->Space(1));
            for (float& v : in) {
                v = (float)(10000.0 * std::sin(2 * M_PI * hz * t++ / 32000));
            }
            m->Feed(1, in.data(), (int)in.size());
            out.Render(*m, 400);
        }
        return Impurity(out.Left(), 800, hz, rate, level);
    };
    for (double rate : {8000.0, 16000.0, 44100.0, 48000.0, 96000.0, 192000.0}) {
        double level;
        const double dirt = tone(400, 11025, rate, &level);
        EXPECT(std::fabs(level / 10000 - 1) < 0.05 && dirt < -20 && dirt > -60, "400 Hz at %.0f: %.1f dB, level %.0f", rate, dirt, level);
    }
    double level, high;
    const double dirt = tone(3000, 11025, 48000, &level), less = tone(3000, 18900, 48000, &high);
    std::printf("  3 kHz: level %.2f, dirt %.1f dB; as a stream: %.2f, %.1f dB\n", level / 10000, dirt, high / 10000, less);
    EXPECT(level > 3000 && high > level && less < dirt - 3, "3 kHz: %.0f and %.0f, %.1f and %.1f dB", level, high, dirt, less);
    tone(7000, 11025, 48000, &level);
    EXPECT(level < 300, "7 kHz can't be, at 11 kHz: level %.0f", level);

    // A loop goes round at its own length, for good.
    {
        NativeSound s = Adpcm(noise, 6000, 32000);
        s.loopStart = 1000;
        s.loopEnd = 4199;  // 3,200 samples: 4,800 frames
        auto m = make();
        Play(*m, 0, s);
        Out out;
        out.Render(*m, 48000, 77);
        EXPECT(!m->Ended(0), "a loop ends");
        const auto& x = out.Left();
        double same = 0, other = 0, all = 0;
        for (int i = 20000; i < 40000; i++) {
            same += x[i] * x[i + 4800];
            other += x[i] * x[i + 4500];
            all += x[i] * x[i];
        }
        EXPECT(same / all > 0.9 && other / all < 0.5, "it repeats by %.2f, and by %.2f off its length", same / all, other / all);
        // The position is what's been read: a block ahead of what's heard, at most.
        const int heard = 1000 + (32000 - 1000) % 3200, ahead = (m->Position(0) - heard + 3200) % 3200;
        EXPECT(ahead <= 28 * 32000 / 11025 + 1, "at %d, %d ahead", m->Position(0), ahead);
    }

    // A sound that breaks off at its loudest: it starts at once, is all heard,
    // ends in silence, and hardly later.
    for (double rate : {12000.0, 22050.0, 32000.0, 44100.0}) {
        std::vector<uint8_t> loud(8 * 300);
        for (size_t i = 0; i < loud.size(); i++) {
            loud[i] = i % 8 == 0 ? 11 : 0x77;  // 14336 throughout
        }
        auto m = make();
        Play(*m, 0, Adpcm(loud, 4200, rate));
        Out out;
        const int length = (int)(4200 / rate * 48000);
        while (!m->Ended(0) && out.Left().size() < 48000) {
            out.Render(*m, 64, 64);
        }
        const auto& x = out.Left();
        const int late = (int)x.size() - length;
        EXPECT(late >= 0 && late < 48 * 9, "%.0f Hz: over %d frames late", rate, late);
        EXPECT(x[48] > 10000 && x[length - 48] > 10000, "%.0f Hz: a millisecond in %.0f, before the end %.0f", rate, x[48], x[length - 48]);
        EXPECT(x.back() == 0.0f, "%.0f Hz: it's cut off at %.0f", rate, x.back());
        Out after;
        after.Render(*m, 480);
        EXPECT(after.Left() == std::vector<float>(480, 0.0f), "something is left");
    }
    {
        auto m = make();
        Play(*m, 1, Adpcm(noise, 0, 32000));
        Out out;
        out.Render(*m, 480);
        EXPECT(m->Ended(1), "an empty sound plays on");
    }

    // Paused, it fades out and goes on where it was.
    {
        auto m = make();
        std::vector<float> sine(8000);
        for (int i = 0; i < 8000; i++) {
            sine[i] = 10000.0f * (float)std::cos(2 * M_PI * 100 * i / 32000);
        }
        Play(*m, 4, stream);
        m->Feed(4, sine.data(), 8000);
        Out out;
        out.Render(*m, 960);
        m->Rate(4, 0.0);
        out.Render(*m, 4800);
        const int at = m->Position(4);
        out.Render(*m, 480);
        EXPECT(m->Position(4) == at, "paused, it goes on");
        m->Rate(4, 32000.0);
        out.Render(*m, 2400);
        const auto& x = out.Left();
        float step = 0, off = 0;
        for (size_t i = 100; i < x.size(); i++) {
            step = std::max(step, std::fabs(x[i] - x[i - 1]));
        }
        EXPECT(step < 600, "it clicks: a step of %.0f", step);
        EXPECT(x[960 + 300] == 0.0f && x[6200] == 0.0f, "paused, it's at %f", x[6200]);
        for (size_t i = 6240 + 600; i < x.size(); i++) {  // (within a block of where it was)
            float least = 1e9f;
            for (int d = -130; d <= 130; d++) {
                least = std::min(least, std::fabs(x[i] - 10000.0f * (float)std::cos(2 * M_PI * 100 * ((int)i - 5280 + d) / 48000)));
            }
            off = std::max(off, least);
        }
        EXPECT(off < 900, "afterwards it's off by %.0f", off);
    }

    // A stream that runs dry is all heard, waits without ending, and goes on at
    // once with what comes next.
    {
        auto m = make(48000, 18900);
        Play(*m, 9, stream);
        const std::vector<float> ones(3200, 8000.0f);  // 100 ms
        for (int turn = 0; turn < 3; turn++) {
            m->Feed(9, ones.data(), 3200);
            Out out;
            out.Render(*m, 9600);
            int heard = 0;
            for (float v : out.Left()) {
                heard += v > 4000;
            }
            EXPECT(std::abs(heard - 4800) < 60, "turn %d: %d frames of 4800", turn, heard);
            EXPECT(out.Left()[60] > 4000 && out.Left().back() == 0.0f, "turn %d: %.0f, then %.0f", turn, out.Left()[60], out.Left().back());
        }
        EXPECT(!m->Ended(9) && m->Position(9) == 9600, "at %d", m->Position(9));
    }

    // Every voice at once, at the highest rates.
    {
        for (bool on : {false, true}) {
            auto m = Make(48000, Resampling::kSinc);
            m->SetCrunch(on ? 11025 : 0, on ? 18900 : 0);
            NativeSound s = Adpcm(noise, 6000, 44100);
            s.loopStart = 0;
            s.loopEnd = 5999;
            for (int v = 0; v < kVoices; v++) {
                s.rate = 30000 + v * 200;
                Play(*m, v, s);
            }
            float buffers[kSpeakers][512];
            float* p[kSpeakers];
            for (int i = 0; i < kSpeakers; i++) {
                p[i] = buffers[i];
            }
            double most = 0;
            const auto began = std::chrono::steady_clock::now();
            for (int i = 0; i < 48000 * 5 / 512; i++) {
                const auto from = std::chrono::steady_clock::now();
                std::memset(buffers, 0, sizeof(buffers));
                m->Render(p, 512);
                most = std::max(most, std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count());
            }
            const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
            std::printf("  64 voices%s: 5 s took %.0f ms, a buffer of 10.7 ms %.2f at most\n", on ? ", crunched" : "", took * 1000, most * 1000);
#if !__has_feature(thread_sanitizer)
            EXPECT(took < 2.5, "too slow");
#endif
        }
    }
}

// One thread plays, moves and stops sounds on every voice as fast as it can,
// as the game would in seconds; the other mixes. What's freed after a stop has
// gone through must not be read (the sanitizer's job); streams must arrive whole.
void Threads(bool crunched) {
    std::printf(crunched ? "two threads, crunched\n" : "two threads\n");
    static Mixer m(48000, Resampling::kSinc);
    m.SetCrunch(crunched ? 11025 : 0, crunched ? 18900 : 0);
    std::atomic<bool> done{false};
    std::thread mixing([&] {
        float buffers[kSpeakers][256];
        float* p[kSpeakers];
        for (int s = 0; s < kSpeakers; s++) {
            p[s] = buffers[s];
        }
        while (!done.load()) {
            std::memset(buffers, 0, sizeof(buffers));
            m.Render(p, 256);
        }
    });
    const std::vector<uint8_t> data = Plain(5000, 6);
    uint32_t r = 7;
    auto random = [&](int n) { return (int)((r = r * 1103515245 + 12345) >> 16) % n; };
    std::vector<float> chunk(1000, 100.0f);
    int fed = 0;
    NativeSound stream = {};
    stream.format = NATIVE_SOUND_STREAM;
    stream.rate = 32000;
    Play(m, 63, stream);
    for (int i = 0; i < 60000; i++) {
        const int v = random(48);
        switch (random(6)) {
        case 0:
            Play(m, v, Adpcm(data, 5000, 20000 + random(30000)));
            break;
        case 1:
            m.Stop(v, random(100));
            break;
        case 2: {
            float pan[kSpeakers] = {0.3f, 0.4f, 0, 0, 0.2f, 0.1f};
            m.Pan(v, pan, random(400));
            break;
        }
        case 3:
            m.Rate(v, 10000 + random(80000));
            break;
        case 4:
            m.Ended(v);
            m.Position(v);
            break;
        case 5:
            m.Tone(v, 100.0f + random(30000), random(400));
            m.Send(v, random(100) * 0.01f, random(400));
            m.Room({random(100) * 0.01f, 0.1f + random(30) * 0.1f, 0.5f, 2.0f + random(20), 0});
            break;
        }
        fed += m.Feed(63, chunk.data(), std::min(1000, m.Space(63)));
        if (i % 50 == 0) {
            std::this_thread::sleep_for(std::chrono::microseconds(200));
        }
    }
    for (int i = 0; i < 2000 && m.Position(63) < fed; i++) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    EXPECT(m.Position(63) == fed, "stream played %d of %d", m.Position(63), fed);
    for (int v = 0; v < kVoices; v++) {
        m.Stop(v, 0);
    }
    for (int i = 0; i < 2000 && !m.Ended(63); i++) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    int playing = 0;
    for (int v = 0; v < kVoices; v++) {
        playing += !m.Ended(v);
    }
    EXPECT(playing == 0, "%d still playing", playing);
    EXPECT(m.Lost() == 0, "%u commands lost", m.Lost());
    done = true;
    mixing.join();
}

// A stream alone: no commands pass between the threads to order them, so the
// ring's own counters have to.
void ThreadedStream() {
    std::printf("two threads, one stream\n");
    static Mixer m(32000, Resampling::kLinear);
    NativeSound stream = {};
    stream.format = NATIVE_SOUND_STREAM;
    stream.rate = 32000;
    Play(m, 0, stream);
    const int kTotal = 2000000;
    std::atomic<bool> done{false};
    int wrong = 0;
    std::thread mixing([&] {
        float buffers[kSpeakers][160];
        float* p[kSpeakers];
        for (int s = 0; s < kSpeakers; s++) {
            p[s] = buffers[s];
        }
        int next = 1;
        while (!done.load(std::memory_order_relaxed)) {
            std::memset(buffers, 0, sizeof(buffers));
            m.Render(p, 160);
            for (float v : buffers[0]) {
                if (v != 0.0f) {  // (silence where it ran dry)
                    wrong += v != (float)next;
                    next = (int)v % 1000 + 1;
                }
            }
        }
        wrong += next != kTotal % 1000 + 1;
    });
    float chunk[500];
    for (int fed = 0; fed < kTotal;) {
        const int n = std::min(500, kTotal - fed);
        for (int i = 0; i < n; i++) {
            chunk[i] = (float)((fed + i) % 1000 + 1);
        }
        fed += m.Feed(0, chunk, n);
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    done.store(true, std::memory_order_relaxed);
    mixing.join();
    EXPECT(wrong == 0, "%d samples wrong", wrong);
}

void FullQueue() {
    std::printf("a queue nobody reads\n");
    auto m = Make(48000, Resampling::kLinear);
    for (int i = 0; i < 20000; i++) {
        m->Volume(1, 1.0f, 0);
    }
    EXPECT(m->Lost() == 20000 - 8192, "%u lost", m->Lost());
    Out out;
    out.Render(*m, 10);
    Play(*m, 1, Adpcm(Plain(1, 1), 0, 32000));
    out.Render(*m, 10);
    EXPECT(m->Ended(1), "an empty sound plays on");
}

void Speakers() {
    std::printf("speakers\n");
    enum { L = 1, R, C, LFE, LS, RS, LSD = 10, RSD, RL = 33, RR };
    auto plan = [](std::vector<uint32_t> labels, bool surround = true) {
        return PlanOutput(44100, labels.data(), (int)labels.size(), surround);
    };
    auto is = [](const Output& o, std::vector<int> speakers, bool center) {
        if (!o.surround || o.center != center || o.channels != (int)speakers.size() || o.rate != 44100) {
            return false;
        }
        for (size_t i = 0; i < speakers.size(); i++) {
            if (o.speaker[i] != speakers[i]) {
                return false;
            }
        }
        return true;
    };
    enum { kL, kR, kC, kSub, kBL, kBR };
    EXPECT(is(plan({L, R, C, LFE, LS, RS}), {kL, kR, kC, kSub, kBL, kBR}, true), "5.1");
    EXPECT(is(plan({L, R, LFE, C, LS, RS}), {kL, kR, kSub, kC, kBL, kBR}, true), "5.1 as some HDMI has it");
    EXPECT(is(plan({L, C, R, LS, RS, LFE}), {kL, kC, kR, kBL, kBR, kSub}, true), "5.1 as films have it");
    EXPECT(is(plan({L, R, C, LFE, LS, RS, RL, RR}), {kL, kR, kC, kSub, kBL, kBR, -1, -1}, true), "7.1");
    EXPECT(is(plan({L, R, C, LFE, RL, RR, LSD, RSD}), {kL, kR, kC, kSub, -1, -1, kBL, kBR}, true), "7.1 by other names");
    EXPECT(is(plan({L, R, C, LFE, RL, RR}), {kL, kR, kC, kSub, kBL, kBR}, true), "5.1 with the pair behind");
    EXPECT(is(plan({L, R, LS, RS}), {kL, kR, kBL, kBR}, false), "four speakers");
    EXPECT(!plan({L, R}).surround && plan({L, R}).channels == 2, "stereo");
    EXPECT(!plan({}).surround, "a device that says nothing");
    EXPECT(!plan({L, R, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF}).surround, "a studio interface");
    EXPECT(!plan({L, R, C, LFE, LS, 0}).surround, "one speaker behind only");
    EXPECT(!plan({L, R, C, LFE, LS, RS}, false).surround, "not asked for");
    EXPECT(plan({L, R, C, LFE, LS, RS}) == plan({L, R, C, LFE, LS, RS}), "equal");
    EXPECT(!(plan({L, R, C, LFE, LS, RS}) == plan({L, R, LFE, C, LS, RS})), "not equal");

    // Panning: each speaker alone at its own place, constant power between.
    const struct {
        double degrees;
        int speaker;
    } kAt[] = {{0, kC}, {30, kR}, {110, kBR}, {250, kBL}, {-110, kBL}, {330, kL}, {-30, kL}, {360, kC}, {750, kR}};
    float pan[kSpeakers];
    for (const auto& at : kAt) {
        PanAround(at.degrees, pan);
        for (int s = 0; s < kSpeakers; s++) {
            EXPECT(std::fabs(pan[s] - (s == at.speaker)) < 1e-6f, "%.0f degrees: speaker %d has %f", at.degrees, s, pan[s]);
        }
    }
    float before[kSpeakers];
    PanAround(-1, before);
    for (int d = 0; d < 720; d++) {
        PanAround(d, pan);
        double power = 0;
        float jump = 0;
        for (int s = 0; s < kSpeakers; s++) {
            power += pan[s] * pan[s];
            jump = std::max(jump, std::fabs(pan[s] - before[s]));
        }
        EXPECT(std::fabs(power - 1) < 1e-6, "%d degrees: power %f", d, power);
        EXPECT(jump < 0.06f, "%d degrees: jumps by %f", d, jump);
        std::memcpy(before, pan, sizeof(pan));
    }
    PanAround(180, pan);
    EXPECT(std::fabs(pan[kBL] - pan[kBR]) < 1e-6f && pan[kBL] > 0.7f, "straight behind: %f %f", pan[kBL], pan[kBR]);
}

}  // namespace

int main() {
    Codecs();
    Exact();
    Loops();
    Gains();
    Tones();
    Pauses();
    Room();
    Streams();
    Quality();
    Speakers();
    FullQueue();
    Compression();
    Crunched();
    Threads(false);
    Threads(true);
    ThreadedStream();
    EngineChecks(false);
    EngineChecks(true);
    std::printf(g_failures == 0 ? "all passed\n" : "%d failed\n", g_failures);
    return g_failures != 0;
}
