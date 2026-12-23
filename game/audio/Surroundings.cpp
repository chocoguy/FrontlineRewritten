#include "audio/Surroundings.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "ai/AIFilter.h"
#include "frontline/sound.h"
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

enum { kTests = 8, kStartTests = 24 };  // lines a frame, for sounds playing and starting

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

}  // namespace

bool WallsOn() {
    static const bool s_on = !Off("FRONTLINE_OCCLUSION");
    return s_on;
}

void Frame(CPlayerObject* player) {
    player->m_camera.GetPosition(s_ear);
    s_frame++;
    s_left = kTests;
    s_leftStarting = kStartTests;
}

int Now() { return s_frame; }

float DistanceTo(const CVector3& at) {
    CVector3 d;
    d.Sub(at, s_ear);
    return d.Length();
}

bool Test(Walls& walls, const CVector3& at, const ISceneNode* from, bool starting) {
    int& left = starting ? s_leftStarting : s_left;
    // (Restarting a level, its scripts start before the world is back.)
    if (left <= 0 || g_scene.m_world == NULL) {
        return false;
    }
    float blocked = 0.0f;
    CVector3 d;
    d.Sub(at, s_ear);
    const float distance = d.Length();
    if (distance > 1.0f) {
        const u64 began = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
        // Short of the place itself: an impact is on a wall, and an explosion on
        // the ground.
        const float reach = (distance - 0.3f) / distance;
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
