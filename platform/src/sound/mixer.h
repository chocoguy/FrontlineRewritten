// The mixer: voices from the game's commands into the speakers' buses, in float
// at the output's rate. Plain C++, so it's tested without the game
// (tests/mixertest).
//
// Two threads at most: the game's and the one that mixes (or two that take
// turns at it, under a lock: engine.h). Commands and streams' samples go one way through queues with
// one writer and one reader; how far each voice has played comes back in an
// atomic word. Neither side waits or allocates. The object is big (about 6 MB):
// keep it in static memory.
#pragma once

#include <atomic>
#include <cstdint>

#include "crunch.h"
#include "decode.h"
#include "frontline/sound.h"
#include "resample.h"
#include "reverb.h"

namespace frontline::sound {

constexpr int kVoices = NATIVE_SOUND_VOICES;
constexpr int kSpeakers = NATIVE_SPEAKERS;
constexpr int kRampRate = 32000;  // ramps' units a second

class Mixer {
public:
    Mixer(double rate, Resampling resampling);

    // The game's side (frontline/sound.h).
    void Start(int voice, const NativeSound& sound);
    void Stop(int voice, int ramp);
    void Volume(int voice, float volume, int ramp);
    void Pan(int voice, const float* pan, int ramp);
    void Rate(int voice, double rate);
    void Tone(int voice, float cutoff, int ramp);
    void Send(int voice, float send, int ramp);
    void Room(const NativeRoom& room);
    int Space(int voice) const;
    int Feed(int voice, const float* samples, int count);
    bool Ended(int voice) const;
    int Position(int voice) const;
    // Commands lost to a full queue: the mixing thread stood still for seconds.
    uint32_t Lost() const { return m_lost; }

    // The mixing side: adds `frames` frames to the speakers' buffers. Every
    // waiting command is carried out first.
    void Render(float* const speakers[kSpeakers], int frames);
    // Carries out the waiting commands without mixing.
    void Commands();

    // Another output rate; what plays goes on. On the mixing side.
    void SetRate(double rate);

    // 1999 mode (crunch.h): every voice by way of these low rates, in Hz: sounds
    // in memory and streams. 0: as they are. Not while the other side runs.
    void SetCrunch(double sounds, double streams);

    // Only the room's echoes are heard, not the sounds themselves (to judge them by).
    void OnlyRoom(bool only) { m_onlyRoom = only; }

    // Silence, with empty queues. Neither side may be running.
    void Reset();

    // Mixing side: how many voices play, and how long starts waited for the
    // mixer since the last call (ms).
    int Playing() const;
    struct Waits {
        int count;
        double sum, most;
    };
    Waits TakeWaits();

private:
    static constexpr int kBlock = 64;  // frames mixed at a time
    static constexpr int kPiece = 512;  // and all the voices' into the room
    static constexpr int kMaxStep = 8;
    static constexpr int kBuffer = kBlock * kMaxStep + kTaps + 8;
    static constexpr uint32_t kRing = 1u << 13;  // a stream's samples
    static constexpr uint32_t kQueue = 1u << 13;

    struct Ramp {
        float now = 0.0f, target = 0.0f, step = 0.0f;
        int left = 0;
        void Set(float to, int frames);
        void Skip(int frames);
    };

    struct Command {
        enum Kind : uint8_t { kStart, kStop, kVolume, kPan, kRate, kTone, kSend, kRoom } kind;
        uint8_t voice;
        int ramp;
        uint32_t serial;    // kStart
        uint32_t ringRead;  // kStart: where a stream's samples begin
        union {
            struct {
                NativeSound sound;
                int64_t asked;  // when (ns)
            };
            float volume;
            float pan[kSpeakers];
            double rate;
            float cutoff;
            float send;
            NativeRoom room;
        };
    };

    // A low-pass filter, 12 dB an octave (a state-variable one, which can move
    // while it runs). Its cutoff is in octaves below NATIVE_SOUND_OPEN: 0 is off.
    struct ToneFilter {
        Ramp down;
        bool on = false;
        float a1 = 0.0f, a2 = 0.0f, a3 = 0.0f;
        float s1 = 0.0f, s2 = 0.0f;
        void Process(float* x, int frames, double rate, bool moved);
        void Tune(double rate);
    };

    struct Voice {
        bool on;
        int format;
        uint32_t serial;
        AdpcmDecoder adpcm;
        XaDecoder xa;
        int lead;      // silence left before the first sample
        int position;  // the sample being heard; below 0 in the lead
        int samples, loopStart, loopEnd;
        double rate;
        uint64_t phase, step;  // 32.32; the step is to the output's rate, or to crunch's low one
        int silent;            // a stream's: how many of the buffer's last samples are no data
        int have;              // samples in the buffer; the one at the position is kBefore in
        float last;            // the last output, before its gains
        Ramp volume, send, pan[kSpeakers];
        Ramp moving;  // 0 while its rate is (the game pauses sounds so), or its last sample would hum on and click
        ToneFilter tone;
        bool retune;  // the output's rate has changed
        Crunch crunch;  // (1999 mode)
        // What a stopped sound leaves: its last level, fading.
        float tail[kSpeakers], tailSend;
        int tailLeft, tailLength;
        float buffer[kBuffer];
    };

    // How far a voice has played: its start's serial above, then whether it has
    // ended, then the position.
    static constexpr uint64_t kEndedBit = 1u << 31;

    void Push(const Command& command);
    void Do(const Command& command);
    int Frames(int ramp) const;
    double Low(const Voice& v) const { return v.format == NATIVE_SOUND_STREAM ? m_crunchStreams : m_crunchSounds; }
    uint64_t Step(const Voice& v) const;
    void Fill(Voice& v, int index, int need);
    void Read(Voice& v, int index, float* out, int count);
    void Crunched(Voice& v, int index, float* out, int frames);
    void Mix(Voice& v, int index, float* const* speakers, int offset, int frames);
    void MixTail(Voice& v, float* const* speakers, int offset, int frames);
    void Publish(Voice& v, int index, bool ended);

    double m_rate;
    double m_crunchSounds = 0.0, m_crunchStreams = 0.0;
    Waits m_waits = {};
    const Resampling m_resampling;

    Voice m_voices[kVoices];
    Reverb m_reverb;
    float m_send[kPiece];  // to it
    bool m_onlyRoom = false;

    alignas(64) std::atomic<uint32_t> m_written{0};
    alignas(64) std::atomic<uint32_t> m_read{0};
    Command m_queue[kQueue];
    uint32_t m_lost = 0;

    // The game's side.
    uint32_t m_serial[kVoices] = {};
    // Mixer to game.
    std::atomic<uint64_t> m_state[kVoices];
    // Streams.
    std::atomic<uint32_t> m_ringWritten[kVoices], m_ringRead[kVoices];
    float m_ring[kVoices][kRing];
};

}  // namespace frontline::sound
