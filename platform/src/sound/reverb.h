// The room the sounds are in: one reverb for all of them, by the size, the
// decay and the strength the game measures (game/audio/Surroundings.cpp). A
// feedback delay network: 16 delay lines, each fed with a mix of them all, so
// echoes get ever denser as they fade. Part of the mixer (mixer.h), on its side.
//
// The lines' lengths are the room's size, and changing them would bend the
// pitch of what rings. So there are two rooms: when the size changes, the next
// sounds go into the other, and the first rings out.
#pragma once

#include "frontline/sound.h"

namespace frontline::sound {

class Reverb {
public:
    void SetRate(double rate);  // forgets what rings
    void Reset();               // and the place
    void Set(const NativeRoom& room) { m_room = room; }
    // Adds what `in` leaves ringing to the speakers.
    void Process(const float* in, float* const speakers[NATIVE_SPEAKERS], int frames);
    bool Quiet() const { return !m_rooms[0].on && !m_rooms[1].on; }

private:
    static constexpr int kLines = 16;
    static constexpr int kDiffusers = 4;
    static constexpr int kBlock = 64;        // frames at a time; no line is shorter
    static constexpr int kLongest = 1 << 14;  // samples: 85 ms at 192 kHz
    static constexpr int kLongestDiffuser = 1 << 12;

    struct Room {
        bool on;       // something rings
        float size;
        float input;   // moves to 1 for the room in use and to 0 for the other
        int still;     // frames since anything was heard
        int longest;   // of the lines
        int length[kLines], at[kLines];
        float gain[kLines], pole[kLines], low[kLines];  // a round's loss, more of it above
        int diffuserLength[kDiffusers], diffuserAt[kDiffusers];
        float diffuser[kDiffusers][kLongestDiffuser];
        float line[kLines][kLongest];
    };

    void Begin(Room& r, float size);
    void Tune(Room& r);
    void Play(Room& r, const float* in, float target, float* const* speakers, int offset, int frames);

    double m_rate = 48000.0;
    NativeRoom m_room = {};             // as asked
    float m_level = 0.0f;               // moving to it
    float m_decay = 0.0f, m_bright = 0.0f;
    int m_now = 0;                      // the room in use
    float m_steady = 0.0f;              // what the input's steady part is
    Room m_rooms[2] = {};
};

}  // namespace frontline::sound
