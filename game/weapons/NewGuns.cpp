// Guns that aren't on the disc (weapons/NewGuns.h).

#include "weapons/NewGuns.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/Main.h"
#include "dolphin/os.h"
#include "frontline/hooks.h"
#include "frontline/models.h"
#include "player/PlayerObject.h"
#include "render/DynamicMesh.h"
#include "render/StaticMesh.h"
#include "ui/ShellMenu.h"
#include "weapons/Loadout.h"
#include "weapons/PlayerWeaponObject.h"
#include "weapons/Weapon.h"
#include "world/LevelFile.h"
#include "world/imports/Imports.h"
#include "world/imports/ImportsInternal.h"

namespace newguns {
namespace {

// The enemies' Kar98k: 13.5 cm forward in the Springfield's hands, where its bolt's
// handle is the Springfield's to 7 mm and its grip and muzzle to 1 cm. Its handle, bolt
// and cocking piece are parts of their own (tools/viewmodel.py reads the model). Where
// the closed bolt is: FRONTLINE_SIGHT_JOINTS=1.
const SoldiersGun kSoldiersKar98k = {12,       "KAR98.MSH",         {0.0f, 0.135f, 0.0f},
                                     "Bolt_03", {0.0001f, 0.4837f, 0.0420f}, {-0.05f, -0.21f, -0.012f},
                                     {0.05f, -0.03f, 0.05f}, "kar98k_sights"};

// Their types go up by one from kFirst.
const Gun kGuns[] = {
    {kCarrotRifle, 0x08687E5C, "Carrot Rifle", 15, 0x6E584C98, {{2, 1}, {1, 3}}, NativeCarrotRifle, "carrot_rifle",
     {"Weapon", "Bolt_03"}, NULL},
    {kKar98k, 0x577CB7D2, "Kar98k", 15, 0x6E584C98, {{2, 1}, {1, 3}}, NULL, "kar98k", {"Weapon", "Bolt_03"},
     &kSoldiersKar98k},
};
enum { kNumGuns = sizeof(kGuns) / sizeof(kGuns[0]) };
static_assert(kNumGuns <= kSlots - kFirst, "no slot left");

bool g_here[kNumGuns];   // this stage has it
bool g_file[kNumGuns];   // ... and it's content/models' (else a soldier's)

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
        const bool wanted = !multiplayer && (gun.wanted == NULL || gun.wanted() != 0);
        g_file[i] = wanted && (gun.soldiers == NULL || NativeModelThere(gun.model) != 0) &&
                    NativeModelRead(gun.model, gun.joints, joints) != 0;
        g_here[i] = wanted && (g_file[i] || gun.soldiers != NULL);
        if (!g_here[i]) {
            continue;
        }
        if (!g_file[i]) {
            frontline::imports::AllowFile(gun.soldiers->model, 0, 0, gun.name);
            NativeModelRead(gun.soldiers->sights, gun.joints, 1);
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

bool PutInHands(const Gun& gun, CDMesh* mesh, const bool* arm, u32 numParts) {
    if (g_file[&gun - kGuns]) {
        return mesh->HangModel(gun.model, arm, numParts);
    }
    const SoldiersGun& his = *gun.soldiers;
    bool loaded = false;
    void* data = TLT_LoadFromRepository(his.model, NULL, &loaded);
    if (data == NULL) {
        return false;
    }
    CStaticMesh* model = new CStaticMesh;  // (stays, as its pieces draw with its textures)
    model->Init(data, !loaded);
    CDMesh::Hold holds[2] = {{his.bolt, {}}, {"Weapon", {}}};
    for (int a = 0; a < 3; a++) {
        holds[0].hold.low[a] = his.boltLow[a];
        holds[0].hold.high[a] = his.boltHigh[a];
        holds[0].hold.move[a] = his.at[a] - his.boltAt[a];
        holds[1].hold.low[a] = -10.0f;
        holds[1].hold.high[a] = 10.0f;
        holds[1].hold.move[a] = his.at[a];
    }
    if (!mesh->HangProp(*model, holds, 2, arm, numParts)) {
        return false;
    }
    mesh->HangMore(his.sights, arm, numParts);
    return true;
}

void DressRecord(const Gun& gun, TLTResourceField* fields) {
    if (gun.type != kKar98k) {
        return;
    }
    const auto set = [&](int field, float value) {
        fields[field].kind = fields[22].kind;  // (a number's: a 0 can have a name's)
        memcpy(&fields[field].value, &value, sizeof(value));
    };
    fields[3].value = 0;   // the scope's picture
    fields[20].value = 2;  // aims without one, as the M1 Garand does: its zoom, and how
    set(25, 18.0f);        // fast he looks about
    set(26, 0.1875f);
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
        if (kGuns[i].soldiers != NULL) {
            p.m_soundType = props[kGuns[i].soldiers->type].m_soundType;
        }
    }
}

void Load(CPlayerObject* player, int type) {
    if (type < kFirst || player->m_weapons[type] == NULL || kGuns[type - kFirst].wanted == NULL) {
        return;
    }
    CWeapon* weapon = player->m_weapons[type]->m_pWeapon;
    weapon->AddAmo(loadout::StartRounds(weapon->m_pProperties->m_maxAmmo));  // (as weapons/Slots.cpp gives the others)
    weapon->DoneReloading();
}

void Update(CPlayerObject* player) {
    const CPlayerWeaponObject* held = player->GetCurrentPlayerWeapon();
    if (held == NULL || held->m_pWeapon == NULL || !IsFirearm(held->m_pWeapon->m_weaponType)) {
        return;
    }
    for (int i = 0; i < kNumGuns; i++) {
        CPlayerWeaponObject* slot = player->m_weapons[kGuns[i].type];
        if (g_here[i] && kGuns[i].wanted != NULL && slot != NULL && !slot->m_selectable) {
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
