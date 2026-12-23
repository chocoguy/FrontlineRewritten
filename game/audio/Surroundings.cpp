#include "audio/Surroundings.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "ai/AIFilter.h"
#include "player/PlayerObject.h"
#include "world/Scene.h"

namespace frontline {
namespace surroundings {

namespace {

// To be tuned by ear (E5.8).
const float kWallCutoff = 1200.0f;  // Hz, of a sound that's blocked
const float kWallGain = 0.56f;      // 5 dB down
const float kSpeech = 0.5f;         // dialogue gets half of it
const float kClearFor = 15.0f;      // m: from here on, half the treble's reach for twice the distance
const float kLateFrom = 20.0f, kLateAll = 40.0f;  // m: between them the delay sets in
const float kSpeedOfSound = 343.0f;
const float kLatest = 0.5f;  // s

// The room (E5.7). How much of the sound each surface swallows, by the disc's
// numbers for its footsteps and impacts. (Which is which: by where they are, and
// their sparks, dust or splinters. The unsure ones are small.)
float Swallows(int surface) {
    switch (surface) {
    case 7: return 0.08f;   // stone, by far the most
    case 6: return 0.1f;    // metal
    case 2: return 0.12f;   // glass
    case 11: return 0.05f;  // water
    case 12:
    case 13: return 0.15f;  // wood
    case CAIFilterGlobal::kMechanic: return 0.15f;
    case 5: return 0.45f;   // earth
    case 10: return 0.55f;  // grass
    default: return 0.22f;
    }
}
const float kReach = 45.0f;     // m: nothing nearer is open
const float kFloor = 0.5f;      // the floor's part, next to all that's above
const float kEcho = 0.45f;      // how loud: a stone room of 2 or 3 m gives 5 dB less than the sound
const float kLongest = 3.5f;    // s
const float kOpenFrom = 0.8f;   // more open than this, the echoes go
const float kMoves = 0.4f;      // s: how fast the room changes with the player

enum { kTests = 8, kStartTests = 24 };  // lines a frame, for sounds playing and starting

// The lines around the player: rings of them at three heights, one straight up
// and one down. Each ring counts by how much of the sky is at its height.
struct Ring {
    int lines;
    float up;     // sine of the height
    float share;
};
const Ring kRings[] = {{12, 0.14f, 0.342f}, {12, 0.57f, 0.424f}, {8, 0.9f, 0.205f}, {1, 1.0f, 0.029f}};
enum { kRingLines = 33, kLines = kRingLines + 1, kLinesAFrame = 2 };

struct {
    bool known;
    int next;
    float distance[kLines];  // kReach if open
    float swallows[kLines];
    float size;       // as last measured
    NativeRoom goal;  // to where it moves
    NativeRoom now;
} s_room;

CVector3 s_ear;
int s_frame;
int s_left, s_leftStarting;
int s_tests;
float s_took, s_most;

bool Off(const char* name) {
    const char* env = getenv(name);
    return env != NULL && strcmp(env, "0") == 0;
}

bool DistanceOn() {
    static const bool s_on = !Off("FRONTLINE_DISTANCE");
    return s_on;
}

bool Blocked(const CVector3& from, const CVector3& to, const ISceneNode* ignore) {
    s_tests++;
    return CAIFilterGlobal::CheckVisionLinePast(CAIFilterRealPosition(from.x, from.y, from.z),
                                                CAIFilterRealPosition(to.x, to.y, to.z), ignore) != 0;
}

// What the lines have found: the usual formulas of rooms (Eyring's), with the
// open parts as walls that swallow everything.
void Work() {
    float open = 0.0f, lost = 0.0f, size = 0.0f;
    int line = 0;
    for (const Ring& ring : kRings) {
        for (int i = 0; i < ring.lines; i++, line++) {
            const float share = ring.share / (float)ring.lines;
            const float distance = s_room.distance[line];
            open += distance >= kReach ? share : 0.0f;
            lost += share * s_room.swallows[line];
            size += share * logf(distance > 0.5f ? distance : 0.5f);
        }
    }
    lost = (lost + kFloor * s_room.swallows[line]) / (1.0f + kFloor);
    size = expf(size);  // (the middle one, so a corridor is as wide as it is, not as long)
    const float wide = size > 2.0f ? size : 2.0f;  // (behind a crate is no cell)
    NativeRoom& goal = s_room.goal;
    const float decay = 0.04f * wide / -logf(1.0f - (lost < 0.98f ? lost : 0.98f)) * (1.0f - 0.4f * open);
    goal.decay = decay < 0.15f ? 0.15f : decay < kLongest ? decay : kLongest;
    // The echoes' power against the sound's own a meter away: 10 dB of it, as
    // they are, make 3 here, or a cell would drown and a street be dead.
    const float power = 2.65f * (1.0f - lost) / (wide * wide * lost);
    const float closed = open > kOpenFrom ? (1.0f - open) / (1.0f - kOpenFrom) : 1.0f;
    goal.level = kEcho * powf(power, 0.16f) * closed * closed;
    goal.bright = 0.55f - 0.2f * open;
    // Another size is another room (platform/src/sound/reverb.h): not for one
    // odd measurement.
    if (!s_room.known || (size < goal.size * 1.25f && size * 1.25f > goal.size) ||
        (size < s_room.size * 1.25f && size * 1.25f > s_room.size)) {
        goal.size = size;
    }
    s_room.size = size;
    if (!s_room.known) {
        s_room.known = true;
        s_room.now = goal;
    }
    static const bool s_trace = getenv("FRONTLINE_SOUND_TRACE") != NULL;
    static NativeRoom s_told;
    if (s_trace && (fabsf(goal.level - s_told.level) > 0.02f || fabsf(goal.decay / s_told.decay - 1.0f) > 0.2f ||
                    fabsf(goal.size / s_told.size - 1.0f) > 0.25f)) {
        fprintf(stderr, "[room] at %.1f %.1f %.1f: %.0f%% open, swallows %.2f, %.1f m: echoes %.1f dB, %.2f s\n", s_ear.x,
                s_ear.y, s_ear.z, open * 100.0f, lost, size, 20.0f * log10f(goal.level > 1e-4f ? goal.level : 1e-4f), goal.decay);
        s_told = goal;
    }
}

void Measure() {
    if (g_scene.m_world == NULL) {
        return;
    }
    for (int i = 0; i < kLinesAFrame; i++) {
        const int line = s_room.next;
        CVector3 to(0.0f, 0.0f, -1.0f);
        int first = 0;
        for (const Ring& ring : kRings) {
            if (line < first + ring.lines) {
                const float a = 6.2831853f * ((float)(line - first) + (first & 8 ? 0.5f : 0.0f)) / (float)ring.lines;
                const float across = sqrtf(1.0f - ring.up * ring.up);
                to = CVector3(across * cosf(a), across * sinf(a), ring.up);
                break;
            }
            first += ring.lines;
        }
        int surface = 0;
        const u64 began = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
        const float at = CAIFilterGlobal::FindVisionBlock(
            CAIFilterRealPosition(s_ear.x, s_ear.y, s_ear.z),
            CAIFilterRealPosition(s_ear.x + to.x * kReach, s_ear.y + to.y * kReach, s_ear.z + to.z * kReach), &surface);
        s_took += (float)(clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - began) * 1e-3f;
        s_tests++;
        s_room.distance[line] = at >= 0.0f ? at * kReach : kReach;
        s_room.swallows[line] = at >= 0.0f ? Swallows(surface) : 1.0f;
        s_room.next = (line + 1) % kLines;
        if (s_room.next == 0) {
            Work();
        }
    }
    if (s_room.known) {
        const float move = 1.0f - expf(-1.0f / (60.0f * kMoves));
        NativeRoom &now = s_room.now, &goal = s_room.goal;
        now.level += (goal.level - now.level) * move;
        now.decay += (goal.decay - now.decay) * move;
        now.bright += (goal.bright - now.bright) * move;
        now.size = goal.size;
    }
}

}  // namespace

const NativeRoom& Room() { return s_room.now; }

void Reset() { memset(&s_room, 0, sizeof(s_room)); }

bool WallsOn() {
    static const bool s_on = !Off("FRONTLINE_OCCLUSION");
    return s_on;
}

void Frame(CPlayerObject* player) {
    const CVector3 before = s_ear;
    player->m_camera.GetPosition(s_ear);
    if (DistanceTo(before) > 5.0f) {
        Reset();  // put somewhere else, not walked: another room at once
    }
    s_frame++;
    s_left = kTests;
    s_leftStarting = kStartTests;
    static const bool s_echoes = !Off("FRONTLINE_REVERB");
    if (s_echoes) {
        Measure();
    }
}

int Now() { return s_frame; }

float DistanceTo(const CVector3& at) {
    CVector3 d;
    d.Sub(at, s_ear);
    return d.Length();
}

bool Test(Walls& walls, const CVector3& at, const ISceneNode* from, float clear, bool starting) {
    int& left = starting ? s_leftStarting : s_left;
    // (Restarting a level, its scripts start before the world is back.)
    if (left <= 0 || g_scene.m_world == NULL) {
        return false;
    }
    float blocked = 0.0f;
    CVector3 d;
    d.Sub(at, s_ear);
    const float distance = d.Length();
    if (distance > 1.0f && distance > clear) {
        const u64 began = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
        const float reach = (distance - clear) / distance;
        CVector3 to(s_ear.x + d.x * reach, s_ear.y + d.y * reach, s_ear.z + d.z * reach);
        left--;
        if (Blocked(s_ear, to, from)) {
            // Around it: what's hidden by a low wall or a doorpost still gets through.
            const float across = sqrtf(d.x * d.x + d.y * d.y);
            const float x = across > 0.01f ? -d.y / across : 1.0f;
            const float y = across > 0.01f ? d.x / across : 0.0f;
            const CVector3 above(s_ear.x, s_ear.y, s_ear.z + 0.6f);
            left -= 3;
            blocked = 0.4f;
            blocked += Blocked(above, CVector3(to.x, to.y, to.z + 1.2f), from) ? 0.3f : 0.0f;
            blocked += Blocked(s_ear, CVector3(to.x + x, to.y + y, to.z), from) ? 0.15f : 0.0f;
            blocked += Blocked(s_ear, CVector3(to.x - x, to.y - y, to.z), from) ? 0.15f : 0.0f;
        }
        const float took = (float)(clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - began) * 1e-3f;
        s_took += took;
        s_most = took > s_most ? took : s_most;
    }
    walls.target = blocked;
    if (!walls.tested) {
        walls.now = blocked;
    }
    walls.tested = true;
    walls.when = s_frame;
    return true;
}

void Settle(Walls& walls) {
    walls.now += (walls.target - walls.now) * 0.15f;
}

Air Through(const Walls& walls, float distance, float range, bool speech) {
    Air air = {1.0f, NATIVE_SOUND_OPEN};
    const float touched = range < 1.0f ? range : 1.0f;
    if (WallsOn()) {
        const float blocked = walls.now * (speech ? kSpeech : 1.0f) * (touched < 0.5f ? touched * 2.0f : 1.0f);
        air.gain = powf(kWallGain, blocked);
        air.cutoff = NATIVE_SOUND_OPEN * powf(kWallCutoff / NATIVE_SOUND_OPEN, blocked);
    }
    if (DistanceOn() && distance * touched > kClearFor) {
        const float cutoff = NATIVE_SOUND_OPEN * kClearFor / (distance * touched);
        air.cutoff = 1.0f / sqrtf(1.0f / (air.cutoff * air.cutoff) + 1.0f / (cutoff * cutoff) -
                                  1.0f / (NATIVE_SOUND_OPEN * NATIVE_SOUND_OPEN));
    }
    return air;
}

float Delay(float distance) {
    if (!DistanceOn() || distance <= kLateFrom) {
        return 0.0f;
    }
    float in = (distance - kLateFrom) / (kLateAll - kLateFrom);
    in = in < 1.0f ? in * in * (3.0f - 2.0f * in) : 1.0f;
    const float delay = in * distance / kSpeedOfSound;
    return delay < kLatest ? delay : kLatest;
}

void Cost(int* tests, float* took, float* most) {
    *tests = s_tests;
    *took = s_took;
    *most = s_most;
    s_tests = 0;
    s_took = s_most = 0.0f;
}

}  // namespace surroundings
}  // namespace frontline
