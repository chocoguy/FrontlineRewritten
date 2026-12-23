#include "audio/Placement.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio/Sound.h"
#include "core/Main.h"
#include "frontline/sound.h"
#include "math/Matrix.h"
#include "math/Vector.h"
#include "player/PlayerObject.h"
#include "world/SceneNode.h"
#include "ui/ShellMenu.h"
#include "world/Scene.h"

namespace frontline {
namespace placement {

int g_running = -1;

namespace {

enum { kPlaces = 2, kEvents = 192, kFresh = 12 };  // kFresh: frames a test of the walls is good for

struct Place {
    u16 azimuth;  // what the event was given for it
    float x, y, z;
};

struct Event {
    Event() { memset((void*)this, 0, sizeof(*this)); }
    int handle;
    int number;  // which event it is
    int numPlaces;
    bool turns;  // has a direction
    u16 heading;  // the player's, when the azimuths were worked out
    unsigned used;
    Place places[kPlaces];
    How how;  // the first place's, as the rest
    surroundings::Walls walls;
    bool speech;
    float echo;   // how much of it the room echoes
    float boost;  // and how much louder it is
    float delay;
    int heard;  // the last frame a voice of its played
};
Event s_events[kEvents];
unsigned s_clock;

Event s_next;  // for the next event

const NativeLoudness kAsItComes = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
NativeLoudness s_loudness = kAsItComes;

// The player as last heard of: where, and which way is right and ahead.
struct {
    bool set;
    float x, y;
    float rightX, rightY, aheadX, aheadY;
    u16 heading;
} s_listener;

const float kTurn = 65536.0f / 6.2831853f;  // azimuth units a radian

u16 ToAzimuth(float right, float ahead) {
    return right * right + ahead * ahead > 0.0001f ? (u16)(int)(kTurn * atan2f(right, ahead)) : 0;
}

// Clockwise from the world's y.
u16 Heading(const CPlayerObject* player) {
    CMatrix tm;
    player->GetTMLocalToWorld(tm);
    CVector3 ahead(0.0f, 1.0f, 0.0f);
    tm.TransformVector(ahead, ahead);
    return ToAzimuth(ahead.x, ahead.y);
}

Event* Find(int handle) {
    for (int i = 0; i < kEvents; i++) {
        if (s_events[i].used != 0 && s_events[i].handle == handle) {
            return &s_events[i];
        }
    }
    return NULL;
}

// Where the event is heard from.
CVector3 Source(const Event& e) {
    return CVector3(e.places[0].x, e.places[0].y, e.places[0].z + e.how.height);
}

// The walls for a sound that starts: as for one near it a moment ago (a gun's
// last shot), or tested now.
void FirstWalls(Event& e) {
    if (!surroundings::WallsOn() || e.how.range <= 0.0f) {
        return;
    }
    const CVector3 at = Source(e);
    for (int i = 0; i < kEvents; i++) {
        const Event& o = s_events[i];
        if (o.used == 0 || o.numPlaces == 0 || !o.walls.tested || surroundings::Now() - o.walls.when > kFresh) {
            continue;
        }
        CVector3 d;
        d.Sub(Source(o), at);
        if (d.Length() < 0.75f) {
            e.walls = o.walls;
            return;
        }
    }
    surroundings::Test(e.walls, at, e.how.from, e.how.clear, true);
}

void TraceAir(const char* what, const Event& e) {
    static const bool s_on = getenv("FRONTLINE_SOUND_TRACE") != NULL;
    if (s_on) {
        const float distance = surroundings::DistanceTo(Source(e));
        const surroundings::Air air = surroundings::Through(e.walls, distance, e.how.range, e.speech);
        fprintf(stderr, "[air] %s event %d (%d) at %.1f %.1f %.1f, %.0f m, range %.2f%s%s: blocked %.2f (going to %.2f), %.1f dB, "
                "%.0f Hz, %.0f ms late\n", what, e.handle, e.number, e.places[0].x, e.places[0].y, Source(e).z, distance, e.how.range,
                e.speech ? ", speech" : "", e.how.loud ? ", loud" : "", e.walls.now, e.walls.target,
                20.0f * log10f(air.gain), air.cutoff, e.delay * 1000.0f);
    }
}

// The one longest untouched makes room. (A tracked sound is touched every
// frame, and the rest are over long before so many others have begun.)
Event* Add(int handle) {
    Event* oldest = &s_events[0];
    for (int i = 1; i < kEvents; i++) {
        if (s_events[i].used < oldest->used) {
            oldest = &s_events[i];
        }
    }
    *oldest = Event();
    oldest->handle = handle;
    return oldest;
}

// How much of an event the room echoes (E5.7), to be tuned by ear: its number and
// category say what it is. Music, menus, pickups and the lines in the player's
// ear have none; the disc has the same for everything.
float EchoOf(const Event& e, const int* event) {
    switch (event[0]) {
    case 1: return 1.0f;   // a gun, the player's too
    case 3: return 0.8f;   // an impact
    case 4: return 0.5f;   // steps, the player's too
    case 5: return 0.3f;   // a bullet passing
    case 6: return 0.5f;   // a reload, the player's too
    case 7:
    case 14:
    case 15: return !e.turns ? 0.0f : e.speech ? 0.5f : e.how.loud ? 1.0f : 0.6f;
    default: return 0.0f;
    }
}

float BoostOf(const Event& e, const int* event) {
    // (Event 1's sound 0x18 is a grenade's pin.)
    return event[0] == 1 && event[1] != 0x18 ? s_loudness.guns : e.how.loud ? s_loudness.blasts : 1.0f;
}

}  // namespace

float HeightOf(ISceneNode* node) {
    return node == NULL ? 0.3f : node->AsSoldierObject() != NULL ? 1.5f : 0.7f;
}

u16 PlaceNext(const CVector3& pos, const CPlayerObject* player, const How& how) {
    const u16 azimuth = GetAzimuth(pos, player);
    if (s_next.numPlaces == 0) {
        s_next.how = how;
    }
    if (!g_bInMultiplayerMode && s_next.numPlaces < kPlaces) {
        Place& p = s_next.places[s_next.numPlaces++];
        p.azimuth = azimuth;
        p.x = pos.x;
        p.y = pos.y;
        p.z = pos.z;
        s_next.turns = true;
        s_next.heading = Heading(player);
        if (s_next.numPlaces == 1 && s_listener.set) {
            FirstWalls(s_next);
        }
    }
    return azimuth;
}

void TurnNext() {
    if (!g_bInMultiplayerMode && !s_next.turns && g_scene.GetPlayer(0) != NULL) {
        s_next.turns = true;
        s_next.heading = Heading(g_scene.GetPlayer(0));
    }
}

void Begin(int handle, const int* event) {
    const bool speech = (event[0] == 7 || event[0] == 14) && event[1] == 1;  // category 1: dialogue
    s_next.speech = speech || s_next.how.speech;
    const float echo = s_listener.set ? EchoOf(s_next, event) : 0.0f;
    const float boost = BoostOf(s_next, event);
    if ((s_listener.set && (s_next.turns || echo > 0.0f)) || boost != 1.0f) {
        Event* e = Add(handle);
        *e = s_next;
        e->handle = handle;
        e->used = ++s_clock;
        e->heard = surroundings::Now();
        e->number = event[0];
        e->echo = echo;
        e->boost = boost;
        if (e->numPlaces > 0) {
            if (e->how.loud) {
                e->delay = surroundings::Delay(surroundings::DistanceTo(Source(*e)));
            }
            TraceAir("begins", *e);
        }
    }
    Drop();
}

void Drop() { s_next = Event(); }

void Move(int handle, const CVector3& pos, int azimuth, const How& how) {
    if (g_bInMultiplayerMode || !s_listener.set) {
        return;
    }
    Event* e = Find(handle);
    if (e == NULL) {
        e = Add(handle);
        e->echo = 0.5f;
        e->boost = 1.0f;
    }
    e->turns = true;
    e->numPlaces = 1;
    e->places[0].azimuth = (u16)azimuth;
    e->places[0].x = pos.x;
    e->places[0].y = pos.y;
    e->places[0].z = pos.z;
    e->how = how;
    e->heading = Heading(g_scene.GetPlayer(0));
    e->used = ++s_clock;
}

// The walls of what's playing, each tested again five times a second, the
// longest untested first.
static void KeepWalls() {
    const int now = surroundings::Now();
    for (int i = 0; i < kEvents; i++) {
        surroundings::Settle(s_events[i].walls);
    }
    while (surroundings::WallsOn()) {
        Event* next = NULL;
        for (int i = 0; i < kEvents; i++) {
            Event& e = s_events[i];
            if (e.used == 0 || e.numPlaces == 0 || e.how.range <= 0.0f || now - e.heard > 6 ||
                (e.walls.tested && now - e.walls.when < kFresh)) {
                continue;
            }
            if (next == NULL || !e.walls.tested || (next->walls.tested && e.walls.when < next->walls.when)) {
                next = &e;
            }
        }
        if (next == NULL) {
            break;
        }
        const float before = next->walls.target;
        const bool first = !next->walls.tested;
        if (!surroundings::Test(next->walls, Source(*next), next->how.from, next->how.clear, false)) {
            break;
        }
        if (first || next->walls.target != before) {
            TraceAir(first ? "first tested," : "changes,", *next);
        }
    }
}

void Listen(CPlayerObject* player) {
    s_listener.set = player != NULL && !g_bInMultiplayerMode;
    if (!s_listener.set) {
        return;
    }
    CMatrix tm;
    player->GetTMLocalToWorld(tm);
    CVector3 right(1.0f, 0.0f, 0.0f);
    CVector3 ahead(0.0f, 1.0f, 0.0f);
    CVector3 pos;
    tm.TransformVector(right, right);
    tm.TransformVector(ahead, ahead);
    player->GetPosition(pos);
    s_listener.x = pos.x;
    s_listener.y = pos.y;
    s_listener.rightX = right.x;
    s_listener.rightY = right.y;
    s_listener.aheadX = ahead.x;
    s_listener.aheadY = ahead.y;
    s_listener.heading = ToAzimuth(ahead.x, ahead.y);
    surroundings::Frame(player);
    KeepWalls();
    static const bool s_on = getenv("FRONTLINE_SOUND_TRACE") != NULL;
    static int s_frames;
    if (s_on && ++s_frames % 60 == 0) {
        int tests;
        float took, most;
        surroundings::Cost(&tests, &took, &most);
        fprintf(stderr, "[air] a second: %d lines in %.0f us, one sound's %.0f at most\n", tests, took, most);
    }
}

surroundings::Air Through(int handle) {
    Event* e = s_listener.set ? Find(handle) : NULL;
    if (e == NULL || e->numPlaces == 0) {
        const surroundings::Air air = {1.0f, NATIVE_SOUND_OPEN};
        return air;
    }
    e->heard = surroundings::Now();
    return surroundings::Through(e->walls, surroundings::DistanceTo(Source(*e)), e->how.range, e->speech);
}

float Echo(int handle) {
    const Event* e = s_listener.set ? Find(handle) : NULL;
    if (e == NULL) {
        return 0.0f;
    }
    // From farther off, more of what's heard is the room.
    const float distance = e->numPlaces > 0 ? surroundings::DistanceTo(Source(*e)) : 0.0f;
    return e->echo * (1.0f + 0.5f * (distance < 20.0f ? distance / 20.0f : 1.0f));
}

float Boost(int handle) {
    const Event* e = Find(handle);
    return e != NULL ? e->boost : 1.0f;
}

float GunDistance(float distance) {
    // The disc's curve for them falls from full to nothing between 1 and 70 m,
    // half of it by 25; from 30 m on it's stretched, so guns up to 130 m away are
    // still heard.
    distance /= s_loudness.reach;
    return distance > 30.0f ? 30.0f + (distance - 30.0f) * 0.4f : distance;
}

void SetLoudness(int mission, int stage) {
    NativeLoudnessFor(mission, stage, &s_loudness);
    NativeSoundMaster(s_loudness.all, s_loudness.squeeze);
}

float Delay(int handle) {
    const Event* e = s_listener.set ? Find(handle) : NULL;
    return e != NULL ? e->delay : 0.0f;
}

bool Azimuth(int handle, int given, s8* place, u16* azimuth) {
    *azimuth = (u16)given;
    if (g_bInMultiplayerMode) {
        return given != 0;  // as given: each sound was placed for the player nearest it
    }
    const Event* e = s_listener.set ? Find(handle) : NULL;
    if (e == NULL || !e->turns) {
        return false;
    }
    if (*place < 0) {
        for (int i = 0; i < e->numPlaces && *place < 0; i++) {
            if (e->places[i].azimuth == *azimuth) {
                *place = (s8)i;
            }
        }
    }
    if (*place >= 0 && *place < e->numPlaces) {
        const Place& p = e->places[*place];
        const float x = p.x - s_listener.x;
        const float y = p.y - s_listener.y;
        *azimuth = ToAzimuth(x * s_listener.rightX + y * s_listener.rightY,
                             x * s_listener.aheadX + y * s_listener.aheadY);
        return true;
    }
    if (*azimuth == 0) {
        return false;
    }
    *azimuth = (u16)(*azimuth + e->heading - s_listener.heading);
    return true;
}

void Trace(const char* what, int voice, int handle, int given, int place, bool placed, u16 azimuth, float volume) {
    static const bool s_on = getenv("FRONTLINE_SOUND_TRACE") != NULL;
    if (s_on) {
        fprintf(stderr, "[place] %s voice %d event %d given %d %s now %d heading %d volume %.3f\n", what, voice, handle,
                (s16)given * 360 / 0x10000, !placed ? "nowhere" : place < 0 ? "turns" : place == 0 ? "place 0" : "place 1",
                (s16)azimuth * 360 / 0x10000, (s16)s_listener.heading * 360 / 0x10000, volume);
    }
}

void Reset() {
    memset((void*)s_events, 0, sizeof(s_events));
    s_listener.set = false;
    surroundings::Reset();
    s_loudness = kAsItComes;
    NativeSoundMaster(1.0f, 1.0f);
    s_clock = 0;
    Drop();
}

}  // namespace placement
}  // namespace frontline
