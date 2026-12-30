// The disguise for whole levels (ROADMAP GP17); see Disguise.h.
#include "ai/enhanced/DisguiseInternal.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "anim/AnimBorrow.h"
#include "audio/SoundSchedule.h"
#include "core/LevelState.h"
#include "frontline/overlay.h"
#include "core/Memory.h"
#include "player/PlayerObject.h"
#include "script/BuiltIns.h"
#include "script/ObjectCreation.h"
#include "script/ScriptGameObject.h"
#include "script/ScriptMachine.h"
#include "script/ScriptMessages.h"
#include "script/ScriptObject.h"
#include "script/ScriptTypes.h"
#include "ui/UserMessages.h"
#include "weapons/Weapon.h"
#include "world/PropertyData.h"
#include "world/Scene.h"

namespace disguise {

NativeDisguise g_rules;

namespace {

using nai::State;

const int kPapers = 0x25;   // the ID papers' weapon type
const int kMessageStart = 4;     // makes the objects of a group
const int kMessageLeft = 72;     // the player goes: a cook attacks at that too
const int kMessageNear = 73;     // the player is near: scene characters wake
const int kMessageBlown = 30;    // the player's script loses the papers, and says so
const int kMessageBlownBySoldier = 29;
const int kMessageShown = 407;   // the papers held up
const int kMessageAccepted = 420;  // AskForPapers to its group: his papers are in order
const int kMessageRefused = 421;   // and that they aren't
const int kPromptBlown = 500, kPromptWorksAgain = 900;
const int kFooledWord = 12;      // a soldier script's instance word: the disguise can fool him
const int kPathOffset = 0x84, kDirectionOffset = 0x7B;  // a soldier record's path (p42, p43)
const int kFirstPath = 900;      // the patrols' path ids; the disc's stay under 100
const int kAlarmHandle = 1;      // a panel's script global with its sound's handle
const int kAlarmState = 1;       // its state while it's whole
const float kThink = 0.25f;      // s between looks round

const float kAgain = 30.0f;   // frames before "accepted" is said again
const int kMostTimes = 60;    // half a minute's worth

bool s_on;
int s_trace;  // 2: also every man, every 2 s

bool s_blown;       // someone who knows has him
bool s_ending;      // the message that ends the disguise has been sent
bool s_over;        // it has ended
bool s_called;      // the reinforcements have come
float s_nextThink, s_nextCall, s_nextTrace;

// What sounds the alarm, once it wanted to.
struct Panel {
    BSObject* script;  // NULL: free
    int id;            // its m_uniqueID
};
const int kMaxPanels = 4;
Panel s_panels[kMaxPanels];

// Characters a trigger wanted to wake.
struct Kept {
    BSObject* who;  // NULL: free
    int id;         // his m_uniqueID
    TriggerObject_struct* trigger;
};
const int kMaxKept = 16;
Kept s_kept[kMaxKept];

// The men whose "accepted" nobody heard. A stage has fewer who ask.
struct Unheard {
    BSObject* sender;  // NULL: free
    int id;            // his m_uniqueID
    float wait;        // frames till he says it again (0: he just did)
    int times;
};
const int kMaxUnheard = 4;
Unheard s_unheard[kMaxUnheard];

}  // namespace

void Say(const char* format, ...) {
    if (!s_trace) {
        return;
    }
    va_list args;
    va_start(args, format);
    fprintf(stderr, "[disguise] %.1f ", levelstate::Seconds());
    vfprintf(stderr, format, args);
    fputc('\n', stderr);
    va_end(args);
}

bool IsClass(const BSObject* script, const char* name) {
    return script != NULL && script->m_class != NULL && *name != 0 &&
           strncasecmp(script->m_class->m_name, name, strlen(name)) == 0;
}

State* StateOf(const BSObject* script) {
    ISceneNode* node = script != NULL && script->m_uniqueID != -1 && script->m_gameObject != NULL
                           ? script->m_gameObject->GetSceneNode() : NULL;
    return node != NULL ? nai::FindByNode(node) : NULL;
}

void Learn(State* s, const char* how) {
    if (s->knows) {
        return;
    }
    s->knows = true;
    BSObject* script = nai::ScriptOf(s->ai);
    if (s->soldierScript && script != NULL && script->m_gameObject != NULL) {
        ((u32*)script->m_gameObject->GetScriptData())[kFooledWord] = 0;  // so his script doesn't ask again
    }
    Say("%d %s knows: %s", s->record, script != NULL && script->m_class != NULL ? script->m_class->m_name : "?", how);
}

bool Blown() { return s_blown; }

bool Sees(const State* s, float upTo, float side) {
    CAIObject* player = nai::PlayerAI();
    float range = s->soldierScript && s->ai->m_listSightRange > 0.0f ? s->ai->m_listSightRange : g_rules.sight;
    if (upTo > 0.0f && upTo < range) {
        range = upTo;
    }
    const float fov = side > 0.0f ? side : s->soldierScript && s->ai->m_listFov > 0.0f ? s->ai->m_listFov : 1.0f;
    return s->ai->IsObjectInFieldOfView(player->m_position, range, fov, player->IsCrouching());
}

namespace {

bool Sleeper(const BSObject* script) {
    for (int i = 0; i < g_rules.numSleepers; i++) {
        if (IsClass(script, g_rules.sleepers[i])) {
            return true;
        }
    }
    return false;
}

// The player script's words 4 and 5: he has a disguise, and it isn't gone for good.
bool Worn() {
    CPlayerObject* player = g_scene.GetPlayer(0);
    const u32* data = (const u32*)player->GetScriptObject()->m_gameObject->GetScriptData();
    return data[4] != 0 && data[5] != 0;
}

bool Rules() { return s_on && !s_over; }

bool Near(const State* s, float meters) {
    const nai::Vec3 eye = nai::EyeOf(s->ai);
    return nai::Length(nai::PlayerEye() - eye) < meters && nai::ClearSight(eye, nai::PlayerEye(), NULL);
}

// Calls `learns` for the living enemies who are still fooled.
template <typename F>
void EachFooled(F learns) {
    for (int i = 0; i < nai::NumStates(); i++) {
        State* s = nai::StateAt(i);
        if (s->soldier && s->hostile && !s->knows && nai::Alive(s->ai)) {
            learns(s);
        }
    }
}

// As FRONTLINE_PLACE's yaw.
float Facing(const State* s) {
    CVector3 forward;
    nai::ScriptOf(s->ai)->m_gameObject->GetSceneNode()->GetForward(forward);
    return atan2f(-forward.x, forward.y);
}

// The path nodes at which he'd notice the player (tools/disguise_survey.py leaders).
void Overlooks(const State* s) {
    char text[1024] = "";
    int length = 0;
    const nai::Vec3 eye = nai::EyeOf(s->ai);
    for (int n = 0; n < nai::NavNumNodes(); n++) {
        const nai::Vec3 at = nai::NavPos(n);
        const float ahead = remainderf(atan2f(eye.x - at.x, at.y - eye.y) - Facing(s), 2.0f * 3.14159265f);
        if (fabsf(eye.z - 1.5f - at.z) < 1.3f && nai::DistanceXY(eye, at) < g_rules.leaderReach &&
            fabsf(ahead) < g_rules.leaderSide * 0.017453292f && length < (int)sizeof(text) - 8 &&
            !nai::SightBlocked(eye, nai::Up(at, 1.2f))) {
            length += snprintf(text + length, sizeof(text) - length, " %d", n);
        }
    }
    Say("  %d overlooks%s", s->record, text);
}

// Someone who knows, and has the player or had him a moment ago.
bool After(const State* s) {
    return s->knows && s->ai->m_pTarget == nai::PlayerAI() &&
           (s->hiddenSince < 0.0f || nai::Now() - s->hiddenSince < g_rules.forget);
}

void Alarm(bool on) {
    int panels = 0;
    for (const Panel& p : s_panels) {
        if (p.script == NULL || p.script->m_uniqueID != p.id || p.script->m_threads[0].m_state != kAlarmState) {
            continue;  // a broken one's sound ends by itself
        }
        int* handle = (int*)&p.script->m_threads[0].m_globals[kAlarmHandle];
        if (on && *handle == -1) {
            CVector3 offset(0.0f, 0.0f, 0.0f);
            *handle = PlaySoundFromTriggerOrObject(p.script->m_trigger, p.script, p.script->m_gameObject->GetSceneNode(),
                                                   g_rules.alarmSound, -1, offset);
        } else if (!on && *handle != -1) {
            g_SoundSchedule.RemoveSound(*handle, true);
            *handle = -1;
        }
        panels++;
    }
    if (panels > 0) {
        Say("the alarm %s (%d)", on ? "sounds" : "stops", panels);
    }
}

void SetBlown(bool blown) {
    s_blown = blown;
    Say(blown ? "blown" : "works again");
    PromptUserMessage(blown ? kPromptBlown : kPromptWorksAgain, g_pPopUpMessageHandler[0]);
    Alarm(blown);
}

bool Reinforcement(const State* s) {
    for (int i = 0; i < g_rules.numMen; i++) {
        if (s->record == g_rules.men[i]) {
            return true;
        }
    }
    return false;
}

// The men in the disc's own group come once he's blown where they can reach him. The group's
// spawners are shut while he's close to one, so they're called till they come.
void Call(float now) {
    if (s_called || g_rules.callTrigger < 0 || now < s_nextCall) {
        return;
    }
    const nai::Vec3 at = nai::ToVec(nai::PlayerAI()->m_position);
    if (at.x < g_rules.callFrom[0] || at.x > g_rules.callTo[0] || at.y < g_rules.callFrom[1] ||
        at.y > g_rules.callTo[1]) {
        return;
    }
    s_nextCall = now + 2.0f;
    BSSendMessage(kMessageStart, NULL, &g_pTriggerObjects[g_rules.callTrigger], NULL, NULL);
}

// Characters a trigger would have woken, now that they know.
void Wake() {
    for (Kept& k : s_kept) {
        if (k.who == NULL) {
            continue;
        }
        State* s = k.who->m_uniqueID == k.id ? StateOf(k.who) : NULL;
        if (s != NULL && !s->knows) {
            continue;
        }
        BSObject* who = k.who;
        k.who = NULL;
        if (s != NULL) {
            Say("%d wakes", s->record);
            BSSendMessage(kMessageNear, k.trigger->m_object, k.trigger, who, NULL);
        }
    }
}

// The disc's end of a disguise: the player's script loses the papers and says so.
void End() {
    s_ending = false;
    s_over = true;
    s_blown = false;
    Say("over");
    BSObject* player = nai::Player()->GetScriptObject();
    BSSendMessage(kMessageBlown, player, player->m_trigger, player, NULL);
}

void SayAgain(float dt) {
    for (Unheard& u : s_unheard) {
        if (u.sender == NULL || u.wait <= 0.0f || (u.wait -= dt) > 0.0f) {
            continue;
        }
        u.wait = 0.0f;
        if (u.sender->m_uniqueID == u.id) {
            BSSendMessage(kMessageAccepted, u.sender, u.sender->m_trigger, u.sender, NULL);
        }
    }
}

}  // namespace

// Patrols are there whatever the rules: without his path a soldier's script goes wrong.
void SetPatrols() {
    for (int i = 0; i < g_pNumTriggers; i++) {
        TriggerObjectData_struct* data = g_pTriggerObjects[i].m_data;
        const int clone = data != NULL ? NativeOverlayCloneOrdinal(i) : -1;
        for (int k = 0; clone >= 0 && k < g_rules.numPatrols; k++) {
            if (g_rules.patrols[k].clone != clone) {
                continue;
            }
            // The groups were his source's.
            u32* groups = (u32*)DWI_alloc("Patrol groups", 2 * sizeof(u32), 0x400);
            groups[0] = 1;
            groups[1] = 0x00010000 | g_rules.patrols[k].group;
            data->m_groups = groups;
            *(u16*)((u8*)data + kPathOffset) = (u16)(kFirstPath + k);
            *((u8*)data + kDirectionOffset) = 0;  // from the first point on
        }
    }
}

int NumPatrols() { return g_rules.numPatrols; }

int PatrolPath(int i, const float (**points)[3], int* numPoints) {
    *points = g_rules.patrols[i].points;
    *numPoints = g_rules.patrols[i].numPoints;
    return kFirstPath + i;
}

void BorrowGestures() {
    if (s_on && g_rules.numGestures > 0) {
        AnimBorrow(g_rules.gesturesFrom[0], g_rules.gesturesFrom[1], g_rules.gestures, g_rules.numGestures);
    }
}

void LevelStart(int mission, int stage, bool multiplayer) {
    const char* env = getenv("FRONTLINE_DISGUISE");
    const bool off = env != NULL && strcmp(env, "off") == 0;
    memset(&g_rules, 0, sizeof(g_rules));
    const bool there = !multiplayer && NativeDisguiseRead(mission, stage, nai::g_level, &g_rules);
    s_on = there && NativeAIOn() && !off;
    const char* trace = getenv("FRONTLINE_DISGUISE_TRACE");
    s_trace = trace != NULL ? atoi(trace) : 0;
    if (s_on) {
        questions::LevelStart();
    }
    Reset();
}

void Reset() {
    s_blown = s_ending = s_over = s_called = false;
    s_nextThink = s_nextCall = s_nextTrace = 0.0f;
    memset(s_panels, 0, sizeof(s_panels));
    memset(s_kept, 0, sizeof(s_kept));
    memset(s_unheard, 0, sizeof(s_unheard));
    held::Reset();
    questions::Reset();
}

void Update(float dt) {
    CPlayerObject* player = s_on ? nai::Player() : NULL;
    if (player == NULL || player->GetScriptObject() == NULL || nai::PlayerAI() == NULL) {
        return;
    }
    SayAgain(dt);
    if (s_ending) {
        End();
    }
    held::Update(dt);
    questions::Update();
    const float now = nai::Now();
    if (!Rules() || now < s_nextThink) {
        return;
    }
    s_nextThink = now + kThink;

    const bool holds = Holds();
    int alive = 0, know = 0, after = 0;
    for (int i = 0; i < nai::NumStates(); i++) {
        State* s = nai::StateAt(i);
        if (!s->soldier || !s->hostile || !nai::Alive(s->ai)) {
            continue;
        }
        alive++;
        if (!s->knows) {
            if (s->ai->m_pTarget == nai::PlayerAI()) {
                Learn(s, "goes for him");
            } else if (Reinforcement(s)) {
                s_called = true;
                Learn(s, "was called");
            } else if ((!holds || s_blown) && Sleeper(nai::ScriptOf(s->ai))) {
                if (!holds && Sees(s)) {
                    Learn(s, "sees him armed");
                } else if (s_blown && Near(s, g_rules.near)) {
                    Learn(s, "wakes to a fight");
                }
            }
        }
        know += s->knows;
        after += After(s);
    }
    Wake();
    questions::Think(now);
    if (Worn()) {
        if (!s_blown && after > 0) {
            SetBlown(true);
        } else if (s_blown && after == 0 && holds && nai::Alive(nai::PlayerAI())) {
            SetBlown(false);
        }
    }
    if (s_blown) {
        Call(now);
    }
    if (s_trace && now >= s_nextTrace) {
        s_nextTrace = now + 2.0f;
        const nai::Vec3 at = nai::ToVec(nai::PlayerAI()->m_position);
        Say("alive %d know %d after %d holds %d blown %d, at %.1f %.1f", alive, know, after, holds, s_blown, at.x, at.y);
        for (int i = 0; s_trace > 1 && i < nai::NumStates(); i++) {
            const State* s = nai::StateAt(i);
            const BSObject* script = s->soldier ? nai::ScriptOf(s->ai) : NULL;
            if (script != NULL && s->hostile && nai::Alive(s->ai)) {
                const nai::Vec3 p = nai::ToVec(s->ai->m_position);
                Say("  %d %s rank %d logic %d anim %d move %d %.1f m off at %.1f %.1f %.1f facing %.2f", s->record,
                    script->m_class->m_name, s->rank, script->m_threads[0].m_state, script->m_threads[1].m_state,
                    s->ai->m_moveMode, nai::Length(p - at), p.x, p.y, p.z, Facing(s));
                if (s_trace > 2 && s->rank >= NATIVE_RANK_NCO) {
                    Overlooks(s);
                }
            }
        }
    }
}

bool Holds() {
    if (!Worn()) {
        return false;
    }
    const CWeapon* weapon = g_scene.GetPlayer(0)->GetCurrentWeapon();
    const int type = weapon != NULL ? weapon->m_weaponType : -1;
    return type == kPapers || type == -1;
}

bool Fools(const BSObject* asker) {
    const State* s = Rules() ? StateOf(asker) : NULL;
    return Holds() && (s == NULL || !s->knows);
}

bool Fools(const BSObject* asker, const BSObject* found) {
    CPlayerObject* player = Rules() ? nai::Player() : NULL;
    if (player == NULL || player->GetScriptObject() != found) {
        return false;
    }
    State* s = StateOf(asker);
    const bool holds = Holds();
    if (s != NULL && !s->knows && !holds) {
        Learn(s, "sees him armed");
    }
    return holds && (s == NULL || !s->knows);
}

bool Quiet() { return Worn() && !s_blown; }

void Told(State* s) {
    if (Rules()) {
        Learn(s, "is told");
    }
}

void Hit(const ISceneNode* victim, const ISceneNode* firedBy) {
    if (!Rules() || firedBy == NULL || firedBy != (const ISceneNode*)nai::Player()) {
        return;
    }
    State* hit = nai::FindByNode(victim);
    if (hit == NULL || !hit->soldier || !hit->hostile) {
        return;
    }
    Learn(hit, "was hit");
    EachFooled([](State* s) {
        if (Sees(s)) {
            Learn(s, "saw him strike");
        }
    });
}

void Fired() {
    if (!Rules() || Holds()) {
        return;
    }
    EachFooled([](State* s) {
        if (Near(s, g_rules.shot)) {
            Learn(s, "hears him shoot");
        }
    });
}

bool MayPlay(int sound) {
    if (!Rules() || sound != g_rules.alarmSound || !IsClass(g_pBSObject, g_rules.alarmScripts)) {
        return true;
    }
    for (Panel& p : s_panels) {
        if (p.script == NULL || p.script == g_pBSObject || p.script->m_uniqueID != p.id) {
            p.script = g_pBSObject;
            p.id = g_pBSObject->m_uniqueID;
            return s_blown;
        }
    }
    return true;  // (a stage has fewer)
}

bool Intercepts(int message, const BSObject* sender) {
    if (!Rules()) {
        return false;
    }
    if (message == g_rules.endsAt && Worn()) {
        s_ending = true;
        return false;
    }
    if (message == kMessageShown) {
        questions::Shown();
        return false;
    }
    if (message != kMessageBlown && message != kMessageBlownBySoldier) {
        return false;
    }
    State* s = StateOf(sender);
    if (s != NULL && !Holds()) {
        Learn(s, "says so");
    } else if (s != NULL && !s->knows) {
        questions::Bumped(s);  // he sends it to a player who blocks his way
    }
    return true;
}

bool Withholds(int message, BSObject* to, TriggerObject_struct* trigger) {
    if (!Rules() || (message != kMessageNear && message != kMessageLeft && message != kMessageRefused)) {
        return false;
    }
    State* s = StateOf(to);
    if (s == NULL) {
        return false;
    }
    if (message == kMessageRefused) {
        Learn(s, "finds his papers wanting");
        return false;
    }
    if (s->knows || !s->hostile || trigger == NULL || !Sleeper(to)) {
        return false;
    }
    if (message == kMessageLeft) {
        return true;
    }
    Kept* at = NULL;
    for (Kept& k : s_kept) {
        if (k.who == to && k.id == to->m_uniqueID) {
            return true;
        }
        if (at == NULL && (k.who == NULL || k.who->m_uniqueID != k.id)) {
            at = &k;
        }
    }
    if (at != NULL) {
        *at = {to, to->m_uniqueID, trigger};
        Say("%d %s is left alone", s->record, to->m_class->m_name);
    }
    return true;
}

void NobodyHeard(int message, BSObject* sender) {
    if (!Rules() || message != kMessageAccepted || sender == NULL) {
        return;
    }
    Unheard* at = NULL;
    for (Unheard& u : s_unheard) {
        if (u.sender == sender && u.id == sender->m_uniqueID) {
            at = &u;
            break;
        }
        if (at == NULL && u.sender == NULL) {
            at = &u;
        }
    }
    if (at == NULL || at->times >= kMostTimes) {
        return;  // (the man in the street has nobody to tell)
    }
    at->sender = sender;
    at->id = sender->m_uniqueID;
    at->wait = kAgain;
    at->times++;
    if (at->times == 1) {
        Say("%p's \"accepted\" wasn't heard", (void*)sender);
    }
}

}  // namespace disguise
