// The engine around the mixer (platform/src/sound/engine.h), with a pretend
// output device: a thread asking for buffers. There's one engine a process, so
// the checks run on from each other. Not the game's threads: this one is all of
// them, as only one of them runs at a time.

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>

#include "engine.h"
#include "test.h"

using namespace frontline::sound;
using namespace std::chrono_literals;

const void* NativeSoundMemory(unsigned int) { return nullptr; }

namespace {

// Asks for `size` frames as often as they'd last at `rate`, `speed` times as fast.
struct Device {
    std::atomic<bool> on{true};
    std::atomic<float> peak{0.0f};
    std::thread thread;
    Device(double rate, int size, double speed = 1.0)
        : thread([=, this] {
              std::vector<float> left(size), right(size);
              float* speakers[2] = {left.data(), right.data()};
              auto next = std::chrono::steady_clock::now();
              while (on.load()) {
                  Render(speakers, size);
                  float most = 0.0f;
                  for (float v : left) {
                      most = std::max(most, std::fabs(v));
                  }
                  peak.store(std::max(peak.load(), most));
                  next += std::chrono::nanoseconds((int64_t)(size / rate / speed * 1e9));
                  std::this_thread::sleep_until(next);
              }
          }) {}
    ~Device() {
        on = false;
        thread.join();
    }
};

void SetDeviceRate(double rate) {
    Output o;
    o.rate = rate;
    SetOutput(o);
}

const float kLeft[NATIVE_SPEAKERS] = {1.0f};

void Play(int voice, const std::vector<uint8_t>& data, double rate) {
    NativeSound s = {};
    s.format = NATIVE_SOUND_ADPCM;
    s.data = data.data();
    s.samples = (int)data.size() / 8 * 14;
    s.loopStart = s.loopEnd = -1;
    s.rate = rate;
    NativeSoundStart(voice, &s);
    NativeSoundVolume(voice, 1.0f, 0);
    NativeSoundPan(voice, kLeft, 0);
}

// The game's clock for a while; returns how long until voice 0 ended, in ms, or -1.
int Ticks(int ms) {
    int ended = -1;
    auto next = std::chrono::steady_clock::now();
    for (int t = 0; t < ms; t += 10) {
        Tick();
        if (ended < 0 && NativeSoundEnded(0)) {
            ended = t;
        }
        next += 10ms;
        std::this_thread::sleep_until(next);
    }
    return ended;
}

}  // namespace

void EngineChecks(bool crunched) {
    std::printf(crunched ? "the same in 1999 mode\n" : "the engine, with a pretend device\n");
    std::vector<uint8_t> quarter(8 * 572, 0x37);  // 8,008 samples: a quarter of a second at 32 kHz
    for (size_t i = 0; i < quarter.size(); i += 8) {
        quarter[i] = 10;
    }
    StartEngine(true);
    SetCrunch(crunched);

    {  // Going back to a moment: it goes on just as it did from there, however
       // much else has played since. Mixed here, so both hear the same.
        SetDeviceRate(48000);
        std::vector<uint8_t> ramp(2 * 4000);
        for (size_t i = 0; i < 4000; i++) {
            const int16_t v = (int16_t)(i * 37 % 4001 - 2000);
            ramp[i * 2] = (uint8_t)(v >> 8);
            ramp[i * 2 + 1] = (uint8_t)v;
        }
        std::vector<float> left(480), right(480);
        float* speakers[2] = {left.data(), right.data()};
        auto listen = [&](std::vector<float>* heard) {
            for (int i = 0; i < 40; i++) {
                NativeSoundFeed(2, ramp.data(), std::min(480, NativeSoundSpace(2)), 0);
                Render(speakers, 480);
                if (heard != nullptr) {
                    heard->insert(heard->end(), left.begin(), left.end());
                }
            }
        };
        NativeRoom room = {0.3f, 1.0f, 0.5f, 12.0f, 0};
        NativeSoundRoom(&room);
        Play(0, quarter, 32000);  // ends on the way
        NativeSoundSend(0, 0.5f, 0);
        NativeSound loop = {};
        loop.format = NATIVE_SOUND_ADPCM;
        loop.data = quarter.data();
        loop.samples = 8008;
        loop.loopStart = 100;
        loop.loopEnd = 5000;
        loop.rate = 22050;
        NativeSoundStart(1, &loop);
        NativeSoundVolume(1, 0.3f, 0);
        NativeSoundPan(1, kLeft, 0);
        NativeSound stream = {};
        stream.format = NATIVE_SOUND_STREAM;
        stream.rate = 32000;
        NativeSoundStart(2, &stream);
        NativeSoundVolume(2, 0.5f, 8000);
        NativeSoundPan(2, kLeft, 0);
        for (int i = 0; i < 10; i++) {
            NativeSoundFeed(2, ramp.data(), 480, 0);
            Render(speakers, 480);
        }
        NativeSoundVolume(1, 0.6f, 16000);  // under way, and not yet heard of
        std::vector<uint8_t> copy(MixerSize());
        SaveMixer(copy.data());
        std::vector<float> first, second;
        listen(&first);
        const bool ended = NativeSoundEnded(0);
        for (int v = 0; v < 8; v++) {
            Play(v, quarter, 20000 + v * 3000);
            NativeSoundVolume(v, 0.1f, 0);  // (the limiter isn't put back: it mustn't have work)
        }
        listen(nullptr);
        HoldMixer();
        LoadMixer(copy.data());
        LetMixerGo();
        EXPECT(!NativeSoundEnded(0) && !NativeSoundEnded(1), "sounds that played have ended");
        listen(&second);
        EXPECT(ended && NativeSoundEnded(0), "it doesn't end as before");
        // Past the crossfade, and what the limiter looks ahead.
        size_t different = 0;
        float loud = 0.0f, most = 0.0f;
        for (size_t i = 480; i < first.size(); i++) {
            different += first[i] != second[i];
            loud = std::max(loud, std::fabs(first[i]));
            most = std::max(most, std::fabs(first[i] - second[i]));
        }
        EXPECT(different == 0, "%zu of %zu samples differ, by up to %g of %g", different, first.size(), most, loud);
        EXPECT(loud > 0.02f, "it's all silence");
        ResetEngine();
    }
    {  // It plays at the device's rate, whatever that is, and takes its time.
        for (double rate : {48000.0, 44100.0, 24000.0, 96000.0}) {
            SetDeviceRate(rate);
            Device device(rate, 512);
            Play(0, quarter, 32000);
            const int ms = Ticks(400);
            EXPECT(ms >= 230 && ms <= 300, "at %.0f Hz it took %d ms, not 250", rate, ms);
            EXPECT(device.peak > 0.05f, "silent at %.0f Hz", rate);
        }
    }
    {  // The rate changes under a sound: it goes on at the same speed.
        SetDeviceRate(48000);
        Play(0, quarter, 32000);
        {
            Device device(48000, 480);
            Ticks(120);
        }
        const int half = NativeSoundPosition(0);
        EXPECT(half > 3000 && half < 5500, "at %d after 120 ms", half);
        SetDeviceRate(24000);
        Device device(24000, 240);
        const int ms = Ticks(300);
        EXPECT(ms >= 90 && ms <= 180, "ended %d ms after the change", ms);
    }
    {  // The device stops asking: the clock takes over, so sounds still end.
        Play(0, quarter, 32000);
        const int ms = Ticks(700);
        EXPECT(ms >= 230 && ms <= 520, "without a device it ended after %d ms", ms);
        // It comes back.
        SetDeviceRate(48000);
        Device device(48000, 512);
        Play(0, quarter, 32000);
        const int again = Ticks(400);
        EXPECT(again >= 230 && again <= 300, "with it back, after %d ms", again);
    }
    {  // Six speakers: each gets its own; without a center it's shared; and a pan
       // for six goes to two when that's all there is.
        const float pan[NATIVE_SPEAKERS] = {0.1f, 0.2f, 0.3f, 0.0f, 0.4f, 0.5f};
        for (int layout = 0; layout < 3; layout++) {
            Output o;
            o.surround = layout < 2;
            o.center = layout == 0;
            SetOutput(o);
            ResetEngine();
            Play(0, quarter, 48000);
            NativeSoundPan(0, pan, 0);
            float buffers[NATIVE_SPEAKERS][2048] = {};
            float* speakers[NATIVE_SPEAKERS];
            for (int s = 0; s < NATIVE_SPEAKERS; s++) {
                speakers[s] = buffers[s];
            }
            Render(speakers, 2048);
            // Against the last speaker with a share that's never folded into.
            const float third = 0.3f * (float)M_SQRT1_2;
            const float want[3][NATIVE_SPEAKERS] = {
                {0.1f, 0.2f, 0.3f, 0.0f, 0.4f, 0.5f},
                {0.1f + third, 0.2f + third, 0.0f, 0.0f, 0.4f, 0.5f},
                {0.1f + (0.4f + 0.3f) * (float)M_SQRT1_2, 0.2f + (0.5f + 0.3f) * (float)M_SQRT1_2, 0, 0, 0, 0}};
            const float unit = buffers[1][2000] / want[layout][1];
            EXPECT(std::fabs(unit) > 0.001f, "layout %d: silent", layout);
            for (int s = 0; s < NATIVE_SPEAKERS; s++) {
                EXPECT(std::fabs(buffers[s][2000] - unit * want[layout][s]) < 1e-4f, "layout %d, speaker %d: %f, not %f",
                       layout, s, buffers[s][2000], unit * want[layout][s]);
            }
            EXPECT(NativeSoundSpeakers() == (layout < 2 ? NATIVE_SPEAKERS : 2), "%d speakers", NativeSoundSpeakers());
        }
    }
    {  // Samples are freed right after Release while the device mixes hard, and
       // used for something else: the sanitizer watches for a late read.
        Device device(48000, 256, 20.0);
        for (int i = 0; i < 3000; i++) {
            auto* data = new std::vector<uint8_t>(quarter);
            for (int v = 0; v < 8; v++) {
                Play(v, *data, 30000 + v * 1000);
            }
            if (i % 8 == 0) {
                std::this_thread::sleep_for(100us);
            }
            for (int v = 0; v < 8; v++) {
                NativeSoundStop(v, 30);
            }
            NativeSoundRelease();
            std::memset(data->data(), 0xFF, data->size());
            delete data;
            if (i % 100 == 0) {
                Tick();
            }
        }
        // As the in-place reboot does.
        Play(3, quarter, 32000);
        ResetEngine();
        EXPECT(NativeSoundEnded(3), "plays on after a reset");
    }
}
