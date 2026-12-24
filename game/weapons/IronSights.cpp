// Rewritten's iron sights (weapons/IronSights.h): aiming raises the gun to
// the eye and looks down its sights. Plan and status:
// docs/port/iron-sights-plan.md.
//
// Each gun has a rear and a front sight point in its "Weapon" joint's space
// (the joint the skeleton's "Fire" attach point hangs from), picked from
// tools/viewmodel.py's pictures. Every frame those points are taken through
// the gun's bones and its resource placement into the eye's space, and
// sight_math.h's SolveAlignment gives the correction that lines them up on
// the eye's axis. The correction follows the gun's pose with a short lag,
// so the firing animation's kick still shows before the sights settle, and
// is blended in by the raise. The scoped rifles rise the same way, and their
// original overlay waits until they're up (NativeSightOverlay). The Bazooka
// keeps the original's instant overlay.

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "dolphin/os.h"
#include "core/Main.h"
#include "ui/ShellMenu.h"
#include "math/Matrix.h"
#include "player/PlayerObject.h"
#include "world/Scene.h"
#include "weapons/PlayerWeaponObject.h"
#include "anim/Skeleton.h"
#include "weapons/Weapon.h"
#include "frontline/editor.h"
#include "frontline/hooks.h"
#include "weapons/IronSights.h"
#include "weapons/NewGuns.h"
#include "weapons/SightMath.h"

// Where each gun's sights landed on screen when last drawn, by its State's
// place: for the level editor and FRONTLINE_SIGHT_CHECK. Drawing writes only
// this (and it's kept apart, for tools/drawcheck.py to tell).
struct NativeSightsDrawn {
    int checkFrames;
    bool drawn;  // the screen positions are this frame's
    float rearNdc[2], frontNdc[2];
};
NativeSightsDrawn g_nativeSightsDrawn[16];

namespace {

// The player's guns, by weapon type (as in weapons.cpp).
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
};

enum Mode {
    kIronSight,        // aims down its sights
    kRaiseThenOverlay,  // rises to the eye, then the original overlay
    kFallback,          // keeps the original zoom
};

// A gun's sights, in its joint's space (metres).
struct Sights {
    int type;
    const char* joint;
    sight::Vec3 rear;   // on the sight line, at the rear sight
    sight::Vec3 front;  // on the sight line, at the front sight's tip
    sight::Vec3 up;     // the gun's up
    float relief;       // the eye's distance behind the rear sight
    float raiseTime;    // seconds from the hip to the sights
    float lag;          // seconds the correction takes to follow the pose
    float animDamp;     // 0..1: how much of the animation's own motion is held still
    float nearClip;     // metres: the near clip while raised (0: the original's)
    Mode mode;
};

// The sight points were measured on each gun's outline as the eye sees it
// (tools/viewmodel.py views and sight; docs/port/phase2-status.md, "Iron
// sights"): a rear aperture's centre (the M1's solid disk, whose "hole" is
// texture), a rear notch's middle at its shoulders (the MP-40 and the
// pistols), or else the top of the rear sight, 0.5 mm higher so the
// front sight's tip shows above it; and a front post's tip (inside the
// MP-40's and StG 44's hoods), or the gap between the M1's front wings (it
// has no blade). The B.A.R.'s rear aperture isn't modelled: its point is
// between its ears, at their average height. The pistols' rear sights (and
// the Colt's front) are on their slides, joint Bolt_02, measured with the
// slide where the game holds it (FRONTLINE_SIGHT_JOINTS=1, viewmodel.py
// --attach) and given in the frame's joint, so slide recoil doesn't move
// the aim.
// Rifles' barrels run along +y with +z up; the pistols' along +z with -y up.
// A gun not listed keeps the original zoom.
const sight::Vec3 kRifleUp = {0, 0, 1};
const sight::Vec3 kPistolUp = {0, -1, 0};
const sight::Vec3 kBazookaUp = {0, 0, -1};
const Sights kSights[] = {
    // Pistols: held out, quick to raise.
    {kColt45, "Weapon_01", {-0.0206f, -0.0859f, 0.0911f}, {-0.0241f, -0.0848f, 0.2471f}, kPistolUp, 0.30f, 0.15f,
     0.07f, 0.5f, 0.0f, kIronSight},
    // The P38's arm reaches back past the eye: held farther out, its sleeve
    // shows, and clipping it hollows the hand. Held close it shows neither;
    // a light clip covers other stages.
    {kWaltherP38, "Weapon_01", {-0.0155f, -0.0926f, 0.0756f}, {-0.0190f, -0.0892f, 0.2707f}, kPistolUp, 0.20f,
     0.15f, 0.07f, 0.5f, 0.08f, kIronSight},
    {kSilencedPistol, "Weapon_01", {-0.0122f, -0.0982f, 0.0670f}, {-0.0148f, -0.0917f, 0.2970f}, kPistolUp, 0.23f,
     0.15f, 0.07f, 0.5f, 0.0f, kIronSight},
    // Long guns: shouldered, the rear sight a hand or so from the eye.
    {kM1Garand, "Weapon", {0.0087f, -0.0386f, 0.0570f}, {0.0040f, 0.6716f, 0.0524f}, kRifleUp, 0.26f, 0.22f, 0.09f,
     0.6f, 0.0f, kIronSight},
    {kThompson, "Weapon", {-0.0002f, 0.0554f, 0.0609f}, {-0.0005f, 0.5826f, 0.0473f}, kRifleUp, 0.18f, 0.20f, 0.09f,
     0.6f, 0.0f, kIronSight},
    {kMP40, "Weapon", {-0.0010f, 0.3158f, 0.0724f}, {-0.0005f, 0.7183f, 0.0654f}, kRifleUp, 0.18f, 0.20f, 0.09f,
     0.6f, 0.0f, kIronSight},
    {kStG44, "Weapon", {-0.0048f, 0.3391f, 0.0898f}, {-0.0048f, 0.7554f, 0.0857f}, kRifleUp, 0.20f, 0.22f, 0.09f,
     0.6f, 0.0f, kIronSight},
    {kShotgun, "Weapon", {-0.0020f, 0.1210f, 0.0486f}, {-0.0055f, 0.5869f, 0.0401f}, kRifleUp, 0.26f, 0.22f, 0.09f,
     0.6f, 0.0f, kIronSight},
    {kBAR, "Weapon", {0.0021f, 0.0447f, 0.0696f}, {0.0019f, 0.8414f, 0.0766f}, kRifleUp, 0.20f, 0.28f, 0.09f, 0.6f,
     0.0f, kIronSight},
    // Ours, the enemies' model, with sights of our own (tools/kar98k_sights.py).
    {newguns::kKar98k, "Weapon", {0.0000f, 0.2780f, 0.0676f}, {0.0000f, 0.6800f, 0.0702f}, kRifleUp, 0.24f, 0.22f,
     0.09f, 0.6f, 0.0f, kIronSight},
    // The scoped rifles rise, then show their overlay. A scope's points are its tube's axis at the eyepiece and the objective
    // (the G43's scope is mounted 1.8 cm right of the bore). The Bazooka's
    // tube is on joint Weapon_02, slanted in its space, and held with its
    // flared end back over the shoulder and its grip down (-z). Its model
    // has no sight to look through (the overlay draws one): the eye goes
    // 10 cm left of the tube's axis, a little above it, as a shoulder-fired
    // tube is aimed. The user preferred the original's instant overlay for
    // it (2026-12-13), so it keeps the original's; the points stay for
    // trying the raise again (the editor's Viewmodel panel can switch it).
    {kSpringfield, "Weapon", {0.0016f, -0.0650f, 0.0734f}, {-0.0005f, 0.2030f, 0.0740f}, kRifleUp, 0.20f, 0.25f,
     0.09f, 0.6f, 0.0f, kRaiseThenOverlay},
    {kGewehr43, "Weapon", {0.0182f, -0.0070f, 0.1102f}, {0.0182f, 0.1650f, 0.1102f}, kRifleUp, 0.20f, 0.25f, 0.09f,
     0.6f, 0.0f, kRaiseThenOverlay},
    {kBazooka, "Weapon_02", {-0.1183f, 0.1552f, -0.0932f}, {-0.0291f, -0.1831f, -0.0824f}, kBazookaUp, 0.25f,
     0.30f, 0.09f, 0.6f, 0.0f, kFallback},
};

// Entries the editor's Viewmodel panel sent, which win over the table. The
// game image's data starts over with each stage (the reboot), so the panel
// sends them again.
struct Override {
    bool used;
    Sights sights;
    char joint[16];
};
Override g_overrides[8];

const Sights* FindSights(int type) {
    for (const Override& o : g_overrides) {
        if (o.used && o.sights.type == type) {
            return &o.sights;
        }
    }
    for (const Sights& s : kSights) {
        if (s.type == type) {
            return &s;
        }
    }
    const int as = newguns::ActsAs(type);
    return as != type ? FindSights(as) : nullptr;
}

bool EnvOn(const char* name) {
    const char* value = std::getenv(name);
    return value != nullptr && std::atoi(value) != 0;
}

// Lowering is quicker than raising.
const float kLowerSpeed = 1.25f;

// Breathing while raised: the gun turns a little about its rear sight, so
// the front sight drifts in the rear sight (radians; periods in seconds).
const float kBreathPitch = 0.0015f;
const float kBreathYaw = 0.0010f;
const float kBreathPeriod = 3.6f;

// FRONTLINE_SIGHT_RELIEF=<metres>: every gun's eye relief, for tuning
// headless; 0 when unset.
float ReliefOverride() {
    static const float relief = [] {
        const char* value = std::getenv("FRONTLINE_SIGHT_RELIEF");
        return value != nullptr ? (float)std::atof(value) : 0.0f;
    }();
    return relief;
}

// FRONTLINE_SIGHT_NEAR=<metres>: every gun's near clip while raised (0: the
// original's); -1 when unset.
float NearOverride() {
    static const float value = [] {
        const char* text = std::getenv("FRONTLINE_SIGHT_NEAR");
        return text != nullptr ? (float)std::atof(text) : -1.0f;
    }();
    return value;
}

// FRONTLINE_SIGHT_LAG=<seconds>: every gun's follow lag; -1 when unset. 0
// locks the sights on the eye's axis (no lag, damping or breathing), for
// checking the alignment itself.
float LagOverride() {
    static const float lag = [] {
        const char* value = std::getenv("FRONTLINE_SIGHT_LAG");
        return value != nullptr ? (float)std::atof(value) : -1.0f;
    }();
    return lag;
}

// Seconds on the clock FRONTLINE_INPUT scripts and the frame dumps run by.
float ClockSeconds() { return (float)__OSGetSystemTime() / (float)OS_TIMER_CLOCK; }

// FRONTLINE_SIGHT_CHECK=<n>: logs every n frames while raised (1: once a
// second, as before).
int CheckEvery() {
    static const int n = [] {
        const char* value = std::getenv("FRONTLINE_SIGHT_CHECK");
        int k = value != nullptr ? std::atoi(value) : 0;
        return k > 1 ? k : 60;
    }();
    return n;
}

bool Checking() {
    static const bool on = EnvOn("FRONTLINE_SIGHT_CHECK");
    return on;
}

// What a gun object needs from frame to frame. Single player has one
// player with a few guns.
struct State {
    const CPlayerWeaponObject* weapon;
    float raise;          // 0 at the hip, 1 on the sights
    float time;           // seconds raised (for breathing)
    float pendingStep;    // seconds since the correction last followed
    bool haveCorrection;
    sight::Rigid correction;  // the lagged one
    sight::Mat4 applied;      // the last `local` with the correction in
};

State g_states[16];

State* FindState(const CPlayerWeaponObject* weapon, bool create) {
    State* free = nullptr;
    for (State& s : g_states) {
        if (s.weapon == weapon) {
            return &s;
        }
        if (s.weapon == nullptr && free == nullptr) {
            free = &s;
        }
    }
    if (!create) {
        return nullptr;
    }
    if (free == nullptr) {
        free = &g_states[0];
    }
    std::memset(free, 0, sizeof(*free));
    free->weapon = weapon;
    g_nativeSightsDrawn[free - g_states] = NativeSightsDrawn();
    return free;
}

// The gun's sights when iron sights act for it: Rewritten's setting on,
// single player, an entry that isn't the original zoom, and the gun aiming
// as the entry expects: an iron sight zooming as the original's mode 2
// does, an overlay gun with a scope (mode 3) or an overlay sprite (the
// Bazooka). The scope cheat (every gun a scope) keeps the original's.
const Sights* ActiveSights(const CPlayerWeaponObject* weapon) {
    if (weapon == nullptr || g_bInMultiplayerMode || weapon->m_pWeapon == nullptr ||
        g_cheats.field_0x2) {
        return nullptr;
    }
    const Sights* s = FindSights(weapon->m_pWeapon->m_weaponType);
    if (s == nullptr) {
        return nullptr;
    }
    switch (s->mode) {
    case kIronSight:
        return weapon->m_hideMode == 2 ? s : nullptr;
    case kRaiseThenOverlay:
        return weapon->m_hideMode == 3 || (weapon->m_hideMode == 2 && weapon->m_pSprite0 != NULL) ? s : nullptr;
    default:
        return nullptr;
    }
}

bool Overlaid(const Sights* s) { return s != nullptr && s->mode == kRaiseThenOverlay; }

int FindJoint(const CPlayerWeaponObject* weapon, const char* name) {
    CharSkel_t* skel = weapon->m_anim.m_pSkel;
    if (skel == nullptr) {
        return -1;
    }
    for (int i = 0; i < skel->numJoints; i++) {
        if (std::strncmp(skel->joints[i].name, name, sizeof(skel->joints[i].name)) == 0) {
            return i;
        }
    }
    return -1;
}

sight::Mat4 ToMat4(const CMatrix& m) {
    sight::Mat4 r;
    std::memcpy(r.m, m.m, sizeof(r.m));
    return r;
}

// The sights in the eye's space, with the gun placed by `local`.
bool SightsInEye(const CPlayerWeaponObject* weapon, const Sights& s, const sight::Mat4& local, sight::Vec3* rear,
                 sight::Vec3* front, sight::Vec3* up) {
    int joint = FindJoint(weapon, s.joint);
    if (joint < 0) {
        return false;
    }
    sight::Mat4 toEye = sight::Multiply(ToMat4(weapon->m_bones[joint]), local);
    *rear = sight::TransformPoint(toEye, s.rear);
    *front = sight::TransformPoint(toEye, s.front);
    *up = sight::TransformVector(toEye, s.up);
    return true;
}

// FRONTLINE_SIGHT_JOINTS=1 (development): once for each gun, logs every
// joint's pose relative to the joint its sights are measured in, as the game
// holds the gun raised (a second after it's fully up), for tools/viewmodel.py's --attach (a pistol's sights are on
// its slide, posed apart from the frame).
void DumpJoints(const CPlayerWeaponObject* weapon, const char* sightJoint, float raise) {
    static const bool on = EnvOn("FRONTLINE_SIGHT_JOINTS");
    static int dumped[64];
    int type = weapon->m_pWeapon->m_weaponType;
    CharSkel_t* skel = weapon->m_anim.m_pSkel;
    if (!on || type < 0 || type >= 64 || skel == nullptr) {
        return;
    }
    int base = -1;
    for (int i = 0; i < skel->numJoints; i++) {
        if (std::strncmp(skel->joints[i].name, sightJoint, sizeof(skel->joints[i].name)) == 0) {
            base = i;
        }
    }
    // Once a second after the gun is fully raised, so the pose is the aimed one.
    if (base < 0 || raise < 1.0f || dumped[type] > 60 || ++dumped[type] < 60) {
        return;
    }
    dumped[type] = 61;
    sight::Mat4 toBase = sight::InverseRigid(ToMat4(weapon->m_bones[base]));
    for (int i = 0; i < skel->numJoints; i++) {
        sight::Mat4 rel = sight::Multiply(ToMat4(weapon->m_bones[i]), toBase);
        std::fprintf(stderr, "[joints] %s %.16s", weapon->m_name, skel->joints[i].name);
        for (int r = 0; r < 4; r++) {
            for (int c = 0; c < 4; c++) {
                std::fprintf(stderr, " %.6f", rel.m[r][c]);
            }
        }
        std::fprintf(stderr, "\n");
    }
}

// FRONTLINE_GIVE_GUNS=1 (development, for the sight survey): once a stage,
// every gun the stage defines becomes the player's, with full ammo, and an
// empty-handed player takes one up. A stage
// only has slots for the guns in its own levelfile.lfc, so this can't bring
// guns from other stages. The flag lives in the game image, which starts
// over with each stage (the reboot).
bool g_gunsGiven;

void GiveGuns(CPlayerObject* player) {
    static const bool on = EnvOn("FRONTLINE_GIVE_GUNS");
    if (!on || g_gunsGiven || player == nullptr || g_bInMultiplayerMode) {
        return;
    }
    g_gunsGiven = true;
    for (int i = 0; i < CPlayerObject::NUM_WEAPONS; i++) {
        CPlayerWeaponObject* slot = player->m_weapons[i];
        if (slot == nullptr || slot->m_pWeapon == nullptr) {
            continue;
        }
        // As BIFunc_AddPlayerAmmo picks up a gun.
        slot->m_pWeapon->AddAmo(slot->m_pWeapon->m_pProperties->m_maxAmmo);
        if (!slot->IsSelectable()) {
            slot->m_selectable = 1;
            slot->DoneReloading();
        }
        std::fprintf(stderr, "[sights] gave %s\n", slot->m_name);
    }
    if (player->GetCurrentWeapon() == nullptr) {
        // Empty-handed (a disguise): take up a gun, as BIFunc_AddPlayerAmmo does.
        player->TriggerScriptEvent(0xA2, NULL, false);
        player->CycleWeapon(1, -1);
    }
}

}  // namespace

void NativeSightUpdate(CPlayerWeaponObject* weapon, float dt) {
    const Sights* s = ActiveSights(weapon);
    if (s == nullptr) {
        if (State* state = FindState(weapon, false)) {
            state->weapon = nullptr;
        }
        return;
    }
    State* state = FindState(weapon, true);
    DumpJoints(weapon, s->joint, state->raise);
    CPlayerObject* player = weapon->m_pPlayer;
    bool current = player != nullptr && player->GetCurrentPlayerWeapon() == weapon && !player->m_dead &&
                   !player->m_hideWeapon;
    // As the original drops its zoom: any reload (an empty gun with no
    // spare ammo counts as reloading for good) lowers the gun. An overlay
    // stays up on an empty gun with no spare ammo, as the original's does.
    // The editor's hold keeps it up anyway, for tuning.
    bool reloading = weapon->m_pWeapon->m_bReloading && (!Overlaid(s) || weapon->m_pWeapon->m_reserveAmmo != 0);
    bool held = (NativeEditorSightsFlags() & NATIVE_EDITOR_SIGHTS_HOLD) != 0;
    bool aiming = current && ((player->m_zoomed && !reloading) || held);
    float seconds = dt / 59.94f;
    float step = s->raiseTime > 0.0f ? seconds / s->raiseTime : 1.0f;
    float was = state->raise;
    state->raise += aiming ? step : -step * kLowerSpeed;
    state->raise = state->raise < 0.0f ? 0.0f : state->raise > 1.0f ? 1.0f : state->raise;
    if (Checking() && was < 1.0f && state->raise >= 1.0f) {
        std::fprintf(stderr, "[sights] %s raised at %.2f s\n", weapon->m_name, ClockSeconds());
    }
    if (state->raise <= 0.0f) {
        state->haveCorrection = false;
        state->time = 0.0f;
    } else {
        state->time += seconds;
    }
    state->pendingStep += seconds;
}

void NativeSightLocal(CPlayerWeaponObject* weapon, CMatrix* local) {
    const Sights* s = ActiveSights(weapon);
    State* state = s != nullptr ? FindState(weapon, false) : nullptr;
    if (state == nullptr || state->raise <= 0.0f) {
        if (state != nullptr) {
            state->applied = ToMat4(*local);
        }
        return;
    }
    sight::Mat4 hip = ToMat4(*local);
    // This frame's pose (Draw poses the bones again after this): sighting on
    // last frame's would trail the animation by a frame.
    weapon->m_anim.UpdateSkeletonMatrices(weapon->m_bones, NULL, NULL);
    sight::Vec3 rear, front, up;
    if (!SightsInEye(weapon, *s, hip, &rear, &front, &up)) {
        state->applied = hip;
        return;
    }
    float relief = ReliefOverride() > 0.0f ? ReliefOverride() : s->relief;
    sight::Rigid target = sight::ToRigid(sight::SolveAlignment(rear, front, up, relief));
    bool locked = LagOverride() == 0.0f;
    if (!state->haveCorrection) {
        state->correction = target;
        state->haveCorrection = true;
    } else if (state->pendingStep > 0.0f) {
        float lag = LagOverride() >= 0.0f ? LagOverride() : s->lag;
        state->correction = sight::Blend(state->correction, target, sight::Follow(state->pendingStep, lag));
    }
    state->pendingStep = 0.0f;
    // The lagged correction lets the animation show (the fire kick, the
    // idle sway) before the sights settle; damping holds part of it still.
    sight::Rigid shown = locked ? target : sight::Blend(state->correction, target, s->animDamp);
    sight::Mat4 sighted = sight::ToMatrix(shown);
    if (!locked) {
        const float kTwoPi = 6.2831853f;
        float phase = kTwoPi * state->time / kBreathPeriod;
        sight::Mat4 breath = sight::TurnAbout(sight::Vec3{0, relief, 0}, kBreathPitch * std::sin(phase),
                                              kBreathYaw * std::sin(0.5f * phase + 0.7f));
        sighted = sight::Multiply(sighted, breath);
    }
    sight::Rigid now = sight::Blend(sight::IdentityRigid(), sight::ToRigid(sighted), sight::Ease(state->raise));
    sight::Mat4 aimed = sight::Multiply(hip, sight::ToMatrix(now));
    std::memcpy(local->m, aimed.m, sizeof(aimed.m));
    state->applied = aimed;
}

float NativeSightWeaponFov(const CPlayerWeaponObject* weapon, float fov) {
    const State* state = ActiveSights(weapon) != nullptr ? FindState(weapon, false) : nullptr;
    if (state == nullptr || state->raise <= 0.0f) {
        return fov;
    }
    // As at the hip: the normal view, capped at the original's as Draw does.
    float base = NativeBaseFov();
    float hip = weapon->m_fovScale * (0.017453292f * (base < 35.0f ? base : 35.0f));
    float t = sight::Ease(state->raise);
    return fov + (hip - fov) * t;
}

void NativeSightDrawCheck(const CPlayerWeaponObject* weapon, float tanX, float tanY) {
    const Sights* s = ActiveSights(weapon);
    State* state = s != nullptr ? FindState(weapon, false) : nullptr;
    if (state == nullptr) {
        return;
    }
    NativeSightsDrawn* on = &g_nativeSightsDrawn[state - g_states];
    on->drawn = false;
    sight::Vec3 rear, front, up;
    if (state->raise <= 0.0f || !(tanX > 0.0f) || !(tanY > 0.0f) ||
        !SightsInEye(weapon, *s, state->applied, &rear, &front, &up)) {
        return;
    }
    // Where they land, -1..1 across the gun's projection (the picture's).
    float rx, ry, fx, fy;
    if (sight::ScreenOffset(rear, 1.0f / tanX, 1.0f / tanY, 2.0f, 2.0f, &rx, &ry) &&
        sight::ScreenOffset(front, 1.0f / tanX, 1.0f / tanY, 2.0f, 2.0f, &fx, &fy)) {
        on->drawn = true;
        on->rearNdc[0] = rx;
        on->rearNdc[1] = ry;
        on->frontNdc[0] = fx;
        on->frontNdc[1] = fy;
    }
    if (!Checking() || state->raise < 1.0f || !on->drawn || ++on->checkFrames % CheckEvery() != 1) {
        return;
    }
    // In pixels of a 1080-line picture of the projection's own aspect.
    float half = 540.0f;
    float aspect = tanX / tanY;
    CPlayerObject* player = weapon->m_pPlayer;
    std::fprintf(stderr, "[sights] %s: front %+.2f %+.2f px, rear %+.2f %+.2f px (1080p), view %.2f deg, at %.2f s\n",
                 weapon->m_name, on->frontNdc[0] * half * aspect, on->frontNdc[1] * half,
                 on->rearNdc[0] * half * aspect, on->rearNdc[1] * half, player != nullptr ? player->m_fov : 0.0f,
                 ClockSeconds());
}

float NativeSightRaised(const CPlayerWeaponObject* weapon) {
    const State* state = ActiveSights(weapon) != nullptr ? FindState(weapon, false) : nullptr;
    return state != nullptr ? state->raise : 0.0f;
}

float NativeSightWeaponNear(const CPlayerWeaponObject* weapon, float nearDist) {
    const Sights* s = ActiveSights(weapon);
    float raise = NativeSightRaised(weapon);
    float clip = s != nullptr && NearOverride() >= 0.0f ? NearOverride() : s != nullptr ? s->nearClip : 0.0f;
    if (s == nullptr || raise <= 0.0f || !(clip > nearDist)) {
        return nearDist;
    }
    return nearDist + (clip - nearDist) * sight::Ease(raise);
}

float NativeSightFlashScale(const CPlayerWeaponObject* weapon) {
    const float kRaisedFlash = 0.55f;
    return 1.0f + (kRaisedFlash - 1.0f) * sight::Ease(NativeSightRaised(weapon));
}

void NativeAimView(CPlayerObject* player) {
    GiveGuns(player);
    CPlayerWeaponObject* weapon = player->GetCurrentPlayerWeapon();
    float raise = NativeSightRaised(weapon);
    if (raise <= 0.0f) {
        return;  // the original's FOV steps (back to the normal view at most)
    }
    float base = NativeBaseFov();
    if (Overlaid(ActiveSights(weapon))) {
        // The view stays as it is while the gun rises (and lowers: the
        // overlay drops at once, and the view with it). Up, it cuts to the
        // overlay's: a scope's own zoom, which the original then steers (its
        // D-pad zoom), or the Bazooka's zoom.
        if (!NativeSightOverlay(weapon, player->m_zoomed)) {
            player->m_fov = base;
        } else if (weapon->m_hideMode == 3) {
            if (player->m_scopeView) {
                return;
            }
            player->m_fov = player->m_scopeFov;
        } else {
            player->m_fov = sight::AimHalfAngle(base, weapon->field_0x3184);
        }
        player->m_fovTarget = player->m_fov;
        player->m_fovRate = 0.0f;
        return;
    }
    // The original zoom's magnification on the player's own view, in step
    // with the raise.
    float aimed = sight::AimHalfAngle(base, weapon->field_0x3184);
    player->m_fov = base + (aimed - base) * sight::Ease(raise);
    player->m_fovTarget = player->m_fov;
    player->m_fovRate = 0.0f;
}

int NativeSightOverlay(const CPlayerWeaponObject* weapon, int zoomed) {
    // FRONTLINE_SIGHT_NO_OVERLAY=1 (development): the gun stays up at the
    // eye with no overlay, for checking where it's held.
    static const bool noOverlay = EnvOn("FRONTLINE_SIGHT_NO_OVERLAY");
    if (!zoomed || !Overlaid(ActiveSights(weapon))) {
        return zoomed;
    }
    return !noOverlay && NativeSightRaised(weapon) >= 1.0f;
}

int NativeSightCrosshair(CPlayerObject* player, int zoomed, int setting) {
    CPlayerWeaponObject* weapon = player->GetCurrentPlayerWeapon();
    const Sights* s = ActiveSights(weapon);
    if (s == nullptr) {
        return zoomed || setting;
    }
    // Behind an overlay, as the original (the Bazooka's crosshair shows
    // over its sight).
    if (Overlaid(s) && NativeSightOverlay(weapon, zoomed)) {
        return 1;
    }
    // The sights take the crosshair's place: only the hip's, as set, and only
    // with the gun all the way down.
    return setting && NativeSightRaised(weapon) <= 0.0f;
}

void NativeSightsFillEditor(NativeEditorSights* out) {
    std::memset(out, 0, sizeof(*out));
    CPlayerObject* player = g_scene.GetPlayer(0);
    CPlayerWeaponObject* weapon = player != nullptr ? player->GetCurrentPlayerWeapon() : nullptr;
    if (weapon == nullptr || weapon->m_pWeapon == nullptr || g_bInMultiplayerMode) {
        return;
    }
    const Sights* s = FindSights(weapon->m_pWeapon->m_weaponType);
    if (s == nullptr) {
        return;
    }
    out->valid = 1;
    out->weaponType = s->type;
    out->mode = s->mode == kIronSight ? NATIVE_EDITOR_SIGHT_IRON
                : s->mode == kRaiseThenOverlay ? NATIVE_EDITOR_SIGHT_OVERLAY
                                               : NATIVE_EDITOR_SIGHT_FALLBACK;
    std::snprintf(out->name, sizeof(out->name), "%s", weapon->m_name);
    std::snprintf(out->joint, sizeof(out->joint), "%s", s->joint);
    const sight::Vec3* points[3] = {&s->rear, &s->front, &s->up};
    float* outs[3] = {out->rear, out->front, out->up};
    for (int i = 0; i < 3; i++) {
        outs[i][0] = points[i]->x;
        outs[i][1] = points[i]->y;
        outs[i][2] = points[i]->z;
    }
    out->relief = s->relief;
    out->raiseTime = s->raiseTime;
    out->lag = s->lag;
    out->animDamp = s->animDamp;
    out->nearClip = s->nearClip;
    out->acting = ActiveSights(weapon) != nullptr;
    if (const State* state = out->acting ? FindState(weapon, false) : nullptr) {
        out->raise = state->raise;
        const NativeSightsDrawn& on = g_nativeSightsDrawn[state - g_states];
        out->drawn = on.drawn;
        std::memcpy(out->rearNdc, on.rearNdc, sizeof(out->rearNdc));
        std::memcpy(out->frontNdc, on.frontNdc, sizeof(out->frontNdc));
    }
}

void NativeSightsTakeEditor(const NativeEditorSights* in) {
    Override* slot = nullptr;
    for (Override& o : g_overrides) {
        if (o.used && o.sights.type == in->weaponType) {
            slot = &o;
            break;
        }
        if (!o.used && slot == nullptr) {
            slot = &o;
        }
    }
    if (slot == nullptr) {
        return;
    }
    slot->used = true;
    std::snprintf(slot->joint, sizeof(slot->joint), "%s", in->joint);
    Sights& s = slot->sights;
    s.type = in->weaponType;
    s.joint = slot->joint;
    s.rear = {in->rear[0], in->rear[1], in->rear[2]};
    s.front = {in->front[0], in->front[1], in->front[2]};
    s.up = {in->up[0], in->up[1], in->up[2]};
    s.relief = in->relief;
    s.raiseTime = in->raiseTime;
    s.lag = in->lag;
    s.animDamp = in->animDamp;
    s.nearClip = in->nearClip;
    s.mode = in->mode == NATIVE_EDITOR_SIGHT_IRON ? kIronSight
             : in->mode == NATIVE_EDITOR_SIGHT_OVERLAY ? kRaiseThenOverlay
                                                       : kFallback;
}
