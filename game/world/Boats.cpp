// D-Day's landing craft: see Boats.h.

#include "world/Boats.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "collision/VolBox.h"
#include "frontline/hooks.h"
#include "math/MathFun.h"
#include "math/Matrix.h"
#include "math/Vector.h"
#include "player/PlayerObject.h"
#include "render/Lighting.h"
#include "render/ParticleSystem.h"
#include "script/BuiltIns.h"
#include "script/ObjectCreation.h"
#include "world/PropertyData.h"
#include "world/Scene.h"
#include "world/StaticObject.h"

namespace boats {
namespace {

// The disc's models: with men in it, empty, and the empty one's ramp.
const int kFull = (int)0x88E2A45D, kEmpty = 0x68374D43, kRamp = (int)0xA868F433;
// What the empty boats and ramps ashore are to others: the player and bullets are stopped by them, soldiers
// aren't (game/collision/CollisionTable.cpp), as these come out of them.
const int kSolid = 19;

// The boat's own space (+y is its bow), as the player's boat has it.
const float kAfloat = -22.34f;  // the height of its origin when it floats
const float kDeck = 0.15f;
const float kHingeY = 4.07f, kHingeZ = 0.167f;
const float kRampClosed = 0.0f, kRampOpen = 1.67f;  // radians from upright to 25 degrees under level
const float kRampEndY = 5.7f, kRampEndZ = -0.56f;
const float kDeckBack = -4.0f, kDeckSide = 1.25f;

// They come this far, and slow down over the last of it.
const float kFarOff = 185.0f;
const float kSlowing = 0.55f, kBackingUp = 0.7f;  // meters a second, a second
const float kLowering = 1.3f, kRaising = 2.0f;    // seconds
// The longest one waits for its men to come out, and one that's hit takes to settle.
const float kLongestStay = 25.0f, kSettling = 5.0f;
// The player's in the way of one that would come this near him.
const float kPlayerX = 4.5f, kPlayerY = 9.0f;
// Between two that are hit.
const float kBetweenHits = 35.0f;

enum State {
    kNone,
    kComing,
    kOpening,
    kUnloading,
    kClosing,
    kLeaving,
    kWreck,
};

struct Boat {
    int state;
    int lane;
    float since;   // when its state began
    float y;       // of its middle
    float speed;
    float yaw;
    float phase;   // of its rocking
    float hitY;    // it's hit there; past the lane's end if it isn't
    float ramp;    // radians
    float nextOut; // when the next man may come out
    int left;      // men still to come out
    int side;      // of the deck, for the next
    float nextSpray;
    float roll, pitch;  // a wreck's
    CStaticObject* full;
    CStaticObject* empty;
    CStaticObject* door;
};

const NativeBeach* s_beach;
Boat s_boats[NATIVE_BEACH_MAX_LANES];  // one for each lane
float s_clock;
float s_nextBoat;
float s_nextHit;
int s_came, s_wrecks;

float Random(float lo, float hi) { return lo < hi ? MathFunRandomReal(lo, hi) : lo; }

const NativeBeachLane& LaneOf(const Boat& b) { return s_beach->lanes[b.lane]; }

void Enter(Boat& b, State state) {
    b.state = state;
    b.since = s_clock;
}

// Turned by `yaw`, its bow `pitch` up, its right side `roll` up.
CMatrix Placed(const CVector3& at, float yaw, float pitch, float roll) {
    const float cy = cosf(yaw), sy = sinf(yaw), cp = cosf(pitch), sp = sinf(pitch), cr = cosf(roll), sr = sinf(roll);
    const CVector3 front(-sy * cp, cy * cp, sp), side(cy, sy, 0.0f);
    CVector3 top;
    top.Cross(side, front);
    CMatrix tm;
    tm.Ident();
    tm.SetRight(CVector3(side.x * cr + top.x * sr, side.y * cr + top.y * sr, side.z * cr + top.z * sr));
    tm.SetFront(front);
    tm.SetUp(CVector3(top.x * cr - side.x * sr, top.y * cr - side.y * sr, top.z * cr - side.z * sr));
    tm.SetPos(at);
    return tm;
}

CMatrix PlaceOf(const Boat& b) {
    // The swell, less of it once the bow is on the ground.
    const bool ashore = b.state == kOpening || b.state == kUnloading || b.state == kClosing;
    const float swell = b.state == kWreck ? 0.15f : ashore ? 0.3f : 1.0f;
    const float t = s_clock + b.phase;
    float z = kAfloat + swell * 0.06f * sinf(1.1f * t);
    float pitch = swell * 0.022f * sinf(0.9f * t + 1.0f) + (b.state == kComing ? 0.004f * b.speed : 0.0f);
    float roll = swell * 0.03f * sinf(0.7f * t);
    if (b.state == kWreck) {
        const float part = fminf((s_clock - b.since) / kSettling, 1.0f), settled = part * part * (3.0f - 2.0f * part);
        z -= 0.42f * settled;
        pitch += b.pitch * settled;
        roll += b.roll * settled;
    }
    return Placed(CVector3(LaneOf(b).x + sinf(b.yaw) * (LaneOf(b).y - b.y), b.y, z), b.yaw, pitch, roll);
}

// A hull is solid down to the ground: whoever wades up to it is stopped by its side. (Under its
// bottom, his head would be pushed down, and he into the ground.)
CStaticObject* Hull(int crc, const CMatrix& tm) {
    const float kDown = 5.0f;
    CStaticObject* hull = NativeAddProp(crc, tm);
    if (hull != NULL) {
        CVolBox* box = (CVolBox*)hull->GetLocalBoundingVolume((ISceneNode::EVolumeType)0);
        CVector3 center(box->m_center);
        center.z -= 0.5f * kDown;
        box->SetCenter(center);
        box->SetHeight(2.0f * box->m_halfSize[2] + kDown);
    }
    return hull;
}

// `prop` there, or out of sight.
void Show(CStaticObject* prop, bool shown, const CMatrix& tm, int collision) {
    if (prop == NULL) {
        return;
    }
    prop->m_drawEnabled = shown;
    if (shown) {
        NativeMoveProp(prop, tm);
    }
    prop->SetCollisionId((EClsnId)(shown ? collision : -1));
}

void Place(Boat& b) {
    const CMatrix tm = PlaceOf(b);
    const bool there = b.state != kNone;
    const bool full = b.state == kComing;
    Show(b.full, there && full, tm, kSolid);
    Show(b.empty, there && !full, tm, kSolid);
    if (there) {
        // What's solid doesn't rock: a side that leans over whoever walks against it would push
        // him into the ground.
        CStaticObject* hull = full ? b.full : b.empty;
        const CMatrix level = Placed(CVector3(tm.m[3][0], tm.m[3][1], kAfloat), b.yaw, 0.0f, 0.0f);
        ((CVolBox*)hull->GetWorldBoundingVolume((ISceneNode::EVolumeType)0))
            ->TransformedCopy(*(const CVolBox*)hull->GetLocalBoundingVolume((ISceneNode::EVolumeType)0), level);
    }
    const float c = cosf(b.ramp), s = sinf(b.ramp);
    CMatrix door;
    door.Ident();
    door.SetFront(CVector3(0.0f, c, -s));
    door.SetUp(CVector3(0.0f, s, c));
    door.SetPos(CVector3(0.0f, kHingeY, kHingeZ));
    door.Multiply(door, tm);
    Show(b.door, there && !full, door, -1);
}

// The effect `name` at `at` in the boat's space.
void Play(const Boat& b, const char* name, const CVector3& at) {
    CParticleSystem* effect = CParticleSystem::Create(NativeEffectId(name));
    if (effect == NULL) {
        return;
    }
    CMatrix tm = Placed(CVector3(0.0f, 0.0f, 0.0f), b.yaw, 0.0f, 0.0f);
    CVector3 pos;
    PlaceOf(b).TransformPoint(pos, at);
    tm.SetPos(pos);
    effect->SetLocalToWorld(tm);
}

bool PlayerNear(const Boat& b, float ahead) {
    CPlayerObject* player = g_scene.GetPlayer(0);
    if (player == NULL) {
        return false;
    }
    CVector3 at;
    player->GetPosition(at);
    return fabsf(at.x - LaneOf(b).x) < kPlayerX && fabsf(at.y - (b.y + ahead)) < kPlayerY;
}

void Hit(Boat& b, bool trace) {
    Enter(b, kWreck);
    s_wrecks++;
    b.ramp = Random(0.0f, 0.35f);
    b.roll = Random(0.08f, 0.2f) * (Random(0.0f, 1.0f) < 0.5f ? -1.0f : 1.0f);
    b.pitch = Random(-0.02f, 0.07f);
    const char* const kBlast[] = {"ExpLgFire_Fire2",   "ExpLgFire_Smoke1", "ExpLgFire_Smoke2", "ExpLgFire_Shrap1",
                                  "expMdWater_surge1", "expMdWater_mist2", "expMdWater_breakup"};
    for (const char* name : kBlast) {
        Play(b, name, CVector3(0.0f, 0.5f, 0.6f));
    }
    // (These go on forever.)
    Play(b, "uboat_burning_fire_1_3", CVector3(0.2f, 1.2f, 0.5f));
    Play(b, "uboat_burning_fire_1_3", CVector3(-0.3f, -2.6f, 0.7f));
    Play(b, "Vehicle_Smoke", CVector3(0.0f, -2.2f, 1.2f));
    Play(b, "smoke_black", CVector3(0.0f, 0.4f, 1.3f));
    CVector3 at;
    b.full->GetPosition(at);
    if (NativeFlashLights()) {
        NativeExplosionLight(at, 9.0f);
    }
    const int kSoundBlast = 61;  // the one the player's own boat blows up with
    CVector3 none(0.0f, 0.0f, 0.0f);
    PlaySoundFromTriggerOrObject(&g_pTriggerObjects[s_beach->boatSound], g_pTriggerObjects[s_beach->boatSound].m_object,
                                 b.full, kSoundBlast, -1, none);
    if (trace) {
        fprintf(stderr, "[beach] boat in lane %d is hit at %.1f %.1f, at %.1f s\n", b.lane, at.x, at.y, s_clock);
    }
}

void Launch(int lane) {
    Boat& b = s_boats[lane];
    if (b.full == NULL) {
        CMatrix away;
        away.Ident();
        away.SetPos(CVector3(0.0f, 0.0f, -500.0f));
        b.full = Hull(kFull, away);
        b.empty = Hull(kEmpty, away);
        b.door = NativeAddProp(kRamp, away);
        if (b.full == NULL || b.empty == NULL || b.door == NULL) {
            fprintf(stderr, "[beach] no room for a landing craft, or no model of it\n");
            s_nextBoat = 1e9f;
            return;
        }
    }
    b.lane = lane;
    b.y = LaneOf(b).y - kFarOff;
    b.speed = s_beach->boatSpeed;
    b.yaw = Random(-0.05f, 0.05f);
    b.phase = Random(0.0f, 60.0f);
    b.ramp = kRampClosed;
    b.left = s_beach->boatLoad;
    b.side = 0;
    b.nextSpray = 0.0f;
    // Never the first two: they're needed, and he should see how it's meant to go.
    int doomed = s_wrecks;
    for (int i = 0; i < s_beach->numLanes; i++) {
        doomed += i != lane && s_boats[i].state == kComing && s_boats[i].hitY < LaneOf(s_boats[i]).y;
    }
    const bool hit = s_came >= 2 && doomed < s_beach->boatWrecks && s_clock >= s_nextHit &&
                     Random(0.0f, 1.0f) < s_beach->boatHit;
    if (hit) {
        s_nextHit = s_clock + kBetweenHits;
    }
    b.hitY = LaneOf(b).y + (hit ? -Random(3.0f, 24.0f) : 1000.0f);
    s_came++;
    Enter(b, kComing);
}

void Run(Boat& b, float dt, bool trace) {
    const float end = LaneOf(b).y, age = s_clock - b.since;
    switch (b.state) {
    case kComing: {
        const float left = end - b.y;
        const float most = sqrtf(2.0f * kSlowing * fmaxf(left, 0.0f)) + 0.25f;
        const bool waits = left < 45.0f && PlayerNear(b, fminf(left, 14.0f));
        const float wanted = waits ? 0.0f : fminf(most, s_beach->boatSpeed);
        b.speed += fmaxf(fminf(wanted - b.speed, 1.0f * dt), -2.5f * dt);
        b.speed = fminf(b.speed, fmaxf(most, 0.0f));
        b.y += b.speed * dt;
        if (b.speed > 3.5f && s_clock >= b.nextSpray) {
            b.nextSpray = s_clock + 2.2f;
            Play(b, "HigginsSpray_OtherBoats_Mist2", CVector3(0.0f, 5.5f, -0.4f));
        }
        if (b.y >= b.hitY && !PlayerNear(b, 0.0f)) {
            Hit(b, trace);
        } else if (b.y >= end - 0.05f) {
            b.y = end;
            b.speed = 0.0f;
            Enter(b, kOpening);
        }
        break;
    }
    case kOpening: {
        const float part = fminf(age / kLowering, 1.0f);
        b.ramp = kRampOpen * part * part;  // (it falls)
        if (part >= 1.0f) {
            b.nextOut = s_clock;
            Enter(b, kUnloading);
            if (trace) {
                fprintf(stderr, "[beach] boat in lane %d has its ramp down, at %.1f s\n", b.lane, s_clock);
            }
        }
        break;
    }
    case kUnloading:
        // (The last needs time to get off.)
        if ((b.left <= 0 && s_clock > b.nextOut + 4.5f) || age > kLongestStay) {
            Enter(b, kClosing);
            if (trace) {
                fprintf(stderr, "[beach] boat in lane %d leaves with %d men, at %.1f s\n", b.lane, b.left, s_clock);
            }
        }
        break;
    case kClosing:
        b.ramp = kRampOpen * (1.0f - fminf(age / kRaising, 1.0f));
        if (age >= kRaising) {
            b.speed = 0.0f;
            Enter(b, kLeaving);
        }
        break;
    case kLeaving:
        b.speed = fminf(b.speed + kBackingUp * dt, s_beach->boatSpeed);
        b.y -= b.speed * dt;
        if (b.y < end - kFarOff) {
            Enter(b, kNone);
        }
        break;
    }
}

}  // namespace

void Reset(const NativeBeach* beach) {
    s_beach = beach;
    memset(s_boats, 0, sizeof(s_boats));  // (their props are gone with the scene)
    s_clock = s_nextBoat = s_nextHit = 0.0f;
    s_came = s_wrecks = 0;
}

void Update(float seconds, bool comes, bool trace) {
    if (s_beach == NULL || s_beach->numLanes == 0) {
        return;
    }
    s_clock += seconds;
    int afloat = 0, clear[NATIVE_BEACH_MAX_LANES], numClear = 0;
    for (int i = 0; i < s_beach->numLanes; i++) {
        Boat& b = s_boats[i];
        if (b.state != kNone) {
            Run(b, seconds, trace);
            Place(b);
        }
        afloat += b.state != kNone && b.state != kWreck;
        if (b.state == kNone) {
            clear[numClear++] = i;
        }
    }
    if (comes && s_clock >= s_nextBoat && afloat < s_beach->boatsAtOnce && numClear != 0) {
        s_nextBoat = s_clock + Random(s_beach->boatEveryMin, s_beach->boatEveryMax);
        Launch(clear[(int)Random(0.0f, (float)numClear - 0.001f)]);
    }
}

int Ready(CVector3* start, CVector3* off) {
    for (int i = 0; s_beach != NULL && i < s_beach->numLanes; i++) {
        const Boat& b = s_boats[i];
        if (b.state != kUnloading || b.left <= 0 || s_clock < b.nextOut) {
            continue;
        }
        const CMatrix tm = PlaceOf(b);
        const float x = b.side != 0 ? 0.5f : -0.5f;
        tm.TransformPoint(*start, CVector3(x, 1.2f - 0.6f * (b.left % 3), kDeck));
        tm.TransformPoint(*off, CVector3(1.6f * x, kRampEndY + 1.0f, 0.0f));
        return i;
    }
    return -1;
}

void Sent(int boat) {
    Boat& b = s_boats[boat];
    b.left--;
    b.side ^= 1;
    b.nextOut = s_clock + Random(0.75f, 1.25f) * s_beach->boatPace;
}

bool Deck(int boat, const CVector3& at, float* z) {
    const Boat& b = s_boats[boat];
    if (b.state != kUnloading && b.state != kClosing) {
        return false;
    }
    const CMatrix tm = PlaceOf(b);
    const float dx = at.x - tm.m[3][0], dy = at.y - tm.m[3][1];
    const float x = dx * tm.m[0][0] + dy * tm.m[0][1], y = dx * tm.m[1][0] + dy * tm.m[1][1];
    if (fabsf(x) > kDeckSide || y < kDeckBack || y > kRampEndY) {
        return false;
    }
    const float down = y < kHingeY ? 0.0f : (y - kHingeY) / (kRampEndY - kHingeY);
    *z = tm.m[3][2] + kDeck + (kRampEndZ - kDeck) * down;
    return true;
}

int Aboard() {
    int men = 0;
    for (int i = 0; s_beach != NULL && i < s_beach->numLanes; i++) {
        const Boat& b = s_boats[i];
        men += b.state >= kComing && b.state <= kUnloading && b.hitY > LaneOf(b).y ? b.left : 0;
    }
    return men;
}

bool Camera(float rows[3][3], float position[3]) {
    static const char* const s_look = getenv("FRONTLINE_BOAT_LOOK");
    if (s_look == NULL || s_beach == NULL) {
        return false;
    }
    float meters = 9.0f, round = 30.0f, above = 15.0f;
    sscanf(s_look, "%f,%f,%f", &meters, &round, &above);
    const bool wreck = strstr(s_look, "wreck") != NULL;
    const Boat* seen = NULL;
    for (int i = 0; i < s_beach->numLanes; i++) {
        const Boat& b = s_boats[i];
        const bool fits = wreck ? b.state == kWreck
                                : b.state >= kOpening && b.state <= kClosing;
        if (fits && (seen == NULL || b.since > seen->since)) {
            seen = &b;
        }
    }
    if (seen == NULL) {
        return false;
    }
    const float a = round * 3.14159265f / 180.0f, up = above * 3.14159265f / 180.0f;
    const CVector3 away(sinf(a) * cosf(up), cosf(a) * cosf(up), sinf(up));
    const CVector3 right(-cosf(a), sinf(a), 0.0f), top(-sinf(a) * sinf(up), -cosf(a) * sinf(up), cosf(up));
    CVector3 at;
    PlaceOf(*seen).TransformPoint(at, CVector3(0.0f, wreck ? 0.0f : 4.5f, 0.8f));
    for (int i = 0; i < 3; i++) {
        rows[0][i] = (&right.x)[i];
        rows[1][i] = -(&away.x)[i];
        rows[2][i] = (&top.x)[i];
        position[i] = (&at.x)[i] + meters * (&away.x)[i];
    }
    return true;
}

}  // namespace boats
