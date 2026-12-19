// Rewritten's enemy grenades (GP13; weapons/EnemyGrenades.h). The design is
// in docs/port/enemy-grenades-plan.md.
//
// Arming (G1). A soldier throws grenades only if one of its weapon slots
// holds one: SoldierA_Roamer's setup calls SetGrenadeSlot, which stores the
// first slot holding weapon type 0x21, 0x22, 0x26 or 0x28 in its instance
// word 32 (-1 for none), and its throw check (thread 1, 0x3C7) needs that
// word. CreateGerman fills slots 0-2 from the placed record, and the
// script's start event is queued, so a grenade added right after those runs
// before SetGrenadeSlot does. The soldier still holds its gun (ArmSoldier
// takes slot 0), and slot 3 stays free for grenades it catches.
//
// The spam (G2). The scripts throw when SoldierA_Roamer's thread 1 function
// 0x3C7 finds the soldier ready (its global 30), armed (word 32), and either
// a roll passes (GetRandomInteger(0, 99) below 10/25/40 by aggression, at
// 0x020C) or it was told to; then SetupGrenadeShot must find an arc, which
// goes through the AI's gate (game/ai/enhanced/Grenades.cpp). After a throw
// the soldier is ready again after GetRandomInteger(700, 1200) frames (at
// 0x03E4, the delay of a RegisterTimerEvent for event 0x5D). Here, by
// difficulty: the gate's cap on live enemy grenades and its cooldown
// (kSpam), the roll pulled toward throwing and the wait shortened (kSites,
// checked by tools/bsdis.py --check-sites game/weapons/EnemyGrenades.cpp).
// These follow the setting live; with FRONTLINE_AI=off only the script
// sites apply (the original's gate has no cap).
//
// Bigger blasts (G3). Detonate builds the CExplosion from the thrown
// bullet's properties (weapbul_*.dat); hand grenades (thrown types 3 and 4)
// get kRadiusScale times that radius, whoever threw them. The AI's warning
// radius and the run-away distance the scripts ask for scale with it
// (game/ai/enhanced/Grenades.cpp, cover.cpp).
//
// Parked for now: NativeEnemyGrenades() is 0 (platform/src/settings.cpp), so
// none of this runs. Switches: FRONTLINE_GRENADE_TRACE=1 (a line per stage, per enemy
// armed and per script site, on stderr), FRONTLINE_GRENADE_TUNE=cap=3,
// cooldown=2.5,throw=0.4,rearm=0.45,range=8,radius=1.5 (this stage's row,
// by name).

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "ai/enhanced/AIInternal.h"
#include "ui/ShellMenu.h"
#include "ai/SoldierObject.h"
#include "script/ScriptMachine.h"
#include "script/ScriptTypes.h"
#include "core/GameLoop.h"
#include "weapons/Weapon.h"
#include "weapons/WeaponFactory.h"
#include "weapons/EnemyGrenades.h"
#include "frontline/hooks.h"

namespace {

// The grenades' weapon CRCs: the stick grenade (the Germans' usual one) and
// the egg grenade.
const int kStickGrenade = (int)0x83674487;
const int kEggGrenade = (int)0xA55DDA2D;
const int kNoWeapon = (int)0xFB9630C9;  // AddWeapon empties the slot

// The slots a grenade may go in, in order: never 0 (the gun) or 3 (caught
// grenades, GiveEnemyGrenadeWeapon).
const int kSlots[] = {2, 1, 4, 5, 6, 7, 8};

// The spam by difficulty (starting values, tuned by playing). `throwRoll`
// scales the throw roll (0..99, below 10/25/40 throws): 0.5 doubles the
// chance, 0 always throws. `rearm` scales the wait before a soldier may
// throw again (originally 11.7-20 s).
struct Spam {
    const char* name;
    int cap;          // enemy grenades out at once
    float cooldown;   // s between enemy throws
    float throwRoll;
    float rearm;
    float minRange;   // the closest target a grenade is thrown at (originally 10)
};
const Spam kSpam[4] = {
    // name     cap cool  throw   rearm  range
    {"easy",    1,  6.0f, 0.667f, 0.75f, 8.0f},
    {"medium",  2,  4.0f, 0.5f,   0.6f,  8.0f},
    {"hard",    3,  2.5f, 0.4f,   0.45f, 8.0f},
    {"unfair",  4,  1.5f, 0.0f,   0.35f, 8.0f},
};

// The soldier scripts' grenade decisions. Each is a GetRandomInteger call at
// a word of the class's own code in thread 1 (Anim), with these arguments.
enum Kind { kChance, kScale };
struct Site {
    const char* cls;
    u8 thread;
    u16 word;
    u8 kind;
    s32 a, b;
    const char* what;
};
const Site kSites[] = {
    {"SoldierA_Roamer", 1, 0x020C, kChance, 0, 99, "throw roll (10/25/40% by aggression)"},
    {"SoldierA_Roamer", 1, 0x03E4, kScale, 700, 1200, "wait before throwing again (frames)"},
};
const int kNumSites = sizeof(kSites) / sizeof(kSites[0]);

Spam s_spam = kSpam[0];  // this stage's row, tuned

// Hand grenades' blast radius, times the original's.
const float kRadiusScale = 1.5f;
float s_radiusScale = kRadiusScale;  // tuned
int s_blastsTraced;                  // the first few blasts each stage

bool s_armed;       // this stage's enemies are armed (latched at load)
const int kNotLookedUp = -1;  // no weapon has this CRC
int s_grenadeCrc;   // the grenade they get, 0 when the stage has neither, or kNotLookedUp
int s_difficulty;
int s_numArmed;     // this stage, for the trace
int s_numHad;

bool TraceOn() {
    static const bool on = [] {
        const char* env = getenv("FRONTLINE_GRENADE_TRACE");
        return env != NULL && strcmp(env, "0") != 0;
    }();
    return on;
}

void Trace(const char* format, ...) {
    if (!TraceOn()) {
        return;
    }
    va_list args;
    va_start(args, format);
    fprintf(stderr, "[grenades] ");
    vfprintf(stderr, format, args);
    fprintf(stderr, "\n");
    va_end(args);
}

// SetGrenadeSlot's test.
bool IsGrenade(const CWeapon* weapon) {
    if (weapon == NULL) {
        return false;
    }
    u32 type = (u32)weapon->m_weaponType;
    return type - 0x21 <= 1 || type == 0x26 || type == 0x28;
}

bool StageHas(int crc) {
    int index;
    return g_WeaponFactory.GetWeaponPropertiesByCRC(crc, &index) != NULL;
}

// The spam applies: the setting on (live), single player.
bool Spamming() { return NativeEnemyGrenades() != 0 && !g_bInMultiplayerMode; }

void SetTune(const char* name, float value) {
    if (strcmp(name, "cap") == 0) {
        s_spam.cap = (int)value;
    } else if (strcmp(name, "cooldown") == 0) {
        s_spam.cooldown = value;
    } else if (strcmp(name, "throw") == 0) {
        s_spam.throwRoll = value;
    } else if (strcmp(name, "rearm") == 0) {
        s_spam.rearm = value;
    } else if (strcmp(name, "range") == 0) {
        s_spam.minRange = value;
    } else if (strcmp(name, "radius") == 0) {
        s_radiusScale = value;
    } else {
        fprintf(stderr, "FRONTLINE_GRENADE_TUNE: no setting \"%s\"\n", name);
    }
}

// The running script's soldier is an enemy.
bool EnemyScript() {
    BSObject* obj = g_pBSObject;
    return obj != NULL && obj->m_trigger != NULL && obj->m_trigger->m_data != NULL &&
           obj->m_trigger->m_data->m_team == 2;
}

int FreeWeapons() {
    int n = 0;
    for (CWeapon* w = g_WeaponFactory.m_free; w != NULL; w = (CWeapon*)w->m_pNextFree) {
        n++;
    }
    return n;
}

}  // namespace

void NativeGrenadesLevelStart(int difficulty, bool multiplayer) {
    s_difficulty = difficulty >= 1 && difficulty <= 3 ? difficulty : 1;
    // Unfair AI replaces Hard, as the AI's profile does.
    s_spam = kSpam[s_difficulty == 3 && NativeUnfairAI() ? 3 : s_difficulty - 1];
    s_radiusScale = kRadiusScale;
    s_blastsTraced = 0;
    nai::ParseTunes(getenv("FRONTLINE_GRENADE_TUNE"), SetTune);
    s_armed = !multiplayer && NativeEnemyGrenades() != 0;
    // The weapon table loads later in the level's load (CWeaponFactory::Init),
    // so the grenade is looked up at the first soldier.
    s_grenadeCrc = kNotLookedUp;
    s_numArmed = 0;
    s_numHad = 0;
    Trace("stage start: difficulty %d, %s, enemy grenades %s; %s: %d at once, %.1f s apart, throw roll x%.2f, "
          "re-arm x%.2f, range %.1f, blast radius x%.2f",
          s_difficulty, multiplayer ? "multiplayer" : "single player", s_armed ? "on" : "off", s_spam.name,
          s_spam.cap, s_spam.cooldown, s_spam.throwRoll, s_spam.rearm, s_spam.minRange, s_radiusScale);
}

void NativeArmEnemyGrenade(CSoldierObject* soldier, int team) {
    if (!s_armed || team != 2 || soldier == NULL) {
        return;
    }
    if (s_grenadeCrc == kNotLookedUp) {
        // FRONTLINE_GRENADE_KIND=egg arms with the egg grenade (for comparing).
        const char* kind = getenv("FRONTLINE_GRENADE_KIND");
        bool egg = kind != NULL && strcmp(kind, "egg") == 0;
        s_grenadeCrc = !egg && StageHas(kStickGrenade) ? kStickGrenade : StageHas(kEggGrenade) ? kEggGrenade : 0;
        Trace("this stage's grenade: %s", s_grenadeCrc == kStickGrenade ? "stick"
                                          : s_grenadeCrc == kEggGrenade ? "egg (no stick grenade)"
                                                                        : "none (neither is in the weapon table)");
    }
    if (s_grenadeCrc == 0) {
        return;
    }
    for (int i = 0; i < SOLDIER_NUM_WEAPONS; i++) {
        if (IsGrenade(soldier->m_pWeapons[i])) {
            s_numHad++;
            Trace("%p already has a grenade in slot %d (%d had one, %d armed)", soldier, i, s_numHad, s_numArmed);
            return;
        }
    }
    for (int k = 0; k < (int)(sizeof(kSlots) / sizeof(kSlots[0])); k++) {
        int slot = kSlots[k];
        if (soldier->m_pWeapons[slot] != NULL) {
            continue;
        }
        if (g_WeaponFactory.m_free == NULL) {
            // CWeaponFactory::TakeWeapon doesn't check for an empty pool.
            Trace("%p not armed: the weapon pool is empty", soldier);
            return;
        }
        if (soldier->AddWeapon(slot, s_grenadeCrc) && IsGrenade(soldier->m_pWeapons[slot])) {
            s_numArmed++;
            Trace("%p armed in slot %d (%d armed, %d had one, %d weapons free)", soldier, slot, s_numArmed, s_numHad,
                  TraceOn() ? FreeWeapons() : 0);
        } else {
            soldier->AddWeapon(slot, kNoWeapon);
            Trace("%p: the grenade in slot %d isn't a grenade type", soldier, slot);
        }
        return;
    }
    Trace("%p not armed: no free slot", soldier);
}

bool NativeGrenadeSpam(NativeGrenadeLimits* out) {
    if (!Spamming()) {
        return false;
    }
    out->cap = s_spam.cap < 1 ? 1 : s_spam.cap;
    out->cooldown = s_spam.cooldown;
    out->minRange = s_spam.minRange;
    return true;
}

int NativeGrenadeScriptRandom(int lo, int hi, int value) {
    if (!Spamming()) {
        return value;
    }
    const char* cls;
    int thread;
    int word;
    if (!nai::CallSite(&cls, &thread, &word)) {
        return value;
    }
    for (int i = 0; i < kNumSites; i++) {
        const Site& site = kSites[i];
        if (site.thread != thread || site.word != word || site.a != lo || site.b != hi ||
            strcasecmp(site.cls, cls) != 0 || !EnemyScript()) {
            continue;
        }
        int biased = value;
        if (site.kind == kChance) {
            biased = lo + (int)((value - lo) * s_spam.throwRoll);
            biased = biased < lo ? lo : biased > hi ? hi : biased;
        } else {
            biased = (int)(value * s_spam.rearm + 0.5f);
            biased = biased < 1 ? 1 : biased;
        }
        Trace("%p %s: %d -> %d", g_pBSObject, site.what, value, biased);
        return biased;
    }
    return value;
}

float NativeGrenadeRadiusScale(void) { return Spamming() && s_radiusScale > 0.0f ? s_radiusScale : 1.0f; }

float NativeGrenadeRadius(int type, float radius) {
    bool grenade = type == 3 || type == 4;
    float scaled = grenade ? radius * NativeGrenadeRadiusScale() : radius;
    if (TraceOn() && s_blastsTraced < 32) {
        s_blastsTraced++;
        Trace("blast: thrown type %d, radius %.2f -> %.2f", type, radius, scaled);
    }
    return scaled;
}
