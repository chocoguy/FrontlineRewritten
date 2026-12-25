// Rewritten's enhanced enemy AI: whether it runs, the difficulty profiles,
// what it keeps per AI object, its own randomness and tracing.
//
// Environment variables, read at each level start:
//   FRONTLINE_AI=off|easy|medium|hard|unfair
//                                      off, or a profile whatever the
//                                      difficulty (Rewritten only)
//   FRONTLINE_AI_TUNE=lead=1,tokens=4  profile settings by name (kTunes)
//   FRONTLINE_AI_TRACE=1               a line per decision on stderr

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ai/enhanced/AIInternal.h"
#include "ai/AIDoodad.h"
#include "ai/AIStatus.h"
#include "world/SceneNode.h"
#include "script/ScriptTypes.h"
#include "render/Camera.h"
#include "player/PlayerObject.h"
#include "world/Scene.h"
#include "math/Vector.h"
#include "frontline/hooks.h"

bool g_nativeAIOn;

namespace nai {

// Starting values, to be tuned by playing. Easy keeps the original's
// aggression (one accurate shooter at a time makes it a little gentler);
// Medium and Hard raise it step by step. Unfair replaces Hard when the setup
// screen's Unfair AI is on: every soldier aims perfectly (aim.cpp), sees and
// hears three times as far and keeps track of a hidden player, the whole
// area hears the first sighting, they press in, flank and throw grenades far
// more, and they take a third of the damage. Since a mouse made that easy
// (2026-12-24): a head shot does 1.5 times a body's, not 3 (which undid the
// third), their bullets do twice the damage, a hit doesn't stop one who is
// already fighting, and they charge no more than the original's rolls say,
// but squads rush twice as often.
const Profile kProfiles[4] = {
    // name     inacc aimCap lead reacq react prox batch tok hold miss callR callD flank adv  fwd gCool gWarn bias perf omni sight hear damage expo think team tps sqfl flmin asslt srch bHold bMax bCov supp chrg flush spots bark regroup head dealt flinch aRest
    {"easy",    1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 5.0f, 8,   1,  4.0f, 1.6f, 10.0f, 1.5f, 0,  0.0f, 0, 12.0f, 0.8f, 1,   0,   0,   1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 2, 2, 1, 4, 0, 12.0f, 8.0f, 1, 0, 0, 0, 10.0f, 1, 5.0f, 12.0f, 3.0f, 1.0f, 1, 12.0f},
    {"medium",  0.9f, 1.5f, 0.4f, 1.0f, 0.75f, 6.0f, 10, 2,  4.0f, 1.3f, 20.0f, 1.0f, 1,  0.5f, 1, 9.0f,  0.5f, 1,   0,   0,   1.0f, 1.0f, 1.0f, 2.0f, 0.6f, 3, 2, 1, 3, 1, 10.0f, 6.0f, 1, 1, 1, 1, 6.0f, 2, 4.0f, 8.0f, 3.0f, 1.0f, 1, 12.0f},
    {"hard",    0.7f, 1.0f, 0.8f, 1.0f, 0.4f, 8.0f, 12,  3,  5.0f, 1.0f, 30.0f, 0.6f, 2,  1.0f, 1, 7.0f,  0.3f, 1,   0,   0,   1.0f, 1.0f, 1.0f, 3.0f, 0.35f, 4, 3, 2, 3, 1, 8.0f, 4.0f, 2, 1, 2, 2, 4.0f, 8, 3.0f, 5.0f, 3.0f, 1.0f, 1, 12.0f},
    {"unfair",  0.5f, 0.5f, 1.0f, 0.0f, 0.1f, 15.0f, 64, 64, 5.0f, 0.0f, 80.0f, 0.2f, 4,  2.0f, 1, 3.0f,  0.1f, 1,   1,   1,   3.0f, 3.0f, 1.0f / 3.0f, 3.0f, 0.2f, 4, 3, 3, 3, 1, 6.0f, 3.0f, 3, 1, 3, 3, 2.5f, 8, 2.5f, 3.0f, 1.5f, 2.0f, 0, 6.0f},
};

Profile g_profile = kProfiles[0];
int g_level;
bool g_trace;

namespace {

const int kMaxStates = 192;
State s_states[kMaxStates];
int s_numStates;

u32 s_random = 1;
int s_lineTests;
float s_lineTestsSince;

// FRONTLINE_AI_TUNE names.
struct Tune {
    const char* name;
    float* f;
    int* i;
};

void SetTune(const char* name, float value) {
    Profile& p = g_profile;
    const Tune tunes[] = {
        {"inaccuracy", &p.inaccuracy, NULL},
        {"aimtime", &p.aimTimeCap, NULL},
        {"lead", &p.lead, NULL},
        {"reacquire", &p.reacquire, NULL},
        {"reaction", &p.reaction, NULL},
        {"proximity", &p.proximity, NULL},
        {"batch", NULL, &p.scheduleBatch},
        {"tokens", NULL, &p.tokens},
        {"tokenhold", &p.tokenHold, NULL},
        {"miss", &p.missSpread, NULL},
        {"callout", &p.calloutRadius, NULL},
        {"calloutdelay", &p.calloutDelay, NULL},
        {"flankers", NULL, &p.flankers},
        {"advance", &p.advance, NULL},
        {"forwardcover", NULL, &p.forwardCover},
        {"grenadecooldown", &p.grenadeCooldown, NULL},
        {"grenadewarn", &p.grenadeWarn, NULL},
        {"scriptbias", NULL, &p.scriptBias},
        {"perfectaim", NULL, &p.perfectAim},
        {"omniscient", NULL, &p.omniscient},
        {"sight", &p.sightScale, NULL},
        {"hearing", &p.hearingScale, NULL},
        {"damage", &p.damageTaken, NULL},
        {"exposure", &p.exposure, NULL},
        {"squadthink", &p.squadThink, NULL},
        {"teamsize", NULL, &p.teamSize},
        {"teamspersquad", NULL, &p.teamsPerSquad},
        {"squadflankers", NULL, &p.squadFlankers},
        {"flankmin", NULL, &p.flankMin},
        {"assault", NULL, &p.assault},
        {"searchafter", &p.searchAfter, NULL},
        {"boundhold", &p.boundHold, NULL},
        {"maxbounders", NULL, &p.maxBounders},
        {"boundneedscover", NULL, &p.boundNeedsCover},
        {"suppressors", NULL, &p.suppressors},
        {"chargers", NULL, &p.chargers},
        {"flushafter", &p.flushAfter, NULL},
        {"searchspots", NULL, &p.searchSpots},
        {"barkrest", &p.barkRest, NULL},
        {"regroup", &p.regroup, NULL},
        {"headshot", &p.headShot, NULL},
        {"damagedealt", &p.damageDealt, NULL},
        {"flinch", NULL, &p.flinch},
        {"assaultrest", &p.assaultRest, NULL},
    };
    for (size_t i = 0; i < sizeof(tunes) / sizeof(tunes[0]); i++) {
        if (strcmp(name, tunes[i].name) == 0) {
            if (tunes[i].f != NULL) {
                *tunes[i].f = value;
            } else {
                *tunes[i].i = (int)value;
            }
            return;
        }
    }
    fprintf(stderr, "FRONTLINE_AI_TUNE: no setting \"%s\"\n", name);
}

// The profile for FRONTLINE_AI, or -1 for off, or 0 to follow the difficulty.
int ProfileOverride() {
    const char* env = getenv("FRONTLINE_AI");
    if (env == NULL || *env == 0) {
        return 0;
    }
    if (strcmp(env, "off") == 0) {
        return -1;
    }
    for (int i = 0; i < 4; i++) {
        if (strcmp(env, kProfiles[i].name) == 0) {
            return i + 1;
        }
    }
    fprintf(stderr, "FRONTLINE_AI: \"%s\" is not off, easy, medium, hard or unfair\n", env);
    return 0;
}

bool NameHas(const CAIObject* ai, const char* prefix, const char* part) {
    BSObject* script = ScriptOf(ai);
    if (script == NULL || script->m_class == NULL) {
        return false;
    }
    const char* name = script->m_class->m_name;
    if (prefix != NULL && strncmp(name, prefix, strlen(prefix)) != 0) {
        return false;
    }
    return part == NULL || strstr(name, part) != NULL;
}

}  // namespace

State* Find(const CAIObject* ai) {
    for (int i = 0; i < s_numStates; i++) {
        if (s_states[i].ai == ai) {
            return &s_states[i];
        }
    }
    return NULL;
}

State* FindByNode(const ISceneNode* node) {
    if (node == NULL) {
        return NULL;
    }
    CAIDoodad* doodad = ((ISceneNode*)node)->GetAIDoodad();
    if (doodad == NULL || doodad->m_pFilter == NULL) {
        return NULL;
    }
    return Find(doodad->m_pFilter->m_pAIObject);
}

int NumStates() { return s_numStates; }
State* StateAt(int i) { return &s_states[i]; }

float Now() { return g_aigAIFilterGlobalObject.m_time; }
u32 Frame() { return g_aigAIFilterGlobalObject.m_frame; }

// xorshift32
float Random() {
    u32 x = s_random;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s_random = x;
    return (x >> 8) * (1.0f / 16777216.0f);
}

float RandomRange(float lo, float hi) { return lo + (hi - lo) * Random(); }

float RandomSigned(float lo, float hi) {
    float v = RandomRange(lo, hi);
    return Random() < 0.5f ? -v : v;
}

CPlayerObject* Player() { return g_scene.GetPlayer(0); }

CAIObject* PlayerAI() {
    CPlayerObject* player = Player();
    if (player == NULL) {
        return NULL;
    }
    CAIDoodad* doodad = player->GetAIDoodad();
    if (doodad == NULL || doodad->m_pFilter == NULL) {
        return NULL;
    }
    return doodad->m_pFilter->m_pAIObject;
}

Vec3 PlayerEye() {
    CVector3 v;
    Player()->m_camera.GetPosition(v);
    return Vec3(v.x, v.y, v.z);
}

Vec3 PlayerLook() {
    CVector3 v;
    Player()->m_camera.GetForward(v);
    return Normalized(Vec3(v.x, v.y, v.z));
}

bool ClearSight(const Vec3& from, const Vec3& to, CAIFilterObject* ignore) {
    CountLineTest();
    return !CAIFilterGlobal::CheckVisionLineToEnvironment(ToPos(from), ToPos(to), ignore);
}

bool ClearPath(const Vec3& from, const Vec3& to, CAIFilterObject* ignore) {
    CountLineTest();
    return !CAIFilterGlobal::CheckCollisionLineToEnvironment(ToPos(from), ToPos(to), ignore);
}

float HitDistance(const Vec3& from, const Vec3& to) {
    CountLineTest();
    return CAIFilterGlobal::GetCollisionDistLineToEnvironment(ToPos(from), ToPos(to), NULL, Length(to - from));
}

bool Alive(const CAIObject* ai) {
    return ai->m_status.m_vars[AISTATUS_HEALTH] > 0 && ai->m_status.m_vars[AISTATUS_DEAD] == 0;
}

BSObject* ScriptOf(const CAIObject* ai) { return ai->m_pFilter != NULL ? ai->GetScript() : NULL; }

int LogicState(CAIObject* ai) {
    BSObject* script = ScriptOf(ai);
    return script != NULL ? (int)script->m_threads[0].m_state : -1;
}

u32* RoamerWords(const State* s) {
    BSObject* script = s->roamer ? ScriptOf(s->ai) : NULL;
    return script != NULL && script->m_gameObject != NULL ? (u32*)script->m_gameObject->GetScriptData() : NULL;
}

Vec3 EyeOf(const CAIObject* target) {
    if (target == PlayerAI()) {
        return PlayerEye();
    }
    return Up(ToVec(target->m_position), ((CAIObject*)target)->IsCrouching() ? 1.0f : 1.5f);
}

void Trace(const char* format, ...) {
    if (!g_trace) {
        return;
    }
    va_list args;
    va_start(args, format);
    fprintf(stderr, "[ai %7.2f] ", Now());
    vfprintf(stderr, format, args);
    fputc('\n', stderr);
    va_end(args);
}

// Traced once a second: how many line tests the AI added.
void CountLineTest() {
    s_lineTests++;
    if (g_trace && Now() - s_lineTestsSince >= 1.0f) {
        Trace("line tests: %d in %.1f s", s_lineTests, Now() - s_lineTestsSince);
        s_lineTests = 0;
        s_lineTestsSince = Now();
    }
}

}  // namespace nai

using namespace nai;

void NativeAILevelStart(int difficulty, bool multiplayer) {
    int level = difficulty < 1 ? 1 : difficulty > 3 ? 3 : difficulty;
    int forced = ProfileOverride();
    g_nativeAIOn = !multiplayer && forced >= 0;
    if (forced > 0) {
        level = forced;
    } else if (level == 3 && NativeUnfairAI()) {
        level = 4;
    }
    g_profile = kProfiles[level - 1];
    g_level = level - 1;
    ParseTunes(getenv("FRONTLINE_AI_TUNE"), SetTune);
    const char* trace = getenv("FRONTLINE_AI_TRACE");
    g_trace = g_nativeAIOn && trace != NULL && *trace != 0 && strcmp(trace, "0") != 0;
    s_random = 0x2545F491u ^ (u32)level;
    NativeAIReset();
    if (g_nativeAIOn) {
        fprintf(stderr, "Rewritten AI: %s profile\n", g_profile.name);
    }
}

void NativeAIReset() {
    s_numStates = 0;
    ResetCover();
    ResetGrenades();
    ResetDirector();
    ResetScriptBias();
    ResetNavGraph();
    ResetSquads();
}

bool nai::SquadOn() { return g_nativeAIOn; }

// Infantry fighting the player get the profile's aim.
void NativeAIAdded(CAIObject* ai) {
    if (Find(ai) != NULL) {
        return;
    }
    if (s_numStates == kMaxStates) {
        Trace("state table full: %p not tracked", ai);
        return;
    }
    State* s = &s_states[s_numStates++];
    memset(s, 0, sizeof(*s));
    s->ai = ai;
    s->soldier = ai->field_0x15 == 4;
    s->hostile = ai->field_0x14 == 2;
    s->squad = s->soldier && NameHas(ai, "Soldier", NULL);
    s->roamer = s->squad && NameHas(ai, NULL, "_Roamer");
    if (BSObject* own = s->soldier ? ScriptOf(ai) : NULL) {
        s->soldierScript = DerivesFrom(own->m_class, "SoldierA_Roamer");
        s->balcony = DerivesFrom(own->m_class, "SoldierA_Balcony");
    }
    s->rank = -1;  // NativeAISetRank, once it's made
    s->record = -1;  // NativeAISetRecord
    s->nextSight = Now() + RandomRange(0.0f, 0.2f);
    s->hiddenSince = -1.0f;
    s->exposedSince = -1.0f;
    s->grenadeTan = kTan30;
    if (s->soldier && s->hostile) {
        ai->m_inaccuracy *= g_profile.inaccuracy;
        if (g_profile.aimTimeCap > 0.0f && ai->m_aimTime > g_profile.aimTimeCap) {
            ai->m_aimTime = g_profile.aimTimeCap;
        }
        ai->m_sightRange *= g_profile.sightScale;
        ai->m_hearingRadius *= g_profile.hearingScale;
    }
    BSObject* script = ScriptOf(ai);
    Trace("+ %p %s team %d kind %d inaccuracy %.2f aim time %.1f sight %.0f hearing %.0f%s", ai,
          script != NULL && script->m_class != NULL ? script->m_class->m_name : "?", ai->field_0x14, ai->field_0x15,
          ai->m_inaccuracy, ai->m_aimTime, ai->m_sightRange, ai->m_hearingRadius, s->roamer ? " (roamer)" : "");
}

void NativeAISetRecord(ISceneNode* soldier, int record) {
    if (State* s = FindByNode(soldier)) {
        s->record = record;
    }
}

void NativeAISetRank(ISceneNode* soldier, int rank) {
    State* s = FindByNode(soldier);
    if (s == NULL) {
        return;
    }
    s->rank = rank;
    s->post = ToVec(s->ai->m_position);
    static const char* const names[] = {"contractor", "grunt", "guard", "nco", "officer"};
    const NativeRankRule* rule = RuleOf(s);
    // A rank's aim: contractors miss more.
    if (rule != NULL && s->soldier && s->hostile && rule->aiAimScale > 0.0f && rule->aiAimScale != 1.0f) {
        s->ai->m_inaccuracy *= rule->aiAimScale;
    }
    Trace("%p is %s (inaccuracy %.2f)", s->ai, rank >= 0 && rank < 5 ? names[rank] : "unranked", s->ai->m_inaccuracy);
}

const NativeRankRule* nai::RuleOf(const State* s) { return s != NULL ? NativeRankRuleOf(s->rank) : NULL; }
bool nai::MayMove(const State* s) { const NativeRankRule* r = RuleOf(s); return r == NULL || r->aiMove; }
bool nai::MayFlank(const State* s) { const NativeRankRule* r = RuleOf(s); return r == NULL || r->aiFlank; }
bool nai::MayCharge(const State* s) { const NativeRankRule* r = RuleOf(s); return r == NULL || r->aiCharge; }
bool nai::RanksFirst(const State* s) { const NativeRankRule* r = RuleOf(s); return r != NULL && r->aiFirst; }
bool nai::BoundsLast(const State* s) { const NativeRankRule* r = RuleOf(s); return r != NULL && r->aiBoundLast; }
bool nai::KeepsBehind(const State* s) { const NativeRankRule* r = RuleOf(s); return r != NULL && r->aiBehind; }
float nai::PostRadius(const State* s) { const NativeRankRule* r = RuleOf(s); return r != NULL ? r->aiPost : 0.0f; }

void NativeAIRemoved(CAIObject* ai) {
    State* s = Find(ai);
    if (s != NULL) {
        if (s->squadId > 0) {
            SquadMemberDied(s);
        }
        *s = s_states[--s_numStates];
    }
}

int NativeAIReactionFrames(CAIObject* ai, int frames) {
    if (frames <= 0) {
        return frames;
    }
    float scale = g_profile.reaction;
    if (const NativeRankRule* rule = RuleOf(Find(ai))) {
        scale *= rule->aiReactScale > 0.0f ? rule->aiReactScale : 1.0f;  // contractors react slower
    }
    int scaled = (int)(frames * scale + 0.5f);
    return scaled < 1 ? 1 : scaled;
}

float NativeAIProximityRange() { return g_profile.proximity; }

int NativeAIScheduleBatch(int original) { return NativeAIOn() ? g_profile.scheduleBatch : original; }

// Enemy soldiers take the profile's share of a hit's damage, at least 1.
int NativeAIDamageTaken(ISceneNode* target, int damage) {
    if (g_profile.damageTaken == 1.0f || damage <= 0) {
        return damage;
    }
    State* s = FindByNode(target);
    if (s == NULL || !s->soldier || !s->hostile) {
        return damage;
    }
    int taken = (int)(damage * g_profile.damageTaken + 0.5f);
    taken = taken < 1 ? 1 : taken;
    Trace("%p takes %d of a hit's %d damage", s->ai, taken, damage);
    return taken;
}

float NativeAIHeadShotScale(ISceneNode* target) {
    if (g_profile.headShot == 3.0f) {
        return 3.0f;
    }
    State* s = FindByNode(target);
    return s != NULL && s->soldier && s->hostile ? g_profile.headShot : 3.0f;
}

int NativeAIDamageDealt(ISceneNode* shooter, int damage) {
    if (g_profile.damageDealt == 1.0f || damage <= 0 || shooter == NULL) {
        return damage;
    }
    State* s = FindByNode(shooter);
    if (s == NULL || !s->soldier || !s->hostile) {
        return damage;
    }
    int dealt = (int)(damage * g_profile.damageDealt + 0.5f);
    Trace("%p's bullet does %d, not %d", s->ai, dealt, damage);
    return dealt;
}
