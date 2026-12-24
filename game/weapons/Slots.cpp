// Two guns and a grenade button (weapons/Slots.h).

#include "weapons/Slots.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "audio/Sound.h"
#include "dolphin/os.h"
#include "frontline/guns.h"
#include "frontline/hooks.h"
#include "player/InputManager.h"
#include "player/PlayerObject.h"
#include "math/MathFun.h"
#include "script/ScriptTypes.h"
#include "ui/ShellMenu.h"
#include "weapons/AmmoCrates.h"
#include "weapons/GroundGuns.h"
#include "weapons/Loadout.h"
#include "weapons/NewGuns.h"
#include "weapons/PlayerWeaponObject.h"
#include "weapons/Weapon.h"
#include "world/PropertyData.h"
#include "world/imports/Imports.h"

namespace slots {
namespace {

enum { kMarkII = 0x21, kStickGrenade = 0x22, kPapers = 0x25, kCarrot = newguns::kCarrotRifle };

// The Player script's states (thread 0), the same in every stage.
enum {
    kIdle = 6,
    kLower = 11,  // to 13: puts the weapon away, switches, takes up the next
    kRaise = 13,
    kCook = 14,  // to 18: a grenade cooked from the start (14, 15), or with the pin
    kPin = 16,   // drawn first (16, 17), and thrown (18)
    kThrow = 18,
};
enum { kSwitch = 0x12 };  // the script's event for the next weapon's button
enum { kDown = 8001, kUp = 8000, kFar = 8009, kNear = 8010 };  // animations; a grenade's 8001 is also its pin

// How much faster than the disc's the hands are around a throw.
const float kLowerSpeed = 4.0f, kRaiseSpeed = 4.0f, kPinSpeed = 1.5f, kAwaySpeed = 8.0f, kBackSpeed = 1.5f;
const float kAfterSpeed = 2.5f;  // the arm, once the grenade has left it
const float kPatience = 40.0f;  // frames the script has to take the button in
const float kStuck = 180.0f;    // ... and to have the grenade in hand

enum Phase { NONE, ASK, DRAW, HOLD, THROW, AWAY, BACK };

bool g_on;
bool g_haveGuns;  // guns.json has the stage
NativeStageGuns g_guns;
bool g_picked;  // g_guns.start is the loadout's
int g_issued;   // ... and this the stage's own first gun

bool g_given;
Phase g_phase;
float g_time;      // frames in this phase
float g_held;      // frames since the button was pressed
bool g_down;       // the button
bool g_released;
int g_grenade, g_back;
int g_grenades;  // before the throw
int g_wanted;
int g_leaving = -1;  // he makes room with it, once it's out of his hands

CWeapon* WeaponAt(const CPlayerObject* player, int type) {
    const CPlayerWeaponObject* slot = player->m_weapons[type];
    return slot != NULL ? slot->m_pWeapon : NULL;
}

int Rounds(const CPlayerObject* player, int type) {
    const CWeapon* weapon = WeaponAt(player, type);
    return weapon != NULL ? weapon->m_clipAmmo + weapon->m_reserveAmmo : 0;
}

bool IsGrenade(int type) { return type == kMarkII || type == kStickGrenade; }

int ScriptState(const CPlayerObject* player) {
    return player->m_pScriptObject != NULL ? player->m_pScriptObject->m_threads[0].m_state : -1;
}

void Enter(Phase phase) {
    g_phase = phase;
    g_time = 0.0f;
}

// A quarter of what `type` can carry, the magazine filled from it.
void Give(CPlayerObject* player, int type) {
    CPlayerWeaponObject* slot = player->m_weapons[type];
    if (slot == NULL || slot->m_pWeapon == NULL) {
        fprintf(stderr, "[guns] the stage has no weapon %d to start with\n", type);
        return;
    }
    CWeapon* weapon = slot->m_pWeapon;
    weapon->Empty();
    slot->AddAmo(loadout::StartRounds(weapon->m_pProperties->m_maxAmmo));
    slot->DoneReloading();
    slot->m_selectable = 1;
    Trace("starts with %s, %d + %d", slot->m_name, weapon->m_clipAmmo, weapon->m_reserveAmmo);
}

void GiveStart(CPlayerObject* player) {
    g_given = true;
    if (!g_haveGuns || g_guns.story) {
        return;
    }
    if (g_picked && WeaponAt(player, g_guns.start[0]) == NULL) {
        fprintf(stderr, "[guns] the stage couldn't borrow weapon %d; it gives its own\n", g_guns.start[0]);
        g_guns.start[0] = g_issued;
    }
    for (int i = 0; i < g_guns.numStart; i++) {
        Give(player, g_guns.start[i]);
    }
    // (With no loadout to pick it in, the carrot rifle takes what's free.)
    if (!g_picked && g_guns.numStart < NATIVE_GUN_SLOTS && player->m_weapons[kCarrot] != NULL) {
        Give(player, kCarrot);
    }
    if (g_guns.numStart > 0 && player->m_curWeapon < 0) {
        // As BIFunc_AddPlayerAmmo takes up a first gun.
        if (CPlayerWeaponObject* first = player->m_weapons[g_guns.start[0]]) {
            first->m_hideFrames = 3;
        }
        player->TriggerScriptEvent(0xA2, NULL, false);
        player->CycleWeapon(1, g_guns.start[0]);
    }
}

bool ButtonDown(const CPlayerObject* player) {
    const NativeInput& in = NativeFrameInput(player->m_controllerPort);
    return ((in.held | in.pressed) & NATIVE_ACTION_GRENADE) != 0;
}

bool CanThrow(const CPlayerObject* player) {
    return !player->m_dead && !player->m_hideWeapon && !player->m_onMG && !player->m_mounting && !player->m_climbing &&
           player->m_curWeapon >= 0;
}

// Asks the script to switch, if it's in a state that would for the player's button.
void AskSwitch(CPlayerObject* player, int type) {
    g_wanted = type;
    player->TriggerScriptEvent(kSwitch, NULL, true);
}

void UpdateThrow(CPlayerObject* player, float dt) {
    const int state = ScriptState(player);
    const bool holdsGrenade = player->m_curWeapon >= 0 && IsGrenade(player->m_curWeapon);
    g_time += dt;
    g_held += dt;
    switch (g_phase) {
    case NONE:
        break;
    case ASK:
        // Until the script takes it: it doesn't while it lowers a gun, say.
        if (g_wanted < 0) {
            Enter(DRAW);
        } else if (state >= kLower && state <= kRaise) {
            // (On its way: the switch takes g_wanted.)
        } else if (g_time > kPatience || !CanThrow(player)) {
            Trace("the script won't take up a grenade (state %d)", state);
            g_wanted = -1;
            Enter(NONE);
        } else {
            AskSwitch(player, g_grenade);
        }
        break;
    case DRAW:
        if (state == kCook || state == kPin) {
            Enter(HOLD);
        } else if (!holdsGrenade || g_time > kStuck) {
            Enter(BACK);
        }
        break;
    case HOLD:
        if (player->m_grenadeHoldTime >= 0.0f && player->m_grenadeHoldTime < g_held) {
            // Held since the button went down, not only since the grenade was ready.
            player->m_grenadeHoldTime = g_held < 120.0f ? g_held : 120.0f;
        }
        if (state != kCook && state != kPin) {
            Trace("thrown after %.0f frames, %.0f of them in hand", g_held, g_time);
            Enter(THROW);
        } else if (!g_down && player->m_grenadeHoldTime >= 0.0f) {
            g_released = true;
        }
        break;
    case THROW:
        // The last one: the script switches by itself. Else it's told to.
        g_wanted = g_back;
        if (!holdsGrenade) {
            g_wanted = -1;
            Enter(BACK);
        } else if (state == kIdle) {
            Enter(AWAY);
            AskSwitch(player, g_back);
        }
        break;
    case AWAY:
        if (!holdsGrenade) {
            Enter(BACK);
        } else if (state == kIdle) {
            AskSwitch(player, g_back);
        }
        break;
    case BACK:
        g_wanted = -1;
        if (state != kRaise || g_time > kStuck) {
            Trace("back to weapon %d, %d grenades left", player->m_curWeapon, Rounds(player, g_grenade));
            Enter(NONE);
        }
        break;
    }
}

const char* ClassName(const BSObject* script) {
    return script != NULL && script->m_class != NULL && script->m_class->m_name != NULL ? script->m_class->m_name : "";
}

// A placed record's scripts: its own (at 0x40) and its child's (0x4C).
const char* RecordScript(const BSObject* script, int at) {
    const char* name = *(PTR32(const char)*)((u8*)script->m_trigger->m_data + at);
    return name != NULL ? name : "";
}

// The gun he makes room with goes on the ground.
void PutDownLeaving(CPlayerObject* player) {
    const int type = g_leaving;
    g_leaving = -1;
    const int rounds = Rounds(player, type);
    WeaponAt(player, type)->Empty();
    groundguns::PutDown(player, type, rounds);
}

}  // namespace

void Trace(const char* format, ...) {
    static const bool s_on = getenv("FRONTLINE_GUN_TRACE") != NULL && atoi(getenv("FRONTLINE_GUN_TRACE")) != 0;
    if (!s_on) {
        return;
    }
    va_list args;
    va_start(args, format);
    fprintf(stderr, "[guns] %.2f ", (double)OSGetTime() / OS_TIMER_CLOCK);
    vfprintf(stderr, format, args);
    fprintf(stderr, "\n");
    va_end(args);
}

bool GivesGun(const BSObject* pickup) {
    for (const char* name = ClassName(pickup); *name != 0; name++) {
        if (strncasecmp(name, "weapon", 6) == 0) {
            return true;
        }
    }
    return false;
}

// The loadout's guns in place of the stage's pair, with what it takes to have them.
static void TakeLoadout(int mission, int stage) {
    int picked[NATIVE_GUN_SLOTS];
    const int count = g_guns.story ? 0 : loadout::Picked(mission, stage, picked);
    g_picked = count > 0;
    if (!g_picked) {
        return;
    }
    g_issued = g_guns.start[0];
    g_guns.numStart = count;
    for (int i = 0; i < count; i++) {
        const int type = picked[i];
        g_guns.start[i] = type;
        const NativeBorrowedGun& donor = g_guns.donors[type];
        bool here = type >= newguns::kFirst || donor.mission == 0;  // (ours bring what they need)
        for (int u = 0; u < g_guns.numUnlocks; u++) {
            here = here || g_guns.unlocks[u] == type;
        }
        for (int b = 0; b < g_guns.numBorrowed; b++) {
            here = here || g_guns.borrowed[b].type == type;
        }
        if (!here && g_guns.numBorrowed < NATIVE_MAX_BORROWED) {
            g_guns.borrowed[g_guns.numBorrowed++] = donor;
        }
    }
}

void LevelStart(int mission, int stage, bool multiplayer) {
    g_on = !multiplayer;
    g_haveGuns = g_on && NativeGunsFor(mission, stage, &g_guns) != 0;
    if (!g_haveGuns) {
        return;
    }
    TakeLoadout(mission, stage);
    for (int i = 0; i < g_guns.numBorrowed; i++) {
        NativeImport im = {};
        im.kind = NATIVE_IMPORT_WEAPON;
        im.fromMission = g_guns.borrowed[i].mission;
        im.fromStage = g_guns.borrowed[i].stage;
        im.weaponType = g_guns.borrowed[i].type;
        im.crc = groundguns::PickupCrc(im.weaponType);
        im.player = 1;
        frontline::imports::AddImport(im);
    }
    for (int i = 0; i < g_guns.numLooks; i++) {
        const NativeBorrowedGun& gun = g_guns.looks[i];
        frontline::imports::DrawGunAs(groundguns::PickupCrc(gun.type), gun.mission, gun.stage);
    }
    groundguns::LevelStart();
    crates::LevelStart();
}

int PlayersGun(int type, int* rounds) {
    if (!g_haveGuns || type < 0 || type >= NATIVE_MAX_GUN_TYPES) {
        return -1;
    }
    const int gun = g_guns.enemyGuns[type];
    if (gun >= 0) {
        const int most = g_guns.rounds[gun];
        *rounds = most > 1 ? (int)MathFunRandomI64((most + 1) / 2, most) : 1;
    }
    return gun;
}

void Taken(CPlayerObject* player, int type) {
    if (g_on && IsGun(type) && Rounds(player, type) == 0) {
        player->m_weapons[type]->AddAmo(g_haveGuns && g_guns.rounds[type] > 0 ? g_guns.rounds[type] : 1);
        player->m_weapons[type]->DoneReloading();
    }
}

bool On() { return g_on; }

bool IsGun(int type) { return type >= 0 && !IsGrenade(type) && type != kPapers; }

bool Room(const CPlayerObject* player) {
    int guns = 0;
    for (int i = 0; i < CPlayerObject::NUM_WEAPONS; i++) {
        guns += IsGun(i) && player->m_weapons[i] != NULL && player->m_weapons[i]->m_selectable;
    }
    return guns < NATIVE_GUN_SLOTS;
}

bool KeepsCarried(int type) { return !g_on || !g_haveGuns || g_guns.story || !IsGun(type); }

void PlayerInit(CPlayerObject* player) {
    g_given = false;
    g_phase = NONE;
    g_wanted = -1;
    g_down = false;
    g_leaving = -1;
    groundguns::Reset();
    crates::Reset();
    if (!g_on || !g_haveGuns) {
        return;
    }
    for (int i = 0; i < g_guns.numLeast; i++) {
        const NativeGunRounds& least = g_guns.least[i];
        const int more = least.rounds - Rounds(player, least.type);
        if (more > 0 && WeaponAt(player, least.type) != NULL) {
            player->m_weapons[least.type]->AddAmo(more);
            Trace("%d more rounds for weapon %d", more, least.type);
        }
    }
}

void Update(CPlayerObject* player) {
    if (!g_on || player->m_pScriptObject == NULL) {
        return;
    }
    if (!g_given) {
        GiveStart(player);
    }
    // The carrot rifle, in a stage with its own start: once he has held a gun, if
    // there's room.
    if ((!g_haveGuns || g_guns.story) && Room(player)) {
        newguns::Update(player);
    }
    const bool was = g_down;
    g_down = ButtonDown(player);
    if (g_phase == NONE && g_down && !was && CanThrow(player) && !IsGrenade(player->m_curWeapon)) {
        if (const CWeapon* grenades = Grenades(player)) {
            const int type = grenades->m_weaponType;
            g_grenade = type;
            g_grenades = grenades->m_clipAmmo + grenades->m_reserveAmmo;
            g_back = player->m_curWeapon;
            g_held = 0.0f;
            g_released = false;
            Enter(ASK);
            AskSwitch(player, type);
        } else {
            Trace("no grenades");
        }
    }
    if (g_phase != NONE && player->m_dead) {
        g_phase = NONE;
        g_wanted = -1;
    }
    UpdateThrow(player, player->m_dt);
    if (g_leaving >= 0 && player->m_curWeapon != g_leaving) {
        PutDownLeaving(player);
    }
    groundguns::Update(player);
    if (g_haveGuns) {
        crates::Update(player);
    }
}

const char* Prompt() {
    bool looking;
    const char* crate = crates::Prompt(&looking);
    const char* gun = groundguns::Prompt();
    return crate != NULL && (looking || gun == NULL) ? crate : gun;
}

bool Use(CPlayerObject* player) {
    bool looking;
    const bool crate = crates::Prompt(&looking) != NULL && (looking || groundguns::Prompt() == NULL);
    return crate ? crates::Use(player) : groundguns::Use(player);
}

void Restored() { g_given = true; }

bool SkipChild(BSObject* parent) {
    if (!g_on || !g_haveGuns || g_guns.story || parent == NULL || parent->m_trigger == NULL) {
        return false;
    }
    const long record = parent->m_trigger - g_pTriggerObjects;
    for (int i = 0; i < g_guns.numSkipped; i++) {
        if (g_guns.skipped[i] == record) {
            // As a pickup does when it's taken: its parent goes idle.
            BSObjectTriggerEvent(parent, 0x73, NULL, NULL, false);
            // The Golden Lion's pistol starts the music.
            if (strcasecmp(RecordScript(parent, 0x4C), "SilencedPistolWeapon_2_2") == 0) {
                MUSIC_SendEvent(0);
            }
            Trace("start record %ld isn't made", record);
            return true;
        }
    }
    return false;
}

bool HidesFrom(const BSObject* pickup, const CPlayerObject* player, int type) {
    if (!g_on || pickup == NULL || pickup->m_trigger == NULL || pickup->m_trigger->m_data == NULL ||
        pickup->m_trigger->m_data->m_type != 4) {  // (a powerup)
        return false;
    }
    // (1_3's sniper case hands its gun over, room or not: MakeRoom.)
    if (strcasecmp(RecordScript(pickup, 0x40), "StartPowerupForceToPlayer") == 0) {
        return false;
    }
    if (!Refuses(player, type, !GivesGun(pickup))) {
        return false;
    }
    groundguns::Offer(pickup, type);
    return true;
}

bool Refuses(const CPlayerObject* player, int type, bool ammoOnly) {
    if (!g_on || !IsGun(type) || player->m_weapons[type] == NULL || player->m_weapons[type]->m_selectable) {
        return false;
    }
    if (!ammoOnly && Room(player)) {
        return false;
    }
    static int s_told = -1;  // (some ask every frame he stands there)
    if (s_told != type) {
        s_told = type;
        Trace("%s%s stays: %s", player->m_weapons[type]->m_name, ammoOnly ? " ammo" : "",
              ammoOnly ? "he doesn't carry one" : "no room");
    }
    return true;
}

void MakeRoom(CPlayerObject* player, int type) {
    if (!g_on || !IsGun(type) || player->m_weapons[type]->m_selectable) {
        return;
    }
    if (Room(player)) {
        Trace("takes %s", player->m_weapons[type]->m_name);
        return;
    }
    int gives = IsGun(player->m_curWeapon) ? player->m_curWeapon : g_back;
    for (int i = 0; i < CPlayerObject::NUM_WEAPONS && (!IsGun(gives) || player->m_weapons[gives] == NULL ||
                                                       !player->m_weapons[gives]->m_selectable); i++) {
        gives = i;
    }
    player->m_weapons[gives]->m_selectable = 0;
    if (g_leaving >= 0) {
        PutDownLeaving(player);
    }
    g_leaving = gives;
    Trace("%s makes room for %s", player->m_weapons[gives]->m_name, player->m_weapons[type]->m_name);
    if (g_phase == NONE && gives == player->m_curWeapon) {
        AskSwitch(player, type);
    } else {
        g_back = type;
    }
}

bool Switches(int type) { return !g_on || !IsGrenade(type); }

int Wanted(bool take) {
    const int type = g_on ? g_wanted : -1;
    if (take) {
        g_wanted = -1;
    }
    return type;
}

const CWeapon* Grenades(const CPlayerObject* player) {
    for (int type = kMarkII; g_on && type <= kStickGrenade; type++) {
        if (Rounds(player, type) > 0) {
            return WeaponAt(player, type);
        }
    }
    return NULL;
}

bool Throwing() { return g_on && g_phase != NONE; }

float Fire(CPlayerObject* player, float fire) {
    if (!Throwing()) {
        return fire;
    }
    const bool holding = (g_phase == DRAW || g_phase == HOLD) && !g_released && IsGrenade(player->m_curWeapon);
    return holding ? 1.0f : 0.0f;
}

float AnimSpeed(const CPlayerWeaponObject* weapon, int state) {
    if (!Throwing() || weapon->m_pWeapon == NULL) {
        return 1.0f;
    }
    const bool grenade = IsGrenade(weapon->m_pWeapon->m_weaponType);
    if (state == kDown) {
        return !grenade ? kLowerSpeed : g_phase == HOLD ? kPinSpeed : kAwaySpeed;
    }
    if (state == kFar || state == kNear) {
        return weapon->m_pWeapon->m_clipAmmo + weapon->m_pWeapon->m_reserveAmmo < g_grenades ? kAfterSpeed : 1.0f;
    }
    return state == kUp ? grenade ? kRaiseSpeed : kBackSpeed : 1.0f;
}

}  // namespace slots
