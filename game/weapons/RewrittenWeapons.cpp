// Rewritten's player guns (weapons/RewrittenWeapons.h): faster fire, semi-automatics
// that fire a shot a trigger pull, and the Full Auto Springfield (a setting,
// NativeFullAutoSpringfield). Single player only; multiplayer keeps the
// original guns.
//
// A shot's path: the fire button sends the Player script event 0x10 each
// frame it's held (CPlayerObject's firing). The script plays the firing
// animation, whose event 0x7D calls PlayerFireMyWeapon, which sets the
// weapon shooting (WEAPON_SHOOT_HOLD). CWeapon::Update fires whenever the
// refire wait is over, and sends 0x15, on which the script fires again if
// the button is still held. Releasing it sends 0x94 and stops the weapon.
//
// A semi-automatic's pull is cut short here: once the shot is fired, the
// held button reads as released (0x94, the weapon stopped) until it really
// is. The refire wait is all but gone, and a new pull during the firing
// animation (about half a second) gets the 0x15 that fires again, so pulls
// fire as fast as they come.
//
// The scoped rifles also get a crosshair here (weapons/RewrittenWeapons.h).
//
// Rewritten's magazines (GPM1, GPM3, GPM4) and the round in the chamber
// (GPM6) are here too: CWeapon fills clips to NativeClipSize, and reloads to
// NativeClipLimit.
//
// Slam fire (GPM7, NativeSlamFire): a Winchester 1897 held with the trigger
// down fires as its pump closes, with no trigger pull in between. Its firing
// animation (the shot, then the pump) plays kSlamFireSpeed times as fast, and
// its refire wait (kSlamFireWait) brings the next shot just as the pump ends.

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <strings.h>

#include "ai/enhanced/AIInternal.h"

#include "dolphin/os.h"
#include "ai/AIFilter.h"
#include "ai/AIObject.h"
#include "world/SceneNode.h"
#include "ai/SoldierObject.h"
#include "anim/Animated.h"
#include "anim/AnimState.h"
#include "anim/AnimChannel.h"
#include "anim/Skeleton.h"
#include "ui/ShellMenu.h"
#include "script/ScriptObject.h"
#include "script/ScriptTypes.h"
#include "player/PlayerObject.h"
#include "weapons/PlayerWeaponObject.h"
#include "render/Sprite.h"
#include "weapons/Weapon.h"
#include "frontline/hooks.h"
#include "weapons/NewGuns.h"
#include "weapons/RewrittenWeapons.h"
#include "weapons/Slots.h"
#include "world/Beach.h"

namespace {

// The player's guns, by weapon type (EWeaponTypes, as the pickup scripts
// give them; the same table in every level and difficulty).
enum {
    kColt45 = 6,
    kWaltherP38 = 7,
    kSilencedPistol = 8,
    kM1Garand = 14,
    kSpringfield = 15,
    kGewehr43 = 16,
    kThompson = 20,
    kMP40 = 21,
    kStG44 = 24,
    kBAR = 25,
    kShotgun = 29,
    kBazooka = 30,
    kPanzerschreck = 32,
    kMG42Mount = 27,  // the player's mounted MG42 (CPlayerObject::m_pMGGun)
    kNestMG42 = 26,   // a soldier's mounted MG42 (CSoldierObject::m_pMMGWeapon)
    kBrowning = 43,   // the player's .30 cal Browning mount, 1_1 (m_pMGGun2)
};

// The refire wait per shot, and the original's. It isn't the gap between
// shots: CWeapon::Update counts it down only on frames that don't fire, and
// the firing animation's rhythm adds to it, so measure (FRONTLINE_WEAPON_TRACE,
// FRONTLINE_RATE). Measured at 60 a second: the Thompson's 3 fires every 4
// frames (900 rpm); the MP40's 4, 5, 6 and 7 every 6, 6.9, 8.1 and 8.9 frames
// (600, 519, 446 and 403 rpm). The wait may be fractional.
struct Rate {
    int type;
    float frames;
    bool semi;  // a shot a trigger pull
};
const Rate kRates[] = {
    {kColt45, 2, true},          // 20
    {kWaltherP38, 2, true},      // 20
    {kSilencedPistol, 2, true},  // 40
    {kM1Garand, 2, true},        // 30
    {kGewehr43, 2, true},        // 40
    {kSpringfield, 60, false},   // 90, a bolt action
    {kThompson, 3, false},       // 4
    {kMP40, 6.5f, false},        // 5 (519 rpm); GPM1: 420 rpm, 100 slower, measured
    {kStG44, 6, false},          // 8
    {kBAR, 7, false},            // 9
    {kShotgun, 40, false},       // 55, a pump action
    {kBazooka, 140, false},      // 200
    {kPanzerschreck, 140, false},  // 200
    // GPM2: the Browning slower, 600 rpm (a mount has no firing animation,
    // so it fires every frames + 1 frames). The mounted MG42's is worked out
    // from the mount's own rate (MG42MountRate).
    {kMG42Mount, 3, false},      // 3 (900 rpm), or the mount's own
    {kBrowning, 5, false},       // 3 (900 rpm)
};

// Rewritten's clip sizes, by weapon type, whoever holds the gun.
struct Clip {
    int type;
    int size;
};
const Clip kClips[] = {
    {18, 30},              // the allies' Thompson: 30 (20)
    {kThompson, 30},       // 30 (20)
    {kSilencedPistol, 10}, // the High Standard HDM: 10 (7)
    {28, 5},               // the enemies' shotgun: 5 (8)
    {kShotgun, 5},         // the Winchester 1897: 5 (8)
};

// The player's closed-bolt guns, which chamber a round when reloaded with
// rounds left (GPM6). The Thompson, MP40 and BAR fire from an open bolt,
// and the M1 Garand's en-bloc clip can't be topped off.
const int kChambered[] = {kColt45, kWaltherP38, kSilencedPistol, kSpringfield, kGewehr43, kStG44, kShotgun};

// Rewritten's weapons in this game: single player only.
bool WeaponsOn() { return !g_bInMultiplayerMode; }

// FRONTLINE_WEAPON_TRACE=1: shots and reloads.
bool TraceOn() {
    static const bool on = [] {
        const char* v = std::getenv("FRONTLINE_WEAPON_TRACE");
        return v != NULL && std::atoi(v) != 0;
    }();
    return on;
}

float Seconds() { return (float)OSGetTime() / (float)OS_TIMER_CLOCK; }

// The Player script's state while a shot's firing animation plays (8, the
// same in every level; its subclasses run Player's code). It fires again on
// 0x15 if the button is held then, and otherwise waits out the animation.
const int kFiringState = 8;

// The Full Auto Springfield: about the BAR's rate.
const int kFullAutoSpringfield = 7;

// The shotgun's firing animation: the shot at 0, the pump sound at 28 ticks,
// the end at 44 (60 ticks a second). Held, the shotgun fires every 41
// frames (88 rpm): its 40-frame wait, then the 0x15 that restarts it.
const int kShotgunFiring = 8004;
const float kShotgunFiringTicks = 44.0f;

// GPM7, slam fire: the firing animation twice as fast, so the pump closes 22
// frames after the shot, and the next shot then (0x15 restarts the animation
// just before its end). A shot each 22 frames, about 160 rpm, measured.
const float kSlamFireSpeed = 2.0f;
const float kSlamFireWait = kShotgunFiringTicks / kSlamFireSpeed - 1.0f;

// The kind of gun it is, one of the above: ours (weapons/NewGuns.h) are the kind
// they act as.
int Kind(const CWeapon* weapon) { return newguns::ActsAs(weapon->m_weaponType); }

// The player's `weapon` in single player.
bool PlayersInRewritten(const CWeapon* weapon) {
    return !g_bInMultiplayerMode && weapon != NULL &&
           weapon->m_pHolder != NULL && weapon->m_pHolder->AsPlayerObject() != NULL;
}

// Rewritten's rate for the player's `weapon`, or null for its own.
const Rate* RateOf(const CWeapon* weapon) {
    if (!PlayersInRewritten(weapon)) {
        return NULL;
    }
    for (const Rate& r : kRates) {
        if (r.type == Kind(weapon)) {
            return &r;
        }
    }
    return NULL;
}

// The player's shotgun with slam fire on.
bool SlamFiring(const CWeapon* weapon) {
    return weapon != NULL && Kind(weapon) == kShotgun && NativeSlamFire() && PlayersInRewritten(weapon);
}

bool SemiAuto(const CWeapon* weapon) {
    const Rate* r = RateOf(weapon);
    return r != NULL && r->semi;
}

const CWeapon* HeldWeapon(const CPlayerObject* player) {
    if (player->m_onMG) {
        return player->m_pMGWeapon;
    }
    if (player->m_curWeapon >= 0) {
        return player->m_weapons[player->m_curWeapon]->m_pWeapon;
    }
    return NULL;
}

// A player's trigger: held since the last frame it was up, whether this pull
// has fired, and, for a pull let go before its shot (a quick click), how
// many frames it has been kept on since.
struct Trigger {
    const CPlayerObject* player;
    bool held;
    bool spent;
    float pull;
    int kept;
};

// How long a quick click is kept on for its shot: the shot comes the frame
// after the press, or later if the gun is still cycling.
const int kKeepPull = 12;
Trigger s_triggers[4];

Trigger* TriggerOf(const CPlayerObject* player) {
    Trigger* free = NULL;
    for (Trigger& t : s_triggers) {
        if (t.player == player) {
            return &t;
        }
        if (t.player == NULL && free == NULL) {
            free = &t;
        }
    }
    if (free == NULL) {
        free = &s_triggers[0];
    }
    *free = Trigger{player, false, false, 0.0f, 0};
    return free;
}

// The scoped rifles' crosshair: the other guns' sprite, built in place once
// a level (the reboot between levels clears it, as it does the mounted gun's).
const char kCrosshairFile[] = "crosshair1.gsh";
CSprite* s_rifleCrosshair;
alignas(CSprite) unsigned char s_rifleCrosshairMem[sizeof(CSprite)];

}  // namespace

// GPM2: the player's mounted MG42 fires kMG42Faster rpm faster than its
// original rate. The mount's own wait (the table's 3, or a mount's trigger
// byte 0x71 written into the table while it's manned: 2 on 4_2) fires every
// wait + 1 frames, at 59.94 frames a second (3: 900 rpm, 2: 1200 rpm).
const float kMG42Faster = 200.0f;  // rpm
const float kFramesPerMinute = 59.94f * 60.0f;

float MG42MountRate(int original) {
    float rpm = kFramesPerMinute / (float)(original + 1);
    float wait = kFramesPerMinute / (rpm + kMG42Faster) - 1.0f;
    return wait > 0.0f ? wait : 0.0f;
}

// FRONTLINE_RATE=<type>:<frames> (tuning): that player gun's refire wait.
bool RateOverride(const CWeapon* weapon, float* frames) {
    static int type = -1;
    static float value;
    static bool read;
    if (!read) {
        read = true;
        const char* v = std::getenv("FRONTLINE_RATE");
        if (v != NULL && std::strchr(v, ':') != NULL) {
            type = std::atoi(v);
            value = (float)std::atof(std::strchr(v, ':') + 1);
        }
    }
    if (type < 0 || weapon->m_weaponType != type || RateOf(weapon) == NULL) {
        return false;
    }
    *frames = value;
    return true;
}

float NativeRefireRate(const CWeapon* weapon) {
    float tuned;
    if (RateOverride(weapon, &tuned)) {
        return tuned;
    }
    // Full Auto Springfield is its own setting.
    if (weapon != NULL && Kind(weapon) == kSpringfield && weapon->m_weaponType != newguns::kKar98k &&
        NativeFullAutoSpringfield() &&
        PlayersInRewritten(weapon)) {
        return kFullAutoSpringfield;
    }
    if (SlamFiring(weapon)) {
        return kSlamFireWait;
    }
    const Rate* r = RateOf(weapon);
    if (r == NULL) {
        return weapon->m_pProperties->m_refireRate;
    }
    if (r->type == kMG42Mount) {
        return MG42MountRate(weapon->m_pProperties->m_refireRate);
    }
    return r->frames;
}

// GPM2's tank machine guns: GunVehicle (every tank script's base) fires its
// machine gun (HierObjectFire 4, thread 3, state 7) in bursts of 3-8, each
// next shot GetRandomInteger(1, 3) frames later (about 1800 rpm). Rewritten
// waits 3-5 frames (about 900 rpm, an MG34's). The same words in every tank
// stage (1_1, 2_1, 3_2, 3_3, 4_2).
// The layout tools/bsdis.py --check-sites reads (kGap: a GetRandomInteger).
enum { kGap };
struct ScriptSite {
    const char* cls;
    u8 thread;
    u16 word;
    u8 kind;
    s32 lo, hi;
    s32 add;  // added to the roll
};
const ScriptSite kScriptSites[] = {
    {"GunVehicle", 3, 0x0148, kGap, 1, 3, 2},  // the burst's first gap (state 7 entry)
    {"GunVehicle", 3, 0x0160, kGap, 1, 3, 2},  // each next gap (state 7 on 0xF1)
};

// GPM2's MG42 nests: a soldier on a mounted gun fires when its script says,
// on its firing animation's 0x7D: in bursts, 1, 4 and 8 frames apart in turn
// (about 800 rpm), 13 frames or more between bursts. Rewritten plays that
// animation kNestSpeed times faster while the soldier fires, so the bursts
// keep their rhythm, 200 rpm faster. The animation state is the one playing
// at the soldier's last shot.
// Measured on 5_3 (FRONTLINE_WEAPON_TRACE nest bullets, in bursts): original
// 801-804 rpm; 1.2: 990; 1.25: 1023-1039.
const float kNestSpeed = 1.215f;  // about 1000 rpm (800 + 200)
const float kFiringHold = 1.0f;   // s after a shot that the soldier counts as firing

struct Nest {
    CSoldierObject* soldier;
    int state;     // the firing animation's state
    float last;    // s, the last shot
};
Nest s_nests[16];
int s_numNests;  // entries used

float NestSpeed() {
    static const float speed = [] {
        const char* v = std::getenv("FRONTLINE_NEST_RATE");
        return v != NULL && std::atof(v) >= 1.0f ? (float)std::atof(v) : kNestSpeed;
    }();
    return speed;
}

Nest* NestOf(const CSoldierObject* soldier, bool make) {
    Nest* oldest = NULL;
    for (int i = 0; i < 16; i++) {
        Nest& n = s_nests[i];
        if (n.soldier == soldier && soldier != NULL) {
            return &n;
        }
        if (oldest == NULL || n.last < oldest->last) {
            oldest = &n;
        }
    }
    if (!make) {
        return NULL;
    }
    *oldest = Nest();
    oldest->soldier = (CSoldierObject*)soldier;
    if (s_numNests < 16) {
        s_numNests++;
    }
    return oldest;
}

int NativeWeaponScriptRandom(int lo, int hi, int value) {
    if (!WeaponsOn()) {
        return value;
    }
    const char* cls;
    int thread;
    int word;
    if (!nai::CallSite(&cls, &thread, &word)) {
        return value;
    }
    for (const ScriptSite& s : kScriptSites) {
        if (s.thread == thread && s.word == word && s.lo == lo && s.hi == hi && strcasecmp(s.cls, cls) == 0) {
            if (TraceOn()) {
                std::fprintf(stderr, "[weapons] %.2f tank MG gap %d -> %d frames\n", Seconds(), value, value + s.add);
            }
            return value + s.add;
        }
    }
    return value;
}

int NativeClipSize(const CWeapon* weapon) {
    if (WeaponsOn()) {
        for (const Clip& c : kClips) {
            if (c.type == Kind(weapon)) {
                return c.size;
            }
        }
    }
    return weapon->m_pProperties->m_clipSize;
}

int NativeClipLimit(const CWeapon* weapon) {
    int size = NativeClipSize(weapon);
    if (weapon->m_clipAmmo <= 0 || !WeaponsOn() || !PlayersInRewritten(weapon)) {
        return size;
    }
    for (int type : kChambered) {
        if (type == Kind(weapon)) {
            return size + 1;
        }
    }
    return size;
}

void NativeWeaponReloaded(const CWeapon* weapon) {
    if (TraceOn() && PlayersInRewritten(weapon)) {
        std::fprintf(stderr, "[weapons] %.2f reloaded type %d: clip %d (size %d), reserve %d\n", Seconds(),
                     weapon->m_weaponType, weapon->m_clipAmmo, NativeClipSize(weapon), weapon->m_reserveAmmo);
    }
}

void NativeWeaponFired(const CWeapon* weapon) {
    if (weapon->m_weaponType == kNestMG42) {
        beach::GunnerFired(weapon->m_pHolder);
    }
    if (TraceOn() && weapon->m_weaponType == kNestMG42) {
        std::fprintf(stderr, "[weapons] %.3f nest bullet %p\n", Seconds(), (void*)weapon->m_pHolder);
    }
    if (TraceOn() && weapon->m_pHolder != NULL && weapon->m_pHolder->AsPlayerObject() != NULL) {
        std::fprintf(stderr, "[weapons] %.3f shot type %d: clip %d, next in %.1f frames, flash %.3f\n", Seconds(),
                     weapon->m_weaponType, weapon->m_clipAmmo, NativeRefireRate(weapon), weapon->m_shot);
    }
    if (SemiAuto(weapon)) {
        TriggerOf(weapon->m_pHolder->AsPlayerObject())->spent = true;
    }
}

float NativeTriggerInput(const CPlayerObject* player, float fire) {
    Trigger* t = TriggerOf(player);
    bool semi = SemiAuto(HeldWeapon(player));
    if (fire != 0.0f && !t->held) {
        t->spent = false;
        t->pull = fire;
        t->kept = 0;
        // A pull during the last shot's firing animation fires now, as the
        // script would on 0x15 with the button held through it.
        BSObject* script = player->m_pScriptObject;
        if (semi && script != NULL && script->m_threads[0].m_state == kFiringState) {
            BSObjectTriggerEvent(script, 0x10, ADDR_TO_PTR(void, *(u32*)&fire), NULL, true);
            BSObjectTriggerEvent(script, 0x15, NULL, NULL, true);
        }
    }
    t->held = fire != 0.0f;
    if (!semi || fire != 0.0f) {
        return semi && t->spent ? 0.0f : fire;
    }
    // Let go: a pull that hasn't fired yet stays on until it does.
    if (!t->spent && t->pull != 0.0f && t->kept < kKeepPull) {
        t->kept++;
        return t->pull;
    }
    t->pull = 0.0f;
    return 0.0f;
}

void NativeLoadRifleCrosshair(void) {
    if (s_rifleCrosshair != NULL) {
        return;
    }
    s_rifleCrosshair =
        ::new (s_rifleCrosshairMem) CSprite(kCrosshairFile, (CSprite::ESpriteLoadType)1, (ERenderPriority)0xA);
}

CSprite* NativeRifleCrosshair(const CWeapon* weapon) {
    if (weapon == NULL ||
        (Kind(weapon) != kSpringfield && Kind(weapon) != kGewehr43)) {
        return NULL;
    }
    return s_rifleCrosshair;
}

void NativeMMGFired(CSoldierObject* soldier, const CVector3&, CStaticObject*) {
    Nest* n = NestOf(soldier, true);
    float now = Seconds();
    n->last = now;
    n->state = AnimStGetCurrentState(soldier->m_anim.m_stateInfo);
    if (TraceOn()) {
        std::fprintf(stderr, "[weapons] %.3f nest %p shot, state %d\n", now, (void*)soldier, n->state);
    }
}

// FRONTLINE_RELOAD_SPEED=<x> (development, for picking GPM5's cuts): the
// player's gun plays its reload x times as fast (0.1: ten times slower, so a
// dump each second lands every 6 ticks).
float ReloadSpeed() {
    static const float speed = [] {
        const char* v = std::getenv("FRONTLINE_RELOAD_SPEED");
        return v != NULL && std::atof(v) > 0.0f ? (float)std::atof(v) : 1.0f;
    }();
    return speed;
}

const int kReloadState = 8002;  // every player gun's reload animation

float NativeAnimChannelSpeed(void* animated, int state) {
    if (slots::Throwing()) {
        CAnimObject* owner = ((CAnimated*)animated)->m_pOwner;
        if (const CPlayerWeaponObject* weapon = owner != NULL ? owner->AsPlayerWeaponObject() : NULL) {
            return slots::AnimSpeed(weapon, state);
        }
    }
    if (state == kReloadState && ReloadSpeed() != 1.0f) {
        CAnimObject* owner = ((CAnimated*)animated)->m_pOwner;
        if (owner != NULL && owner->AsPlayerWeaponObject() != NULL) {
            return ReloadSpeed();
        }
    }
    // GPM7: the slam-firing shotgun's shot and pump.
    if (state == kShotgunFiring && NativeSlamFire()) {
        CAnimObject* owner = ((CAnimated*)animated)->m_pOwner;
        CPlayerWeaponObject* weapon = owner != NULL ? owner->AsPlayerWeaponObject() : NULL;
        if (weapon != NULL && SlamFiring(weapon->m_pWeapon)) {
            return kSlamFireSpeed;
        }
    }
    if (s_numNests == 0 || !WeaponsOn()) {
        return 1.0f;
    }
    CAnimObject* owner = ((CAnimated*)animated)->m_pOwner;
    CSoldierObject* soldier = owner != NULL ? owner->AsSoldierObject() : NULL;
    if (soldier == NULL) {
        return 1.0f;
    }
    Nest* n = NestOf(soldier, false);
    if (n == NULL || n->state != state || Seconds() - n->last > kFiringHold || soldier->m_fading) {
        return 1.0f;
    }
    return NestSpeed();
}

// GPM3, GPM4: the renamed guns. The names show in the message tables
// (game/ui/Prompts.cpp: "Silenced Pistol Found", the stats screens) and on
// the HUD as the player switches guns (the levelfile.lfc name).
namespace {
struct Rename {
    const char* from;
    const char* to;
    const char* unless;  // a longer name that keeps `from` (the ammo)
};
const Rename kRenames[] = {
    {"Silenced Pistol", "High Standard HDM", NULL},
    {"Shotgun", "Winchester 1897", "Shotgun Shells"},
};
}  // namespace

int NativeWeaponRename(const char* text, char* out, int size) {
    int changed = 0;
    int o = 0;
    for (const char* at = text; *at != 0;) {
        const Rename* hit = NULL;
        for (const Rename& r : kRenames) {
            size_t n = std::strlen(r.from);
            if (std::strncmp(at, r.from, n) == 0 &&
                (r.unless == NULL || std::strncmp(at, r.unless, std::strlen(r.unless)) != 0)) {
                hit = &r;
                break;
            }
        }
        if (hit != NULL) {
            for (const char* t = hit->to; *t != 0 && o < size - 1; t++) {
                out[o++] = *t;
            }
            at += std::strlen(hit->from);
            changed = 1;
        } else {
            if (o < size - 1) {
                out[o++] = *at;
            }
            at++;
        }
    }
    out[o] = 0;
    return changed;
}

int NativeWeaponNamesOn(void) { return WeaponsOn() ? 1 : 0; }

const char* NativeWeaponName(const CPlayerWeaponObject* weapon) {
    static char renamed[64];
    static char slam[80];
    if (!WeaponsOn() || !NativeWeaponRename(weapon->m_name, renamed, sizeof(renamed))) {
        return weapon->m_name;
    }
    // GPM7: the shotgun's name says when it slam-fires.
    if (SlamFiring(weapon->m_pWeapon)) {
        std::snprintf(slam, sizeof(slam), "%s (Slam Fire)", renamed);
        return slam;
    }
    return renamed;
}

int NativeWeaponNameChanged(const CPlayerObject* player) {
    static int last = -1;  // the game image starts over each stage
    int now = NativeSlamFire();
    bool changed = last >= 0 && now != last;
    last = now;
    if (changed && TraceOn()) {
        std::fprintf(stderr, "[weapons] %.3f slam fire %s\n", Seconds(), now ? "on" : "off");
    }
    const CWeapon* held = changed && player != NULL ? HeldWeapon(player) : NULL;
    return held != NULL && Kind(held) == kShotgun && PlayersInRewritten(held) ? 1 : 0;
}

// GPM4: the shotgun's hammer (joint Hammer_01, its x angle in 1/65536 turns).
// The animations have it cocked back about 36 degrees in the idle (8005,
// wobbling 28-36), down at 0 in the walks (8003, 8006) and the draw (8000),
// so it flipped up and down as the player walked. In the firing animation
// (8004) it falls at the shot and stays down through the pump.
namespace {
const int kHammerCocked = 6478;  // the idle's furthest back
const float kPumpTicks = 28.0f;  // into 8004, the pump cocks it again
int s_hammerJoint = -2;          // Hammer_01's index, looked up once a stage
}  // namespace

void NativeWeaponPose(CPlayerWeaponObject* weapon) {
    CWeapon* gun = weapon->m_pWeapon;
    CharSkel_t* skel = weapon->m_anim.m_pSkel;
    if (gun == NULL || Kind(gun) != kShotgun || skel == NULL || !WeaponsOn()) {
        return;
    }
    if (s_hammerJoint == -2) {
        s_hammerJoint = CharSkelGetJointByName(skel, (char*)"Hammer_01");
    }
    if (s_hammerJoint < 0 || s_hammerJoint >= (int)weapon->m_anim.m_frame.numJoints) {
        return;
    }
    s16* x = &weapon->m_anim.m_frame.jointData[s_hammerJoint * 3];
    // Firing, before the pump: the animation's own fall.
    for (int i = 0; i < weapon->m_anim.m_hdr.numChannels; i++) {
        const AnimChannel_t& c = weapon->m_anim.m_channels[i];
        if (c.status == ANIMCHAN_RUNNING && (c.state & 0x7FFF) == kShotgunFiring && c.seq.position < kPumpTicks) {
            return;
        }
    }
    *x = gun->m_clipAmmo > 0 ? kHammerCocked : 0;
    if (weapon->m_anim.m_pBaseFrame != &weapon->m_anim.m_frame && weapon->m_anim.m_pBaseFrame != NULL) {
        weapon->m_anim.m_pBaseFrame->jointData[s_hammerJoint * 3] = *x;
    }
}

// GPM4: the shotgun at range. Its 12 pellets spread up to 0.1309 rad (7.5
// degrees), so past a few metres most missed; damage per pellet doesn't fall
// off with distance in this game. Rewritten halves the spread (most pellets
// land on a man at about 10 m) and raises each pellet's damage.
namespace {
const float kShotgunSpread = 0.065f;   // rad (0.1309)
const int kShotgunPellet = 17;         // the player's shotgun's bullet type
const float kPelletDamage = 1.5f;      // times the table's (4/3/2 by difficulty)
}  // namespace

float NativeWeaponSpread(const CWeapon* weapon, float spread) {
    if (Kind(weapon) == kShotgun && spread > kShotgunSpread && WeaponsOn() && PlayersInRewritten(weapon)) {
        return kShotgunSpread;
    }
    return spread;
}

float NativeBulletDamage(int bulletType, float damage) {
    if (bulletType != kShotgunPellet || !WeaponsOn()) {
        return damage;
    }
    if (TraceOn()) {
        std::fprintf(stderr, "[weapons] %.3f pellet hit: %.1f -> %.1f\n", Seconds(), damage, damage * kPelletDamage);
    }
    return damage * kPelletDamage;
}

// GPM5, partial reloads. Every gun has one reload animation (8002), the same
// whether the gun is empty or not; its events are reload sounds (0xC806) and,
// near its end, the finish (0xC900: event 0x1A, the refill). With rounds
// still in the gun, Rewritten passes the gun's bolt or slide step quickly and
// silently (AnimSeqSkip: its events don't happen). Each segment ends before
// the finish. Ticks are the animation's, 60 a second.
//
// The Thompson never cocks: it fires from an open bolt, and an empty magazine holds
// the bolt back, so a new one is all it needs.
namespace {
struct TacticalReload {
    int type;
    float from, to;  // ticks
    float speed;     // how fast the segment passes (0: at once)
    bool empty;      // cut after an empty magazine too: the bolt is still back
};
// Picked from slowed-down frame dumps (FRONTLINE_RELOAD_SPEED=0.1): every
// magazine gun seats its new magazine, then dips while a hand works the bolt
// or slide (the third reload sound), then rises to the ready pose. The cut
// starts as the gun dips and ends just before the finish (in brackets).
// The M1 Garand (en bloc) and the Springfield (stripper clip and bolt) keep
// their whole reload.
const float kSkipSpeed = 8.0f;  // the dip passes 8 times as fast
const TacticalReload kTacticalReloads[] = {
    {kColt45, 99.0f, 152.0f, kSkipSpeed},         // slide release at 104 (156)
    {kWaltherP38, 75.0f, 140.0f, kSkipSpeed},     // slide release at 96 (144)
    {kSilencedPistol, 88.0f, 152.0f, kSkipSpeed}, // slide at 104 (156)
    {kGewehr43, 101.0f, 192.0f, kSkipSpeed},      // bolt at 112 (196)
    {kThompson, 158.0f, 222.0f, kSkipSpeed, true},  // cocking handle at 172 (228)
    {kMP40, 158.0f, 222.0f, kSkipSpeed},          // bolt at 172 (227)
    {kStG44, 113.0f, 204.0f, kSkipSpeed},         // cocking handle at 127 (208)
    {kBAR, 158.0f, 228.0f, kSkipSpeed},           // charging handle at 176 (232)
    // The shotgun: event A7 (at 56) marks the gun to be pumped when it's next
    // drawn (the Player script's global 15; state 12 plays 8017, not 8001).
    // Chambered, it doesn't need it: pass it.
    {kShotgun, 55.0f, 57.5f, 0.0f},
};

const TacticalReload* TacticalOf(const CPlayerWeaponObject* weapon) {
    for (const TacticalReload& t : kTacticalReloads) {
        if (t.type == Kind(weapon->m_pWeapon)) {
            return &t;
        }
    }
    return NULL;
}

float s_tracedReload = -1.0f;  // the last reload position traced
}  // namespace

float NativeAnimChannelSkip(void* animated, AnimChannel_t* chan, float* grow) {
    if ((chan->state & 0x7FFF) != kReloadState) {
        return 0.0f;
    }
    CAnimObject* owner = ((CAnimated*)animated)->m_pOwner;
    CPlayerWeaponObject* weapon = owner != NULL ? owner->AsPlayerWeaponObject() : NULL;
    if (weapon == NULL || weapon->m_pWeapon == NULL) {
        return 0.0f;
    }
    float pos = chan->seq.position;
    if (TraceOn()) {
        if (pos < s_tracedReload) {
            s_tracedReload = -1.0f;  // a new reload
        }
        if (pos - s_tracedReload >= 6.0f || s_tracedReload < 0.0f) {
            s_tracedReload = pos;
            std::fprintf(stderr, "[weapons] %.3f reload type %d at %.1f ticks, clip %d\n", Seconds(),
                         weapon->m_pWeapon->m_weaponType, pos, weapon->m_pWeapon->m_clipAmmo);
        }
    }
    const TacticalReload* t = TacticalOf(weapon);
    if (t == NULL || (weapon->m_pWeapon->m_clipAmmo <= 0 && !t->empty) || !WeaponsOn() || pos + *grow <= t->from ||
        pos >= t->to) {
        return 0.0f;
    }
    // Up to the segment normally (the skip happens next frame), then through
    // it at its speed, silently.
    if (pos < t->from) {
        *grow = t->from - pos;
        return 0.0f;
    }
    float left = t->to - pos;
    float ticks = t->speed > 0.0f ? *grow * t->speed : left;
    if (ticks >= left) {
        float used = t->speed > 0.0f ? left / t->speed : 0.0f;
        *grow = *grow - used > 0.0f ? *grow - used : 0.0f;
        return left;
    }
    *grow = 0.0f;
    return ticks;
}
