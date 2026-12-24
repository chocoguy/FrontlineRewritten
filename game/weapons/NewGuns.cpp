// Guns that aren't on the disc (weapons/NewGuns.h).

#include "weapons/NewGuns.h"

#include <cstdio>
#include <cstdlib>

#include "core/Main.h"
#include "dolphin/os.h"
#include "frontline/hooks.h"
#include "frontline/models.h"
#include "player/PlayerObject.h"
#include "ui/ShellMenu.h"
#include "weapons/PlayerWeaponObject.h"
#include "weapons/Weapon.h"
#include "world/imports/Imports.h"

namespace newguns {
namespace {

// Their types go up by one from kFirst.
const Gun kGuns[] = {
    {kFirst, 0x08687E5C, "Carrot Rifle", 15, 0x6E584C98, {{2, 1}, {1, 3}}, NativeCarrotRifle, "carrot_rifle", {"Weapon", "Bolt_03"}},
};
enum { kNumGuns = sizeof(kGuns) / sizeof(kGuns[0]) };
static_assert(kNumGuns <= kSlots - kFirst, "no slot left");

bool g_here[kNumGuns];  // this stage has it

// Grenades and the ID papers aren't guns.
bool IsFirearm(int type) { return type != 0x21 && type != 0x22 && type != 0x25; }

}  // namespace

void LevelStart(int mission, int stage, bool multiplayer) {
    for (int i = 0; i < kNumGuns; i++) {
        const Gun& gun = kGuns[i];
        int joints = 0;
        while (joints < 4 && gun.joints[joints] != NULL) {
            joints++;
        }
        g_here[i] = !multiplayer && gun.wanted() != 0 && NativeModelRead(gun.model, gun.joints, joints) != 0;
        if (!g_here[i]) {
            continue;
        }
        const int* from = gun.from[mission == gun.from[0][0] && stage == gun.from[0][1] ? 1 : 0];
        NativeImport im = {};
        im.kind = NATIVE_IMPORT_WEAPON;
        im.fromMission = from[0];
        im.fromStage = from[1];
        im.weaponType = gun.type;
        im.crc = gun.actsAsCrc;
        im.alias = gun.crc;
        im.player = 1;
        frontline::imports::AddImport(im);
    }
}

const Gun* ByCrc(u32 crc) {
    for (int i = 0; i < kNumGuns; i++) {
        if (g_here[i] && kGuns[i].crc == crc) {
            return &kGuns[i];
        }
    }
    return NULL;
}

int ActsAs(int type) {
    return type >= kFirst && type < kFirst + kNumGuns ? kGuns[type - kFirst].actsAs : type;
}

int NumAdded(int count) {
    bool any = false;
    for (bool here : g_here) {
        any = any || here;
    }
    if (any && count != kFirst) {
        fprintf(stderr, "[new guns] the stage has %d weapon types, not %d: none added\n", count, (int)kFirst);
        return 0;
    }
    return any ? kNumGuns : 0;
}

void AddProperties(WeaponProperties_struct* props, int count) {
    for (int i = 0; i < NumAdded(count); i++) {
        WeaponProperties_struct& p = props[kGuns[i].type];
        p = props[kGuns[i].actsAs];
        p.m_crc = kGuns[i].crc;
        p.m_modelName[0] = 0;  // (nobody else carries it)
    }
}

void Load(CPlayerObject* player, int type) {
    if (type < kFirst || player->m_weapons[type] == NULL) {
        return;
    }
    CWeapon* weapon = player->m_weapons[type]->m_pWeapon;
    weapon->AddAmo(weapon->m_pProperties->m_maxAmmo);
    weapon->DoneReloading();
    weapon->AddAmo(weapon->m_pProperties->m_maxAmmo);  // (and what the clip took)
}

void Update(CPlayerObject* player) {
    const CPlayerWeaponObject* held = player->GetCurrentPlayerWeapon();
    if (held == NULL || held->m_pWeapon == NULL || !IsFirearm(held->m_pWeapon->m_weaponType)) {
        return;
    }
    for (int i = 0; i < kNumGuns; i++) {
        CPlayerWeaponObject* slot = player->m_weapons[kGuns[i].type];
        if (g_here[i] && slot != NULL && !slot->m_selectable) {
            slot->m_selectable = 1;
        }
    }
}

int FiringState(const CPlayerObject* player, int state, int type) {
    enum { kFire = 8004, kLastShot = 8011 };
    const int as = ActsAs(type);
    if (as != type && state == kFire && (as == 14 || as == 15 || as == 29) && player != NULL &&
        player->GetCurrentWeaponClipAmoCount() == 1) {
        state = kLastShot;
    }
    // FRONTLINE_WEAPON_TRACE=1, as RewrittenWeapons.cpp's.
    static const char* const s_trace = getenv("FRONTLINE_WEAPON_TRACE");
    if (s_trace != NULL && atoi(s_trace) != 0) {
        fprintf(stderr, "[weapons] %.3f type %d plays %d\n", (float)OSGetTime() / (float)OS_TIMER_CLOCK, type, state);
    }
    return state;
}

}  // namespace newguns
