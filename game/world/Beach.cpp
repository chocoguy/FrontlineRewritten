// D-Day's beach director: see Beach.h.

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "world/Beach.h"

#include "ai/AIFilter.h"
#include "ai/AIObject.h"
#include "ai/SoldierObject.h"
#include "ai/enhanced/AIInternal.h"
#include "frontline/beach.h"
#include "math/MathFun.h"
#include "math/Vector.h"
#include "player/PlayerObject.h"
#include "script/ObjectCreation.h"
#include "script/ScriptGameObject.h"
#include "script/ScriptMachine.h"
#include "script/ScriptMessages.h"
#include "script/ScriptObject.h"
#include "script/ScriptTypes.h"
#include "render/ScorchMarks.h"
#include "ui/FreeCamera.h"
#include "world/Boats.h"
#include "world/Corpses.h"
#include "world/Gear.h"
#include "world/PropertyData.h"
#include "world/Scene.h"

namespace beach {
namespace {

// Script events (tools/bsdis.py on DDayWader and DDay_BeachGI).
const int kEventRemove = 0x2D;     // he takes himself away
const int kEventState = 0x24;      // his animation thread goes to the state in the data
const int kEventTry = 0x4D;        // to a spawner: its timer, to see whether it may send a man
const int kEventChildGone = 0x73;  // to a spawner: its man is gone, send the next
const int kEventKilled = 0xE0;     // what a death volume sends: he's hit, wherever he is

// States of the animation thread (1), most of them the script's own ways in and
// out of a posture.
const int kStateRun = 15;           // to 48: on his feet or crawling, and what he does on the way
const int kStateCrawl = 31;
const int kLastMoveState = 48;
const int kStateHuddle = 21;        // drops, and huddles there with his head down (1 to 14)
const int kStateDive = 24;          // what the disc's dive volumes do to a running man: he ends
const int kLastDiveState = 27;      // up on one knee (49 to 57), and runs on after a while
const int kFirstKneelState = 49;
const int kStateHuddleUp = 5, kStateKneelUp = 56;  // and up again, to a run
const int kFirstDeathState = 97;
const int kFirstWadeState = 118;  // DDayWader's own states: in the water, and dying there

// From wading to a run, and past where a man who still wades does it.
const int kStateLeaveDeep = 136;
const float kOutOfDeepY = -127.0f;

// The script gets a man up again by itself. Where it rolls that (the word of DDay_BeachGI's
// second thread), and what keeps him down: huddled (state 3), whether he does, below 60; on
// one knee (49), after how many rounds.
const int kAnimThread = 1;
const int kHuddleRollWord = 0x79, kStaysDown = 99;
const int kKneelRollWord = 0x461, kKneelsOn = 100000;

// What he shouts as he huddles (PlaySound in state 7).
const int kSoundShout = 40;

const char* const kWader = "DDayWader";
const char* const kSpawner = "StartByIdObjectEndlessParade";
const char* const kDeathVolume = "DDayDeathTrigger";

const int kMaxMen = 160;
const int kMostExtra = 15;
// Boats set out for this many more than there's room for now: by the time they land there will be.
const int kAheadOfNeed = 32;
// The next man off a boat waits till the last is this far from where he starts.
const float kOnDeckApart = 1.15f;
// Off it, others can touch him again once he's this far from the player.
const float kClearOfPlayer = 1.1f;
// The men a shell gets who'd have made it otherwise (measured).
const float kShellShare = 0.12f;
const int kMaxRoute = 8;

// How near men come to what's in the way, and to each other when they get down.
const float kClear = 0.7f;
const float kBody = 0.3f;  // (nearer than kClear already, where he starts or ends)
const float kApart = 1.7f;
// A place is reached this near it.
const float kArrive = 0.9f;
// A spawner sends the next man once this one is out of the way.
const float kOffTheRamp = 3.5f;

// The machine gunners (DDayStandingMMG): their messages, and their animation thread's
// states while they fire (a burst starts at the second).
const int kMessageStart = 4;       // to a spawner
const int kMessageFire = 0x254;    // to a gunner: at the message's target
const int kMessageCease = 0x255;
const char* const kGunnerClass = "DDayStandingMMG";  // (and _NeverNVD, which derives from it)
const char* const kEmitter = "ProjectileGenerator";  // the disc's bullets from nobody
const int kFadeWord = 0x386;       // how long a dead one's script waits before it lets him go (seconds)
const float kFade = 0.5f;
const int kFirstFireState = 12, kBurstState = 13, kLastFireState = 17;
const int kGunnerDying = 6;        // his logic's states from here on
const int kEmitterDelayWord = 0x1A2, kEmitterCountWord = 0x86;  // between two bullets, and how many

// How a burst takes a man: so many rounds at him, and the time they fly.
const int kRoundsToHit = 3;
const float kFlight = 0.3f;
// If the gunner can't manage in this time (he's changing over, or out of line), another's
// burst has him.
const float kLongestAim = 5.0f;
// Men this near one who's hit may get down.
const float kNearMiss = 5.0f;
// How far past his own stretch a gunner fires without hitting anyone.
const float kOverlap = 8.0f;

// The dead stay (world/Corpses.h). Where one lies this near, the next falls a little farther on;
// and nobody gets down on one.
const float kBodiesApart = 1.7f;
const float kOffABody = 0.9f;

struct Gunner {
    TriggerObject_struct* spawner;
    BSObject* script;  // NULL: there's none now
    int id;
    CSoldierObject* soldier;
    float wakeAt;
    bool woken;
    bool alive;
    int target;        // the number of the man he fires at (-1: none)
    int mark;          // the same, if that one is to fall
    float since;       // when he turned to him
    int rounds;        // fired since
    float hitAt;       // when they get there (0: not enough yet)
    float nextTarget;
};

enum Phase {
    kGoing,    // on his feet, along his route
    kDown,     // behind something, or just down on the sand
    kHolding,  // made it: at the shingle for good
    kDying,
};

struct Point {
    float x, y;
};

struct Man {
    BSObject* script;
    int id;  // the script object's, as its slot may be used again
    int number;  // in the order they came (for the trace)
    CSoldierObject* soldier;
    int phase;
    bool released;      // his spawner has been told to send the next
    bool resting;       // the script put him down by itself (the dive volumes)
    float born;
    float since;        // when his phase began
    float upAt;         // when he may get up; during a rush, when he does
    bool called;        // he's part of a rush
    bool struck;        // the director had him hit
    bool marked;        // it's his turn: a gunner is to get him
    float markedAt;
    bool made;          // he has reached the shingle
    float deathY;       // he's hit once past it; not at all if it's beyond the shingle
    float releaseAfter;
    float dropAt;       // dying: when his gun and helmet leave him (0: they have)
    Point from;         // where he came out
    Point at;
    Point last;         // where he was when last checked for being stuck
    float lastCheck;
    int cover;          // the cover spot that's his (-1: none)
    int hold;           // his place at the shingle (-1: none)
    int boat;           // the landing craft whose deck or ramp he's on (-1: none)
    int collision;      // his collision id, while he has none
    bool untouched;     // he has none: he's coming out of a boat
    int kneel;          // how he gets down at the end of the route
    int numRoute, next;
    Point route[kMaxRoute];
};

NativeBeach s_beach;
bool s_on;
bool s_trace;
bool s_watch;  // it's off, but the trace counts the disc's own men
Man s_men[kMaxMen];
int s_numMen;
int s_coverTaken[NATIVE_BEACH_MAX_COVER];
int s_holdTaken[NATIVE_BEACH_MAX_HOLD];
float s_clock;  // seconds
float s_nextRush;
float s_nextShout;
float s_nextDismissal;
float s_nextTrace;
int s_landed, s_died, s_arrived;
int s_spared;  // who'd have fallen to a gunner who was dead
int s_emitterHits;
Gunner s_gunners[NATIVE_BEACH_MAX_GUNNERS];

// The boats' men are made by the disc's spawners, one each at a time. One that has none out
// there is asked for a man, and stands for that moment where he starts.
const int kMaxSpawners = 32;
struct Spawner {
    TriggerObject_struct* trigger;
    float place[3];  // its own
};
Spawner s_spawners[kMaxSpawners];
int s_numSpawners;
struct Request {
    int spawner;  // -1: none is asked
    int boat;
    CVector3 start, off;
    bool taken;   // it makes him
    float since;
};
Request s_request;
int s_nextSpawner;

float Random(float lo, float hi) { return lo < hi ? MathFunRandomReal(lo, hi) : lo; }

float Dist(Point a, Point b) {
    const float dx = a.x - b.x, dy = a.y - b.y;
    return sqrtf(dx * dx + dy * dy);
}

bool IsClass(const BSObject* object, const char* name) {
    return object != NULL && object->m_class != NULL && strcasecmp(object->m_class->m_name, name) == 0;
}

// The spawner a man came from, or NULL if he isn't one of the boats' men.
BSObject* SpawnerOf(const BSObject* script) {
    if (!IsClass(script, kWader) || script->m_trigger == NULL) {
        return NULL;
    }
    BSObject* spawner = script->m_trigger->m_object;
    return IsClass(spawner, kSpawner) ? spawner : NULL;
}

int Find(const BSObject* script) {
    for (int i = 0; i < s_numMen; i++) {
        if (s_men[i].script == script && s_men[i].id == script->m_uniqueID) {
            return i;
        }
    }
    return -1;
}

void Tell(const Man& m, const char* what) {
    if (s_trace) {
        fprintf(stderr, "[beach] man %d %s, at %.1f %.1f, at %.1f s\n", m.number, what, m.at.x, m.at.y, s_clock);
    }
}

int AnimState(const Man& m) { return m.script->m_threads[1].m_state; }

// Hit, by the director or by anything else (a shell).
bool IsDying(const Man& m) {
    const int logic = m.script->m_threads[0].m_state;
    const int anim = AnimState(m);
    return (logic >= 6 && logic <= 11) || (anim >= kFirstDeathState && anim < kFirstWadeState - 1) || anim == 132 ||
           anim == 133 || anim == 138 || anim == 139 || anim == 143 || anim == 144 || anim >= 148;
}

int AnimState2(const Gunner& g) { return g.script->m_threads[1].m_state; }

bool Wading(const Man& m) { return AnimState(m) >= kFirstWadeState; }

CAIObject* AI(const Man& m) {
    CAIFilterObject* filter = m.soldier->m_aiDoodad.m_pFilter;
    return filter != NULL ? filter->m_pAIObject : NULL;
}

void SetState(const Man& m, int state) {
    BSObjectTriggerEvent(m.script, kEventState, (void*)(uptr)state, NULL, false);
}

// --- ways round things ---------------------------------------------------------------------

bool Inside(const NativeBeachSolid& s, Point p, float margin) {
    return fabsf(p.x - s.x) < s.hx + margin && fabsf(p.y - s.y) < s.hy + margin;
}

// Whether the line from a to b passes through `s`, and how far along (0 to 1).
bool Crosses(const NativeBeachSolid& s, Point a, Point b, float* at) {
    const float margin = Inside(s, a, kClear) || Inside(s, b, kClear) ? kBody : kClear;
    if (Inside(s, a, margin) || Inside(s, b, margin)) {
        return false;
    }
    float enter = 0.0f, leave = 1.0f;
    const float from[2] = {a.x - s.x, a.y - s.y};
    const float step[2] = {b.x - a.x, b.y - a.y};
    const float half[2] = {s.hx + margin, s.hy + margin};
    for (int k = 0; k < 2; k++) {
        if (fabsf(step[k]) < 1e-5f) {
            if (fabsf(from[k]) >= half[k]) {
                return false;
            }
            continue;
        }
        float t0 = (-half[k] - from[k]) / step[k], t1 = (half[k] - from[k]) / step[k];
        if (t0 > t1) {
            const float t = t0;
            t0 = t1;
            t1 = t;
        }
        enter = t0 > enter ? t0 : enter;
        leave = t1 < leave ? t1 : leave;
        if (enter >= leave) {
            return false;
        }
    }
    *at = enter;
    return true;
}

// Adds the way from `a` to `b` to the man's route: straight, or past the side of the
// first thing in between that's less of a detour.
void AddWay(Man& m, Point a, Point b, int depth) {
    int first = -1;
    float nearest = 2.0f;
    for (int i = 0; i < s_beach.numSolid && depth < 4; i++) {
        float at;
        if (Crosses(s_beach.solid[i], a, b, &at) && at < nearest) {
            nearest = at;
            first = i;
        }
    }
    if (first >= 0) {
        const NativeBeachSolid& s = s_beach.solid[first];
        const float side = s.hx + kClear + 0.4f, end = s.hy + kClear + 0.05f;
        const float left = Dist(a, {s.x - side, s.y}) + Dist({s.x - side, s.y}, b);
        const float right = Dist(a, {s.x + side, s.y}) + Dist({s.x + side, s.y}, b);
        const float x = left < right ? s.x - side : s.x + side;
        const float up = b.y >= a.y ? 1.0f : -1.0f;
        const Point near = {x, s.y - up * end}, far = {x, s.y + up * end};
        if (up * (near.y - a.y) > 0.0f) {
            AddWay(m, a, near, depth + 1);
        }
        if (up * (b.y - far.y) > 0.0f) {
            if (m.numRoute < kMaxRoute - 1) {
                m.route[m.numRoute++] = far;
            }
            a = far;
        } else {
            a = near;
        }
        AddWay(m, a, b, depth + 1);
        return;
    }
    if (m.numRoute == kMaxRoute) {
        m.numRoute--;  // the end matters most
    }
    m.route[m.numRoute++] = b;
}

void WalkOn(Man& m) {
    CAIObject* ai = AI(m);
    if (ai == NULL || m.next >= m.numRoute) {
        return;
    }
    CAIFilterRealPosition to(m.route[m.next].x, m.route[m.next].y, ai->m_position.field_0x8);
    // (A point that stays put, and no arrival event short of it.)
    ai->SetupArbitraryPointUpdate((EMovePointType)AIMOVEPOINT_CANCELLED, NULL, 0.0f);
    ai->StartWalkToArbitraryPoint(to);
}

// --- where to -------------------------------------------------------------------------------

// Whether a dead man lies within `apart`.
bool BodyNear(Point p, float apart) {
    for (int i = 0; i < s_numMen; i++) {
        if (s_men[i].phase == kDying && Dist(s_men[i].at, p) < apart) {
            return true;
        }
    }
    return NativeCorpsesNear(p.x, p.y, apart) != 0;
}

bool FreeSand(int self, Point p) {
    for (int i = 0; i < s_beach.numSolid; i++) {
        if (Inside(s_beach.solid[i], p, kClear + 0.1f)) {
            return false;
        }
    }
    for (int i = 0; i < s_beach.numKeepOut; i++) {
        const NativeBeachKeepOut& k = s_beach.keepOut[i];
        if (Dist({k.x, k.y}, p) < k.radius) {
            return false;
        }
    }
    if (BodyNear(p, kOffABody)) {
        return false;
    }
    for (int i = 0; i < s_numMen; i++) {
        const Man& o = s_men[i];
        if (i == self || o.phase == kDying) {
            continue;
        }
        const Point his = o.phase == kGoing && o.numRoute > 0 ? o.route[o.numRoute - 1] : o.at;
        if (Dist(his, p) < kApart) {
            return false;
        }
    }
    return true;
}

// Gives up his place, wherever it is.
void LetGo(Man& m) {
    if (m.cover >= 0) {
        s_coverTaken[m.cover] = 0;
        m.cover = -1;
    }
    if (m.hold >= 0) {
        s_holdTaken[m.hold] = 0;
        m.hold = -1;
    }
}

// The free place at the shingle nearest to him.
int NearestHold(Point from) {
    int best = -1;
    float least = 1e9f;
    for (int i = 0; i < s_beach.numHold; i++) {
        const float d = Dist(from, {s_beach.holds[i].x, s_beach.holds[i].y}) + Random(0.0f, 5.0f);
        if (!s_holdTaken[i] && d < least) {
            least = d;
            best = i;
        }
    }
    return best;
}

// Picks where man `i` runs to next, and the way there.
void Head(int i) {
    Man& m = s_men[i];
    LetGo(m);
    m.numRoute = m.next = 0;
    m.kneel = Random(0.0f, 1.0f) < 0.3f;  // (in the open)
    Point to;
    bool found = false;
    const float leg = Random(s_beach.legMin, s_beach.legMax);
    if (m.at.y + leg > s_beach.shingleY) {
        const int hold = NearestHold(m.at);
        if (hold >= 0) {
            s_holdTaken[hold] = 1;
            m.hold = hold;
            to = {s_beach.holds[hold].x, s_beach.holds[hold].y};
            m.kneel = s_beach.holds[hold].kneel;
            found = true;
        }
    }
    const float limit = s_beach.shingleY - 1.5f;
    if (!found && Random(0.0f, 1.0f) < 0.75f) {
        // The nearest thing to hide behind, more or less.
        float best = 1e9f;
        int pick = -1;
        for (int c = 0; c < s_beach.numCover; c++) {
            const NativeBeachSpot& s = s_beach.cover[c];
            const float dx = fabsf(s.x - m.at.x), dy = s.y - m.at.y;
            if (s_coverTaken[c] || dy < s_beach.legMin * 0.7f || dy > s_beach.legMax * 1.3f || dx > dy) {
                continue;
            }
            const float score = fabsf(dy - leg) + 0.8f * dx + Random(0.0f, 6.0f);
            if (score < best && FreeSand(i, {s.x, s.y})) {
                best = score;
                pick = c;
            }
        }
        if (pick >= 0) {
            s_coverTaken[pick] = 1;
            m.cover = pick;
            to = {s_beach.cover[pick].x, s_beach.cover[pick].y};
            m.kneel = s_beach.cover[pick].kneel;
            found = true;
        }
    }
    for (int t = 0; !found && t < 12; t++) {
        const float y = m.at.y + leg * Random(0.6f, 1.0f);
        to = {m.at.x + Random(-0.35f, 0.35f) * leg * (1.0f + 0.15f * t), y < limit ? y : limit};
        to.x = to.x < s_beach.landMinX ? s_beach.landMinX + Random(0.0f, 2.0f) : to.x;
        to.x = to.x > s_beach.landMaxX ? s_beach.landMaxX - Random(0.0f, 2.0f) : to.x;
        found = FreeSand(i, to);
    }
    if (!found) {
        to = {m.at.x, m.at.y + 2.0f < limit ? m.at.y + 2.0f : limit};
    }
    AddWay(m, m.at, to, 0);
}

// --- a man ----------------------------------------------------------------------------------

void Enter(Man& m, Phase phase) {
    m.phase = phase;
    m.since = s_clock;
    m.called = false;
    m.last = m.at;
    m.lastCheck = s_clock;
}

void GetDown(Man& m, Phase phase) {
    if (CAIObject* ai = AI(m)) {
        ai->m_moveMode = AIMOVE_NONE;
    }
    if (!m.resting) {
        SetState(m, m.kneel ? kFirstKneelState : kStateHuddle);
    }
    Enter(m, phase);
    m.upAt = s_clock + Random(s_beach.waitMin, s_beach.waitMax);
}

void GetUp(int i) {
    Man& m = s_men[i];
    const int state = AnimState(m);
    if (!m.resting || (state >= kFirstKneelState && state < kStateKneelUp)) {  // (or he's up already)
        SetState(m, m.kneel ? kStateKneelUp : kStateHuddleUp);
    }
    m.resting = false;
    Head(i);
    Enter(m, kGoing);
    WalkOn(m);
}

// Where he'll fall, if he does. How many of the men before him have fallen or will, and how
// many the shells may take of the rest, says how likely it is.
float DrawDeath() {
    const float kEvenOut = 8.0f;  // men over whom a difference is made up
    float lost = (float)(s_died + s_spared);
    for (int i = 0; i < s_numMen; i++) {
        const Man& m = s_men[i];
        if (m.phase != kDying && !m.made) {
            lost += m.deathY < s_beach.shingleY ? 1.0f : kShellShare;
        }
    }
    float share = ((1.0f - s_beach.survive) * (s_landed + kEvenOut) - lost) / kEvenOut;
    share = share < 0.1f ? 0.1f : share > 0.9f ? 0.9f : share;
    if (Random(0.0f, 1.0f) >= share) {
        return 1e9f;
    }
    // A few in the surf, most on the sand.
    return Random(0.0f, 1.0f) < 0.2f ? Random(s_beach.firstDeathY, s_beach.surfY)
                                     : Random(s_beach.surfY, s_beach.shingleY - 2.0f);
}

void PutBack(const Spawner& s) { memcpy(s.trigger->m_data->m_position, s.place, sizeof(s.place)); }

void EndRequest() {
    if (s_request.spawner >= 0 && s_request.spawner < s_numSpawners) {
        PutBack(s_spawners[s_request.spawner]);
    }
    s_request.spawner = -1;
}

void Add(BSObject* script, CSoldierObject* soldier) {
    if (s_numMen == kMaxMen) {
        return;
    }
    Man& m = s_men[s_numMen++];
    memset(&m, 0, sizeof(m));
    m.script = script;
    m.id = script->m_uniqueID;
    m.soldier = soldier;
    m.born = s_clock;
    m.releaseAfter = Random(1.0f, 4.0f);
    m.cover = m.hold = m.boat = -1;
    m.deathY = DrawDeath();
    CVector3 pos;
    soldier->GetPosition(pos);
    m.from = m.at = {pos.x, pos.y};
    Enter(m, kGoing);
    if (s_request.spawner >= 0 && s_request.taken && script->m_trigger == s_spawners[s_request.spawner].trigger) {
        // Out of a boat: down the ramp first.
        m.boat = s_request.boat;
        m.releaseAfter = 0.6f;
        m.route[0] = {s_request.off.x, s_request.off.y};
        m.numRoute = 1;
        // Nothing touches him on the way. Someone in the water by the boat would have his boots
        // on the head, and be pushed into the ground.
        m.collision = soldier->GetCollisionId();
        m.untouched = true;
        soldier->SetCollisionId((EClsnId)-1);
        boats::Sent(m.boat);
        EndRequest();
        WalkOn(m);
    }
    m.number = s_landed++;
    Tell(m, "landed");
}

void Remove(int i) {
    LetGo(s_men[i]);
    s_men[i] = s_men[--s_numMen];
}

void UpdateGoing(int i) {
    Man& m = s_men[i];
    if (m.numRoute == 0) {
        Head(i);
        WalkOn(m);
    }
    CAIObject* ai = AI(m);
    if (ai == NULL) {
        return;
    }
    if (m.at.y >= m.deathY && !m.marked) {
        if (m.at.y < s_beach.shingleY - 5.0f && BodyNear(m.at, kBodiesApart)) {
            m.deathY = m.at.y + Random(1.0f, 2.5f);
        } else {
            m.marked = true;
            m.markedAt = s_clock;
        }
    }
    if (ai->m_moveMode != AIMOVE_ARBITRARY) {
        WalkOn(m);  // (his script started him along the disc's path)
    }
    const int state = AnimState(m);
    // Out of the deep water (the disc's volumes tell him, but he can miss them).
    if (m.at.y > kOutOfDeepY && (state == 134 || state == 135 || (state >= 140 && state <= 142) || state == 145 ||
                                 state == 146 || state == 147)) {
        SetState(m, kStateLeaveDeep);
        return;
    }
    // The disc's dive volumes put a running man on one knee.
    if ((state > kStateDive && state <= kLastDiveState) || (state >= kFirstKneelState && state < kStateKneelUp)) {
        m.kneel = 1;
        m.resting = true;
        GetDown(m, kDown);
        return;
    }
    while (m.next < m.numRoute && Dist(m.at, m.route[m.next]) < kArrive) {
        m.next++;
        if (m.next < m.numRoute) {
            WalkOn(m);
        }
    }
    if (m.next >= m.numRoute) {
        if (m.hold >= 0) {
            GetDown(m, kHolding);
        } else if (Wading(m)) {
            m.numRoute = 0;  // not in deep water
        } else {
            GetDown(m, kDown);
        }
        return;
    }
    // Stuck against something the beach's list doesn't have, or another man.
    const bool crawls = state >= kStateCrawl && state <= kLastMoveState;
    if (s_clock - m.lastCheck > 2.0f) {
        if (Dist(m.at, m.last) < 0.7f && s_clock - m.since > 3.0f && !crawls) {
            if (s_trace) {
                fprintf(stderr, "[beach] stuck at %.1f %.1f, state %d, going to %.1f %.1f\n", m.at.x, m.at.y, state,
                        m.route[m.next].x, m.route[m.next].y);
            }
            if (!Wading(m) && (state < kStateRun || state > kLastMoveState)) {
                SetState(m, kStateRun);
            }
            Head(i);
            WalkOn(m);
        }
        m.last = m.at;
        m.lastCheck = s_clock;
    }
}

// His script may have ideas of its own.
void UpdateDown(int i) {
    Man& m = s_men[i];
    const int state = AnimState(m);
    if (s_clock - m.since < 1.0f || state == kStateHuddle || state < kStateRun || state > kLastMoveState) {
        return;
    }
    if (m.resting) {
        GetUp(i);  // the disc's dive is over, and he runs on
    } else {
        SetState(m, m.kneel ? kFirstKneelState : kStateHuddle);
        m.since = s_clock;
    }
}

// --- the gunners ----------------------------------------------------------------------------

Man* ByNumber(int number) {
    for (int i = 0; i < s_numMen; i++) {
        if (s_men[i].number == number) {
            return &s_men[i];
        }
    }
    return NULL;
}

int GunnerFor(float x) {
    for (int g = 0; g < s_beach.numGunners; g++) {
        if (x >= s_beach.gunners[g].minX && x < s_beach.gunners[g].maxX) {
            return g;
        }
    }
    return -1;
}

// Whether bullets may go there: not where the player is, nor into the disc's scenes.
bool FairGame(Point p) {
    CPlayerObject* player = g_scene.GetPlayer(0);
    if (player != NULL) {
        CVector3 at;
        player->GetPosition(at);
        // (The guns are high up: what's aimed at men behind the player goes over them.)
        if (Dist(p, {at.x, at.y}) < s_beach.gunnersSpare) {
            return false;
        }
    }
    for (int i = 0; i < s_beach.numKeepOut; i++) {
        if (Dist(p, {s_beach.keepOut[i].x, s_beach.keepOut[i].y}) < s_beach.keepOut[i].radius) {
            return false;
        }
    }
    return true;
}

// The player has left the beach: the disc's own triggers tell the gunners what to do.
bool Inland() {
    CPlayerObject* player = g_scene.GetPlayer(0);
    CVector3 at;
    if (player == NULL) {
        return false;
    }
    player->GetPosition(at);
    return at.y > s_beach.shingleY + 8.0f;
}

void Strike(Man& m) {
    m.struck = true;
    BSObjectTriggerEvent(m.script, kEventKilled, NULL, NULL, false);
    // Whoever runs next to him gets down, if he has any sense.
    for (int i = 0; i < s_numMen; i++) {
        Man& o = s_men[i];
        if (&o != &m && o.phase == kGoing && !Wading(o) && !o.marked && o.hold < 0 && Dist(o.at, m.at) < kNearMiss &&
            Random(0.0f, 1.0f) < 0.5f) {
            LetGo(o);
            GetDown(o, kDown);
        }
    }
}

void Aim(Gunner& g, const Man* m, bool toFall) {
    g.target = m != NULL ? m->number : -1;
    g.mark = toFall ? g.target : -1;
    g.since = s_clock;
    g.rounds = 0;
    g.hitAt = 0.0f;
    if (m != NULL) {
        BSSendMessage(kMessageFire, NULL, g.spawner, m->script, NULL);
        if (toFall && AnimState2(g) >= kFirstFireState && AnimState2(g) <= kLastFireState) {
            BSObjectTriggerEvent(g.script, kEventState, (void*)(uptr)kBurstState, NULL, false);
        }
    }
    g.nextTarget = s_clock + Random(2.5f, 5.5f);
}

void Cease(Gunner& g) {
    // (The one he fires at is in the message: he stops for no other.)
    const Man* m = ByNumber(g.target);
    if (m != NULL) {
        BSSendMessage(kMessageCease, NULL, g.spawner, m->script, NULL);
    }
    g.target = g.mark = -1;
}

void FindGunners() {
    for (int i = 0; i < s_beach.numGunners; i++) {
        Gunner& g = s_gunners[i];
        BSObject* script = NULL;
        for (BSGO_Basic* go = g_pGermanList; go != NULL && g.woken; go = go->m_pNext) {
            BSObject* o = go->m_object;
            if (o != NULL && o->m_uniqueID != -1 && o->m_trigger == g.spawner) {
                script = o;
                g.soldier = (CSoldierObject*)go->GetSceneNode();
            }
        }
        const bool alive = script != NULL && script->m_threads[0].m_state < kGunnerDying;
        if (script != g.script || (script != NULL && script->m_uniqueID != g.id)) {
            g.script = script;
            g.id = script != NULL ? script->m_uniqueID : 0;
            g.target = g.mark = -1;
            g.nextTarget = s_clock + Random(0.5f, 2.0f);  // he has to get to the gun
        }
        if (alive != g.alive) {
            g.alive = alive;
            g.target = g.mark = -1;
            if (s_trace) {
                fprintf(stderr, "[beach] gunner %d %s at %.1f s\n", s_beach.gunners[i].record, alive ? "is there" : "is dead",
                        s_clock);
            }
        }
    }
}

// Those who are marked, and their gunners.
void UpdateMarks() {
    for (int i = 0; i < s_numMen; i++) {
        Man& m = s_men[i];
        if (!m.marked || m.struck || m.phase == kDying) {
            continue;
        }
        if (m.made) {
            m.marked = false;  // too late
            m.deathY = 1e9f;
            continue;
        }
        const int n = GunnerFor(m.at.x);
        if (n < 0 || (s_gunners[n].woken && !s_gunners[n].alive)) {
            m.marked = false;
            m.deathY = 1e9f;
            s_spared++;
            Tell(m, "was spared");
            continue;
        }
        Gunner& g = s_gunners[n];
        if (m.phase != kGoing) {
            m.markedAt = s_clock;  // not while he's down
            continue;
        }
        if (g.mark == m.number) {
            if (g.hitAt > 0.0f && s_clock >= g.hitAt) {
                Strike(m);
                g.mark = -1;
                continue;
            }
        } else if (g.mark < 0 && g.woken && FairGame(m.at)) {
            Aim(g, &m, true);
            continue;
        }
        if (s_clock - m.markedAt > (FairGame(m.at) ? kLongestAim : 0.5f)) {
            Tell(m, "waited too long");
            Strike(m);
        }
    }
}

void UpdateGunners() {
    // They come up one after another once the first men are ashore.
    for (int i = 0; i < s_beach.numGunners; i++) {
        Gunner& g = s_gunners[i];
        if (g.woken || s_landed == 0) {
            continue;
        }
        if (g.wakeAt == 0.0f) {
            g.wakeAt = s_clock + s_beach.gunnersEvery * i + Random(0.0f, 1.0f);
        }
        if (s_clock >= g.wakeAt && g_numActiveSoldiers < g_maxActiveSoldiers) {
            // The spawners share a group with the bangalore's blast, so for the message it's
            // the only one in it.
            u32* groups = g.spawner->m_data->m_groups;
            const u32 count = groups[0], shared = groups[1];
            groups[0] = 1;
            groups[1] = 0x00010000 | (0xFF00 + i);
            BSSendMessage(kMessageStart, NULL, g.spawner, NULL, NULL);
            groups[0] = count;
            groups[1] = shared;
            g.woken = true;
        }
    }
    FindGunners();
    if (Inland()) {
        for (int i = 0; i < s_beach.numGunners; i++) {
            Gunner& g = s_gunners[i];
            if (g.target >= 0 && g.alive) {
                Cease(g);
            }
        }
        return;
    }
    UpdateMarks();
    for (int i = 0; i < s_beach.numGunners; i++) {
        Gunner& g = s_gunners[i];
        if (!g.alive) {
            continue;
        }
        const Man* m = g.target >= 0 ? ByNumber(g.target) : NULL;
        if (g.mark >= 0) {
            if (m == NULL || m->phase == kDying || (m->phase != kGoing && s_clock - g.since > 1.5f) ||
                s_clock - g.since > kLongestAim) {
                g.mark = -1;  // lost him
                g.nextTarget = s_clock;
            }
            continue;
        }
        const bool stops = m != NULL && !FairGame(m->at);
        if (s_clock < g.nextTarget && !stops) {
            continue;
        }
        // Someone in the open, or failing that someone who's down.
        int pick = -1;
        float best = 1e9f;
        for (int k = 0; k < s_numMen; k++) {
            const Man& o = s_men[k];
            const float x = o.at.x;
            if (o.phase == kDying || o.made || x < s_beach.gunners[i].minX - kOverlap ||
                x > s_beach.gunners[i].maxX + kOverlap || !FairGame(o.at)) {
                continue;
            }
            const float score = Random(0.0f, 1.0f) + (o.phase == kGoing ? 0.0f : 1.0f);
            if (score < best) {
                best = score;
                pick = k;
            }
        }
        if (pick >= 0) {
            Aim(g, &s_men[pick], false);
        } else {
            if (g.target >= 0) {
                Cease(g);
            }
            g.nextTarget = s_clock + 1.0f;
        }
    }
}

// The gunner at an emitter's window.
int GunnerAt(const TriggerObjectData_struct* data) {
    int best = -1;
    float least = 14.0f;
    for (int g = 0; g < s_beach.numGunners; g++) {
        const TriggerObjectData_struct* his = s_gunners[g].spawner->m_data;
        const float d = Dist({his->m_position[0], his->m_position[1]}, {data->m_position[0], data->m_position[1]});
        if (d < least) {
            least = d;
            best = g;
        }
    }
    return best;
}

int Alive(int* made) {
    int alive = 0;
    *made = 0;
    for (int i = 0; i < s_numMen; i++) {
        alive += s_men[i].phase != kDying;
        *made += s_men[i].phase != kDying && s_men[i].made;
    }
    return alive;
}

// How many may be alive: a few more while the shingle is full, or nobody would come any more.
int MostAlive(int made) {
    const int extra = made > s_beach.hold ? made - s_beach.hold : 0;
    return s_beach.alive + (extra < kMostExtra ? extra : kMostExtra);
}

// The first men are there by themselves, before the four empty boats. All others come in one.
bool FirstWave() { return s_landed < s_beach.alive; }

// The boats' spawners, once they're all there.
void FindSpawners() {
    for (int i = 0; i < g_pNumTriggers && s_numSpawners < kMaxSpawners; i++) {
        TriggerObject_struct* trigger = &g_pTriggerObjects[i];
        if (IsClass(trigger->m_object, kSpawner) && trigger->m_data->m_position[1] < s_beach.surfY) {
            Spawner& s = s_spawners[s_numSpawners++];
            s.trigger = trigger;
            memcpy(s.place, trigger->m_data->m_position, sizeof(s.place));
        }
    }
}

void UpdateBoats(float seconds) {
    int made;
    const int alive = Alive(&made), most = MostAlive(made);
    boats::Update(seconds, s_landed > 0 && !Inland() && alive + boats::Aboard() < most + kAheadOfNeed, s_trace);
    if (s_request.spawner >= 0) {
        if (s_clock - s_request.since < (s_request.taken ? 0.5f : 0.1f)) {
            return;
        }
        EndRequest();  // that one won't
    }
    CVector3 start, off;
    const int boat = FirstWave() ? -1 : boats::Ready(&start, &off);
    // (A boat's men are let out together, though some more are alive then.)
    if (boat < 0 || alive >= most + kMostExtra) {
        return;
    }
    for (int i = 0; i < s_numMen; i++) {
        if (s_men[i].boat == boat && Dist(s_men[i].at, {start.x, start.y}) < kOnDeckApart) {
            return;
        }
    }
    if (s_numSpawners == 0) {
        FindSpawners();
    }
    for (int k = 0; k < s_numSpawners; k++) {
        const int n = (s_nextSpawner + k) % s_numSpawners;
        TriggerObject_struct* trigger = s_spawners[n].trigger;
        bool out = !IsClass(trigger->m_object, kSpawner);
        for (int i = 0; i < s_numMen && !out; i++) {
            out = s_men[i].script->m_trigger == trigger && !s_men[i].released;
        }
        if (out) {
            continue;
        }
        s_nextSpawner = n + 1;
        s_request.spawner = n;
        s_request.boat = boat;
        s_request.start = start;
        s_request.off = off;
        s_request.taken = false;
        s_request.since = s_clock;
        BSObjectTriggerEvent(trigger->m_object, kEventTry, NULL, NULL, false);
        return;
    }
}

bool HoldFree() {
    for (int i = 0; i < s_beach.numHold; i++) {
        if (!s_holdTaken[i]) {
            return true;
        }
    }
    return false;
}

// Every so often a few men who are down near each other get up and run together.
void UpdateRushes() {
    for (int i = 0; i < s_numMen; i++) {
        Man& m = s_men[i];
        if (m.phase == kDown && m.called && s_clock >= m.upAt) {
            GetUp(i);
        }
    }
    if (s_clock < s_nextRush) {
        return;
    }
    s_nextRush = s_clock + Random(s_beach.rushEveryMin, s_beach.rushEveryMax);
    // Whoever has been down longest leads. (Those at the shingle wait for a place there.)
    const bool room = HoldFree();
    int leader = -1;
    for (int i = 0; i < s_numMen; i++) {
        const Man& m = s_men[i];
        if (m.phase == kDown && !m.called && (room || !m.made) && s_clock >= m.upAt && (leader < 0 || m.since < s_men[leader].since)) {
            leader = i;
        }
    }
    if (leader < 0) {
        return;
    }
    const Point center = s_men[leader].at;
    int left = (int)(Random(s_beach.rushMin, s_beach.rushMax) + 0.5f);
    while (left-- > 0) {
        int near = -1;
        float least = s_beach.rushReach;
        for (int i = 0; i < s_numMen; i++) {
            const Man& m = s_men[i];
            const float d = Dist(m.at, center);
            if (m.phase == kDown && !m.called && (room || !m.made) && s_clock - m.since > 1.0f && d < least) {
                least = d;
                near = i;
            }
        }
        if (near < 0) {
            return;
        }
        s_men[near].called = true;
        s_men[near].upAt = s_clock + (near == leader ? 0.0f : Random(0.1f, 0.9f));
    }
}

bool InView(CPlayerObject* player, Point p) {
    CVector3 eye, forward;
    player->GetPosition(eye);
    player->GetForward(forward);
    const float dx = p.x - eye.x, dy = p.y - eye.y;
    const float d = sqrtf(dx * dx + dy * dy);
    return d < 4.0f || dx * forward.x + dy * forward.y > 0.3f * d;
}

// Too many at the shingle: the one who's been there longest goes, if nobody looks. Once
// the player has gone inland, so do all the others behind them, one by one.
void UpdateDismissals() {
    CPlayerObject* player = g_scene.GetPlayer(0);
    if (player == NULL || s_clock < s_nextDismissal) {
        return;
    }
    s_nextDismissal = s_clock + 0.5f;
    CVector3 eye;
    player->GetPosition(eye);
    const bool inland = eye.y > s_beach.shingleY + 18.0f;
    int holding = 0, oldest = -1;
    for (int i = 0; i < s_numMen; i++) {
        const Man& m = s_men[i];
        holding += m.made && m.phase != kDying;
        if ((m.phase == kHolding || (m.made && m.phase == kDown) || (inland && m.phase == kDown)) &&
            !InView(player, m.at) && !freecamera::Sees(m.at.x, m.at.y) &&
            (oldest < 0 || m.since < s_men[oldest].since)) {
            oldest = i;
        }
    }
    if (oldest >= 0 && (inland || holding > s_beach.hold)) {
        Tell(s_men[oldest], "was sent away");
        BSObjectTriggerEvent(s_men[oldest].script, kEventRemove, NULL, NULL, false);
    }
}

void Trace() {
    int phases[4] = {0, 0, 0, 0}, bands[6] = {0, 0, 0, 0, 0, 0};
    for (int i = 0; i < s_numMen; i++) {
        const Man& m = s_men[i];
        phases[m.phase]++;
        if (m.phase != kDying) {
            const float y = m.at.y;
            bands[y < -132.0f ? 0 : y < s_beach.surfY ? 1 : y < -95.0f ? 2 : y < -78.0f ? 3 : y < s_beach.shingleY ? 4 : 5]++;
        }
    }
    CVector3 player(0.0f, 0.0f, 0.0f);
    if (g_scene.GetPlayer(0) != NULL) {
        g_scene.GetPlayer(0)->GetPosition(player);
    }
    fprintf(stderr,
            "[beach] %.0f s: %d alive of %d soldiers; going %d, down %d, holding %d, dying %d; boats %d, surf %d, low %d, "
            "middle %d, high %d, shingle %d; landed %d, died %d, arrived %d, spared %d; "
            "the player at %.1f %.1f %.1f\n",
            s_clock, s_numMen - phases[kDying], g_numActiveSoldiers, phases[kGoing], phases[kDown], phases[kHolding],
            phases[kDying], bands[0], bands[1], bands[2], bands[3], bands[4], bands[5], s_landed, s_died, s_arrived, s_spared,
            player.x, player.y, player.z);
}

}  // namespace

void Reset() {
    EndRequest();
    s_numSpawners = s_nextSpawner = 0;
    boats::Reset(s_on ? &s_beach : NULL);
    s_numMen = 0;
    memset(s_coverTaken, 0, sizeof(s_coverTaken));
    memset(s_holdTaken, 0, sizeof(s_holdTaken));
    s_clock = s_nextRush = s_nextShout = s_nextDismissal = s_nextTrace = 0.0f;
    s_landed = s_died = s_arrived = s_spared = s_emitterHits = 0;
    for (int i = 0; i < s_beach.numGunners; i++) {
        Gunner& g = s_gunners[i];
        memset(&g, 0, sizeof(g));
        g.target = g.mark = -1;
        g.spawner = &g_pTriggerObjects[s_beach.gunners[i].record];
    }
}

void LevelStart(int mission, int stage, bool multiplayer) {
    const char* env = getenv("FRONTLINE_BEACH");
    const bool off = env != NULL && strcmp(env, "off") == 0;
    const bool there = !multiplayer && NativeBeachRead(mission, stage, &s_beach);
    s_trace = getenv("FRONTLINE_BEACH_TRACE") != NULL;
    s_request.spawner = -1;  // (the last level's records are gone)
    s_on = there && !off;
    s_watch = there && off && s_trace;
    Reset();
}

void Update(float dt) {
    if (!s_on && !s_watch) {
        return;
    }
    s_clock += dt / 60.0f;
    // Who's here: men come from the boats, and go when they're dead or sent away.
    bool here[kMaxMen] = {};
    for (BSGO_Basic* go = g_pGermanList; go != NULL; go = go->m_pNext) {
        BSObject* script = go->m_object;
        if (script == NULL || script->m_uniqueID == -1 || SpawnerOf(script) == NULL) {
            continue;  // (-1: he's being taken away)
        }
        int i = Find(script);
        if (i < 0) {
            i = s_numMen;
            Add(script, (CSoldierObject*)go->GetSceneNode());
            if (i == s_numMen) {
                continue;
            }
        }
        here[i] = true;
    }
    for (int i = s_numMen - 1; i >= 0; i--) {
        if (!here[i]) {
            Remove(i);  // (the last one takes his place, and he has been looked at)
        }
    }
    for (int i = 0; i < s_numMen; i++) {
        Man& m = s_men[i];
        CVector3 pos;
        m.soldier->GetPosition(pos);
        m.at = {pos.x, pos.y};
        if (m.phase == kDying) {
            if (s_on && m.dropAt > 0.0f && s_clock >= m.dropAt) {
                m.dropAt = 0.0f;
                Dropped(m.soldier);
            }
            continue;
        }
        if (IsDying(m)) {
            s_died += !m.made;
            Tell(m, m.struck ? "fell" : "was killed");
            Enter(m, kDying);
            LetGo(m);
            m.dropAt = s_clock + Random(0.15f, 0.5f);
            if (CAIObject* ai = s_on ? AI(m) : NULL) {
                ai->m_moveMode = AIMOVE_NONE;
            }
        }
        float deck;
        if (m.boat >= 0 && !boats::Deck(m.boat, pos, &deck)) {
            m.boat = -1;
        }
        if (m.untouched && m.boat < 0) {
            CVector3 player(0.0f, 0.0f, 0.0f);
            if (g_scene.GetPlayer(0) != NULL) {
                g_scene.GetPlayer(0)->GetPosition(player);
            }
            if (Dist(m.at, {player.x, player.y}) > kClearOfPlayer) {
                m.untouched = false;
                if (m.soldier->GetCollisionId() == -1) {
                    m.soldier->SetCollisionId((EClsnId)m.collision);
                }
            }
        }
        if (s_on && !m.released && (m.phase == kDying || (s_clock - m.born > m.releaseAfter && Dist(m.at, m.from) > kOffTheRamp))) {
            m.released = true;
            if (m.phase != kDying) {  // (dead, his own script tells it)
                BSObjectTriggerEvent(SpawnerOf(m.script), kEventChildGone, NULL, NULL, false);
            }
        }
        if (!m.made && m.phase != kDying && m.at.y > s_beach.shingleY - 2.0f) {
            m.made = true;
            s_arrived++;
            Tell(m, "made it");
        }
        if (!s_on) {
            continue;
        }
        if (m.phase == kGoing) {
            UpdateGoing(i);
        } else if (m.phase != kDying) {
            UpdateDown(i);
        }
    }
    if (s_on) {
        UpdateRushes();
        UpdateDismissals();
        UpdateGunners();
        UpdateBoats(dt / 60.0f);
    }
    if (s_trace && s_clock >= s_nextTrace) {
        s_nextTrace = s_clock + 1.0f;
        Trace();
    }
}

int ScriptRandom(int lo, int hi, int value) {
    if (!s_on) {
        return value;
    }
    if (IsClass(g_pBSObject, kWader)) {
        const char* cls;
        int thread, word;
        const int i = Find(g_pBSObject);
        if (i < 0 || (s_men[i].phase != kDown && s_men[i].phase != kHolding) || s_men[i].resting ||
            !nai::CallSite(&cls, &thread, &word) || thread != kAnimThread || strcasecmp(cls, "DDay_BeachGI") != 0) {
            return value;
        }
        return word == kHuddleRollWord ? kStaysDown : word == kKneelRollWord ? kKneelsOn : value;
    }
    if (IsClass(g_pBSObject, kEmitter)) {
        // Twice the rounds of a burst, as they come twice as fast.
        const char* cls;
        int thread, word;
        return nai::CallSite(&cls, &thread, &word) && word == kEmitterCountWord ? value * 2 : value;
    }
    if (lo != 0 || hi != 99 || !IsClass(g_pBSObject, kDeathVolume)) {
        return value;
    }
    // A message handler starts with its data, sender, target and trigger. The target is
    // whoever walked in.
    const BSObject* who = ADDR_TO_PTR(BSObject, g_pbmtThread->m_frame[2]);
    return SpawnerOf(who) != NULL ? 100 : value;  // it kills below its percentage
}

bool MayPlay(int sound) {
    if (!s_on || sound != kSoundShout || SpawnerOf(g_pBSObject) == NULL) {
        return true;
    }
    if (s_clock < s_nextShout) {
        return false;
    }
    s_nextShout = s_clock + Random(s_beach.shoutEveryMin, s_beach.shoutEveryMax);
    return true;
}

int ScriptTimer(int delay) {
    if (!s_on || !IsClass(g_pBSObject, kEmitter)) {
        return delay;
    }
    const char* cls;
    int thread, word;
    return nai::CallSite(&cls, &thread, &word) && word == kEmitterDelayWord ? (delay + 1) / 2 : delay;
}

float ScriptFloat(float value) {
    const char* cls;
    int thread, word;
    return s_on && g_pBSObject != NULL && nai::DerivesFrom(g_pBSObject->m_class, kGunnerClass) &&
                   nai::CallSite(&cls, &thread, &word) && thread == 0 && word == kFadeWord
               ? kFade
               : value;
}

bool Shielded(const CSoldierObject* soldier, const ISceneNode* firedBy) {
    if (!s_on || firedBy == g_scene.GetPlayer(0)) {
        return false;
    }
    for (int i = 0; i < s_beach.numGunners; i++) {
        if (s_gunners[i].script != NULL && s_gunners[i].soldier == soldier) {
            return true;
        }
    }
    for (int i = 0; i < s_numMen; i++) {
        if (s_men[i].soldier == soldier) {
            return !s_men[i].struck;
        }
    }
    return false;
}

bool EmitterSilent() {
    if (!s_on || !IsClass(g_pBSObject, kEmitter)) {
        return false;
    }
    const int g = GunnerAt(g_pBSObject->m_trigger->m_data);
    return g >= 0 && s_gunners[g].woken && !s_gunners[g].alive;
}

bool PlayerHit(const ISceneNode* firedBy) { return !s_on || firedBy != NULL || ++s_emitterHits % 2 != 0; }

void GunnerFired(const ISceneNode* holder) {
    for (int i = 0; s_on && i < s_beach.numGunners; i++) {
        Gunner& g = s_gunners[i];
        if (g.script != NULL && (const ISceneNode*)g.soldier == holder && ++g.rounds == kRoundsToHit) {
            g.hitAt = s_clock + kFlight + Random(0.0f, 0.4f);
        }
    }
}

void Blast(const CVector3& center) {
    if (s_on && center.y > s_beach.surfY) {
        scorch::Add(center, Random(s_beach.scorchMin, s_beach.scorchMax));
    }
}

void Dropped(CSoldierObject* soldier) {
    BSObject* script = soldier->m_pScriptObject;
    if (s_on && script != NULL && script->m_trigger != NULL && script->m_trigger->m_data != NULL &&
        script->m_trigger->m_data->m_team != 2) {
        gear::Drop(soldier, s_beach.helmets);
    }
}

bool CanCreate(bool can) {
    if (!s_on || !can || !IsClass(g_pBSObject, kSpawner)) {
        return can;
    }
    // (Those at the shingle make other men, and keep to the game's answer.)
    if (g_pBSObject->m_trigger->m_data->m_position[1] > s_beach.surfY) {
        return can;
    }
    if (!FirstWave()) {
        // Only the one that's asked, who puts him on a boat's deck.
        if (s_request.spawner < 0 || s_request.taken || g_pBSObject->m_trigger != s_spawners[s_request.spawner].trigger) {
            return false;
        }
        s_request.taken = true;
        float* place = g_pBSObject->m_trigger->m_data->m_position;
        place[0] = s_request.start.x;
        place[1] = s_request.start.y;
        place[2] = s_request.start.z;
        return true;
    }
    int made;
    return Alive(&made) < MostAlive(made);
}

bool OnDeck(const CAnimObject* soldier, float* z) {
    for (int i = 0; s_on && i < s_numMen; i++) {
        const Man& m = s_men[i];
        if (m.boat >= 0 && (const CAnimObject*)m.soldier == soldier) {
            CVector3 at;
            soldier->GetPosition(at);
            return boats::Deck(m.boat, at, z);
        }
    }
    return false;
}

}  // namespace beach
