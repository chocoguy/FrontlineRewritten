// Holding a soldier (DisguiseInternal.h). A soldier's script moves him: its animation
// thread asks for one animation after another, each telling it when it ends. While he's
// held, his own animation doesn't go on and what the script asks for is only remembered;
// his walk along a path is paused. Letting go plays what was remembered, so to the script
// one animation took a little longer. (The mods hold back a fist fighter's script the
// same way, mods/EnemyFists.cpp.)
//
// His hands are empty meanwhile, as those of the disc's own paper checks: a pistol is put
// away, and a long gun goes over to his back and returns.
//
// FRONTLINE_DISGUISE_POSE=<s>:<record>:<state>[/<state>...] holds that soldier from AI
// second <s>, puts the player in front of him and plays each animation state in turn (to
// look at gestures).
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ai/AISoldierObject.h"
#include "ai/SoldierObject.h"
#include "ai/enhanced/DisguiseInternal.h"
#include "anim/AnimDatabase.h"
#include "anim/AnimSetup.h"
#include "anim/AnimState.h"
#include "math/Matrix.h"
#include "math/Quaternion.h"
#include "player/PlayerObject.h"
#include "script/ScriptGameObject.h"
#include "script/ScriptObject.h"
#include "script/ScriptTypes.h"
#include "weapons/Weapon.h"

namespace disguise {

const void* g_slinger;

namespace held {
namespace {

using nai::State;

const int kOwnEvent = 0x3FF;    // what my animations send: no script listens to it
const int kDeathCallback = 3;   // death_cb's place in the callback table (AnimCallback_Init)
const int kTurnLong = 14103;    // turning on the spot with a long gun, and with a pistol
const int kTurnPistol = 14098;
const float kLongest = 8.0f;    // s: no gesture lasts longer (6309, the longest, takes 6)
const float kTurnFrom = 0.6f;   // radians: less is turned while he stands

struct Request {
    u16 state;
    int event;
    void* data;
    bool locomotion, translate;
};

CAIObject* s_ai;  // NULL: nobody
CSoldierObject* s_soldier;
BSObject* s_script;
Request s_next;      // what the script wants him to do once he's let go
u32 s_moveMode;      // how he was walking
float s_facing;      // where he looked
float s_started;     // when the last gesture did (< 0: none has)

const int kChestBone = 4;  // between his shoulders: x right, y ahead, z up
const float kSlingTime = 0.5f, kUnslingTime = 0.35f;  // s
struct Gun {
    CSoldierObject* soldier;  // NULL: none is put away
    CWeapon* gun;
    bool hidden;              // a pistol, not drawn; else on his back
    bool away;                // going there, or there; else returning
    float amount;             // 1 on his back
};
Gun s_gun;

bool Pistol(const CWeapon* gun) {
    return gun != NULL && (gun->m_weaponType >= 6 && gun->m_weaponType <= 8);
}

// SoldierA_Roamer's states: waiting or on patrol, unaware of anything or on his guard.
bool CalmLogic(int state) { return state >= 12 && state <= 14; }

// And its animations: standing about, or walking a path (or kept from it by someone in
// his way) but for its jumps and seats. SoldierB and SoldierC stand about in ways of
// their own, after SoldierA_Roamer's states.
bool CalmAnim(const BSObject* script) {
    const int state = script->m_threads[1].m_state;
    return (state >= 1 && state <= 8) || (state >= 16 && state <= 38) ||
           (state >= 714 && state <= 815 && !(state >= 757 && state <= 768)) ||
           (state >= 998 && (IsClass(script, "SoldierB_") || IsClass(script, "SoldierC_")));
}

nai::Vec3 Cross(const nai::Vec3& a, const nai::Vec3& b) {
    return nai::Vec3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}

// The gun's place there: its own x, y (along the barrel), z (up from the sights) and
// where its grip is. Muzzle up over his left shoulder, flat on his back.
CMatrix OnBack(CSoldierObject* soldier) {
    const nai::Vec3 out(0.0f, -1.0f, 0.0f), barrel(-0.42f, 0.0f, 0.9075f);
    const nai::Vec3 rows[4] = {out, barrel, Cross(out, barrel), nai::Vec3(0.08f, -0.2f, -0.25f)};
    CMatrix place, chest;
    for (int i = 0; i < 4; i++) {
        place.m[i][0] = rows[i].x;
        place.m[i][1] = rows[i].y;
        place.m[i][2] = rows[i].z;
        place.m[i][3] = i == 3 ? 1.0f : 0.0f;
    }
    chest.Multiply(soldier->m_bones[kChestBone], soldier->m_tm);
    place.Multiply(place, chest);
    return place;
}

void PutAway(CSoldierObject* soldier) {
    CWeapon* gun = soldier->m_pWeapons[soldier->m_curWeapon];
    if (gun == NULL || !gun->m_drawEnabled) {
        return;
    }
    s_gun.soldier = soldier;
    s_gun.gun = gun;
    s_gun.away = true;
    s_gun.amount = 0.0f;
    s_gun.hidden = Pistol(gun);
    if (s_gun.hidden) {
        gun->m_drawEnabled = false;
    } else {
        g_slinger = soldier;
    }
}

// Whether he still is there, with that gun (both can go at any time).
bool GunThere() {
    return s_gun.soldier != NULL && nai::FindByNode(s_gun.soldier) != NULL &&
           s_gun.soldier->m_pWeapons[s_gun.soldier->m_curWeapon] == s_gun.gun;
}

void TakeOut(bool now) {
    s_gun.away = false;
    if (s_gun.hidden || now) {
        if (s_gun.hidden && GunThere()) {
            s_gun.gun->m_drawEnabled = true;
        }
        memset(&s_gun, 0, sizeof(s_gun));
        g_slinger = NULL;
    }
}

void MoveGun(float dt) {
    if (g_slinger == NULL) {
        return;
    }
    const float step = dt / 60.0f / (s_gun.away ? kSlingTime : kUnslingTime);
    s_gun.amount = s_gun.away ? fminf(s_gun.amount + step, 1.0f) : s_gun.amount - step;
    if (s_gun.amount <= 0.0f || !GunThere() || !nai::Alive(nai::FindByNode(s_gun.soldier)->ai)) {
        TakeOut(true);
    }
}

void Start(const Request& r) {
    s_soldier->field_0x2458 = r.locomotion;
    s_soldier->field_0x2459 = r.translate;
    s_started = nai::Now();
    if (s_soldier->SetAnimationState(r.state, 1.0f, r.event, r.data) == 0xFFFF0000) {
        s_soldier->QueueAnimationState(r.state, 1.0f, r.event, r.data);
    }
}

CSoldierObject* SoldierOf(const State* s) {
    BSObject* script = nai::ScriptOf(s->ai);
    ISceneNode* node = script != NULL && script->m_gameObject != NULL ? script->m_gameObject->GetSceneNode() : NULL;
    return node != NULL ? node->AsSoldierObject() : NULL;
}

float Heading(const nai::Vec3& to) { return atan2f(to.y, to.x); }

float Facing() {
    CVector3 forward;
    s_soldier->GetForward(forward);
    return Heading(nai::Vec3(forward.x, forward.y, 0.0f));
}

// Turns him on the spot to `heading`, if it's far enough to be worth it.
bool TurnTo(float heading) {
    const float angle = remainderf(heading - Facing(), 2.0f * 3.14159265f);  // left positive
    if (fabsf(angle) < kTurnFrom) {
        return false;
    }
    const bool pistol = Pistol(s_soldier->m_pWeapons[s_soldier->m_curWeapon]);
    Request turn = {(u16)(pistol ? kTurnPistol : kTurnLong), kOwnEvent, NULL, false, true};
    memcpy(&turn.data, &angle, sizeof(angle));
    Start(turn);
    return true;
}

// FRONTLINE_DISGUISE_POSE
struct Pose {
    float at;
    int record;
    int states[64];
    int num, next;
};
Pose s_pose;

void ReadPose() {
    memset(&s_pose, 0, sizeof(s_pose));
    const char* env = getenv("FRONTLINE_DISGUISE_POSE");
    int used = 0;
    if (env == NULL || sscanf(env, "%f:%d:%n", &s_pose.at, &s_pose.record, &used) != 2 || used == 0) {
        return;
    }
    for (const char* p = env + used; *p != 0 && s_pose.num < 64;) {
        char* end;
        s_pose.states[s_pose.num++] = (int)strtol(p, &end, 10);
        p = *end == '/' ? end + 1 : "";
    }
}

void RunPose() {
    if (s_pose.next >= s_pose.num || nai::Now() < s_pose.at || (s_ai != NULL && !Done())) {
        return;
    }
    for (int i = 0; s_ai == NULL && i < nai::NumStates(); i++) {
        State* s = nai::StateAt(i);
        if (s->record == s_pose.record && s->soldier && Take(s)) {
            CVector3 forward;
            s_soldier->GetForward(forward);
            const nai::Vec3 at = nai::ToVec(s_ai->m_position);
            nai::Player()->NativePlace(CVector3(at.x + 2.2f * forward.x, at.y + 2.2f * forward.y, at.z + 0.6f),
                                       atan2f(forward.x, -forward.y), 0.0f, 1.1f, false);
        }
    }
    if (s_ai != NULL) {
        Say("pose %d", s_pose.states[s_pose.next]);
        Play(s_pose.states[s_pose.next++], true);
    }
}

}  // namespace

void Reset() {
    s_ai = NULL;
    s_soldier = NULL;
    s_script = NULL;
    s_started = -1.0f;
    memset(&s_gun, 0, sizeof(s_gun));
    g_slinger = NULL;
    ReadPose();
}

State* Who() { return s_ai != NULL ? nai::Find(s_ai) : NULL; }

bool Calm(const State* s) {
    const BSObject* script = s->soldierScript ? nai::ScriptOf(s->ai) : NULL;
    return script != NULL && CalmLogic(script->m_threads[0].m_state) && CalmAnim(script) &&
           s->ai->m_pTarget == NULL;
}

bool Take(State* s) {
    CSoldierObject* soldier = SoldierOf(s);
    if (s_ai != NULL || soldier == NULL || !Calm(s) || soldier->m_animQueued) {
        return false;
    }
    AnimStInfo_t* info = (AnimStInfo_t*)soldier->m_anim.m_stateInfo;
    const u16 state = AnimStGetCurrentState(info);
    if (state == 0xFFFF) {
        return false;
    }
    s_ai = s->ai;
    s_soldier = soldier;
    s_script = nai::ScriptOf(s->ai);
    // What he was at, and the event its end sends (CAnimated::SetAnimationState).
    s_next.state = state;
    s_next.event = (int)*(long*)AnimStGetStateUserMemory(info, state);
    s_next.data = NULL;
    s_next.locomotion = soldier->field_0x2458 != 0;
    s_next.translate = soldier->field_0x2459 != 0;
    s_moveMode = s_ai->m_moveMode;
    s_facing = Facing();
    s_ai->m_moveMode = AIMOVE_NONE;
    s_started = -1.0f;
    TakeOut(true);
    PutAway(soldier);
    return true;
}

void LetGo(const char* why) {
    if (s_ai == NULL) {
        return;
    }
    const State* s = Who();
    Say("%d is let go: %s", s != NULL ? s->record : -1, why);
    if (s != NULL && s_script->m_gameObject != NULL && nai::Alive(s_ai)) {
        s_soldier->SetHeadTrackPlayer(false, 20);
        if (s_ai->m_moveMode == AIMOVE_NONE) {
            s_ai->m_moveMode = s_moveMode;
        }
        Start(s_next);
    }
    TakeOut(false);
    s_ai = NULL;
    s_soldier = NULL;
    s_script = NULL;
}

void Update(float dt) {
    if (s_pose.num > 0) {
        RunPose();
    }
    MoveGun(dt);
    if (s_ai == NULL) {
        return;
    }
    const State* s = Who();
    if (s == NULL || nai::ScriptOf(s_ai) != s_script || !nai::Alive(s_ai)) {
        Say("%d is gone, or dying", s != NULL ? s->record : -1);
        TakeOut(true);
        s_ai = NULL;  // his script has him
        return;
    }
    if (!Calm(s)) {
        LetGo("he has something better to do");
        return;
    }
    if (s_ai->m_moveMode != AIMOVE_NONE) {
        s_moveMode = s_ai->m_moveMode;
        s_ai->m_moveMode = AIMOVE_NONE;
    }
    CVector3 you;
    nai::Player()->GetPosition(you);
    s_soldier->SetMoveTarget(you);  // an animation that isn't a turn itself turns him there
}

void Play(int gesture, bool step) {
    if (s_ai != NULL) {
        const Request r = {(u16)gesture, kOwnEvent, NULL, false, step};
        Start(r);
    }
}

bool Done() {
    return s_ai == NULL || s_started < 0.0f || s_soldier->m_animEndReported || nai::Now() - s_started > kLongest;
}

bool CanPlay(int gesture) { return g_AnimDB.GetStateCallbackID((u16)gesture, 0) != -1; }

bool Walks() { return s_ai != NULL && s_moveMode != AIMOVE_NONE; }

bool Turn() { return s_ai != NULL && TurnTo(Heading(nai::PlayerEye() - nai::ToVec(s_ai->m_position))); }

bool TurnBack() { return s_ai != NULL && !Walks() && TurnTo(s_facing); }

}  // namespace held

bool HoldsBack(CAnimObject* obj, int state, int event, void* data, bool locomotion, bool translate) {
    using namespace held;
    if (s_ai == NULL || obj != (CAnimObject*)s_soldier) {
        return false;
    }
    if (g_AnimDB.GetStateCallbackID((u16)state, obj->m_anim.m_hdr.objectType) == kDeathCallback ||
        !CalmAnim(s_script)) {
        Say("his script takes him back: animation %d in state %d, logic %d", state, s_script->m_threads[1].m_state,
            s_script->m_threads[0].m_state);
        s_soldier->SetHeadTrackPlayer(false, 20);
        TakeOut(false);
        s_ai = NULL;
        return false;
    }
    s_next = {(u16)state, event, data, locomotion, translate};
    Say("his script waits with animation %d, in state %d", state, s_script->m_threads[1].m_state);
    return true;
}

void Sling(unsigned point, CMatrix& tm) {
    const held::Gun& g = held::s_gun;
    if (g.soldier->m_attached[point] != (void*)g.gun) {
        return;
    }
    const CMatrix back = held::OnBack(g.soldier);
    const float t = g.amount * g.amount * (3.0f - 2.0f * g.amount);
    CQuaternion from, to, turn;
    from.SetFromMatrix(tm);
    to.SetFromMatrix(back);
    turn.Slerp(to, from, t);
    CVector3 at;
    at.x = tm.m[3][0] + (back.m[3][0] - tm.m[3][0]) * t;
    at.y = tm.m[3][1] + (back.m[3][1] - tm.m[3][1]) * t;
    at.z = tm.m[3][2] + (back.m[3][2] - tm.m[3][2]) * t;
    turn.GetMatrix(tm);
    tm.SetPos(at);
}

bool Silent(const CAnimObject* obj) { return held::s_ai != NULL && obj == (const CAnimObject*)held::s_soldier; }

}  // namespace disguise
