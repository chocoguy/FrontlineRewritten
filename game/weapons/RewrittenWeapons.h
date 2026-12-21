// Rewritten's player guns, implemented in
// game/weapons/RewrittenWeapons.cpp.
//
// Originally every gun fires for as long as the trigger is held, a shot each
// m_refireRate frames from the level's weapon table (weapbul_*.dat), so the
// semi-automatics are slow automatics and tapping faster gains nothing. In
// Rewritten single player the player's guns fire faster, and the
// semi-automatics (the pistols, the M1 Garand and the Gewehr 43) fire once a
// trigger pull, as fast as the trigger is pulled. The Springfield stays a
// bolt action, a faster one, unless Full Auto (NativeFullAutoSpringfield in
// frontline/hooks.h) is on. Enemies' and allies' weapons, and multiplayer, are
// left as they were.
//
// The scoped rifles (the Springfield and the Gewehr 43) have no crosshair in
// the level data, only their scope overlay, so the HUD draws none until they
// zoom in. In Rewritten they borrow the other guns' crosshair (crosshair1.gsh,
// in every level), shown when the others' are.
#ifndef _NATIVE_WEAPONS_H_
#define _NATIVE_WEAPONS_H_

class CPlayerObject;
class CPlayerWeaponObject;
class CSoldierObject;
class CSprite;
class CStaticObject;
class CVector3;
class CWeapon;

// Frames between `weapon`'s shots (FireBullet; PlayerGetWeaponRefireRate,
// which times the wait before an empty gun reloads), possibly fractional.
float NativeRefireRate(const CWeapon* weapon);

// FireBullet: `weapon` fired a shot, which spends a semi-automatic's pull.
void NativeWeaponFired(const CWeapon* weapon);

// CPlayerObject's firing, each frame: the fire input to act on. A
// semi-automatic's held trigger reads as released once it has fired.
float NativeTriggerInput(const CPlayerObject* player, float fire);

// Rewritten's magazines (GPM1, GPM3, GPM4): `weapon`'s clip size. The
// Thompson holds 30, the silenced pistol 10 and the shotgun 5, whoever holds
// them; otherwise the weapon table's. Read by CWeapon wherever it fills a
// clip (Init, the ONCE path's free reload).
int NativeClipSize(const CWeapon* weapon);

// A round in the chamber (GPM6): the most `weapon` holds as it is now, its
// clip size plus one when it's one of the player's closed-bolt guns (the
// pistols, the Springfield, the Gewehr 43, the StG 44 and the shotgun) with
// rounds still in it. A reload then fills it to N+1, and that counts as
// full (GetPlayerAmmo's 0x1000). Read by DoneReloading and ReloadSingle.
int NativeClipLimit(const CWeapon* weapon);

// BIFunc_GetRandomInteger: Rewritten's tank machine guns fire slower
// (GPM2); the gap between their shots is a script roll (kScriptSites in
// game/weapons/RewrittenWeapons.cpp). Any other roll keeps `value`.
int NativeWeaponScriptRandom(int lo, int hi, int value);

// Rewritten's MG42 nests fire faster (GPM2). A soldier on a mounted gun
// fires when its script asks (AIFireMMGAtCurrentTarget, on the firing
// animation's 0x7D), so its firing animation plays faster.
// CSoldierObject::FireMMG, after a shot it made:
void NativeMMGFired(CSoldierObject* soldier, const CVector3& target, CStaticObject* gun);
// AnimChanProcess: how fast a channel of `animated` (a CAnimated) playing
// `state` runs, times its own speed (1 for all but a nest's firing).
float NativeAnimChannelSpeed(void* animated, int state);

// Rewritten's names (GPM3, GPM4): the silenced pistol is the High Standard
// HDM and the shotgun the Winchester 1897. Writes `text` with the guns
// renamed into `out` (`size` bytes) and returns 1 when anything changed;
// "Shotgun Shells" names the ammo and stays. It doesn't look at the setting.
int NativeWeaponRename(const char* text, char* out, int size);

// Whether the renamed names show now: the setting, in single player.
int NativeWeaponNamesOn(void);

// The HUD's name for the player's `weapon` (UserInterface's DrawWeaponName):
// its own, or the renamed one. With slam fire on, the shotgun's says so:
// "Winchester 1897 (Slam Fire)".
const char* NativeWeaponName(const CPlayerWeaponObject* weapon);

// UserInterface::Update, each frame: 1 when the HUD should show the weapon
// name again, as on a weapon switch: slam fire (NativeSlamFire) was just
// turned on or off while `player` holds the shotgun.
int NativeWeaponNameChanged(const CPlayerObject* player);

// CPlayerWeaponObject::BeginUpdate, after its animation: Rewritten's fixes to
// the animated pose. The shotgun's walk animations drop its hammer and its
// idle wobbles it, so it bobbed as the player walked (GPM4); the hammer is
// held cocked while there's a round in the gun, falling only as it fires.
void NativeWeaponPose(CPlayerWeaponObject* weapon);

// GPM4's shotgun, more like a real one at range: FireBullet's spread for
// `weapon` (the player's shotgun's is about half the original 0.1309 rad),
// and a projectile's damage by bullet type (the player's shotgun pellets,
// type 17, do 1.5 times the table's: 6, 4.5 and 3 on Easy, Medium, Hard).
float NativeWeaponSpread(const CWeapon* weapon, float spread);
float NativeBulletDamage(int bulletType, float damage);

// GPM5, partial reloads: AnimChanProcess, before a channel of `animated` (a
// CAnimated) advances by *grow ticks: how many ticks to pass silently first
// (AnimSeqSkip, no events), and in *grow what's left to advance normally.
// A player's gun reloading (8002) with rounds still in it passes its bolt
// or slide step quickly and silently (kTacticalReloads in
// game/weapons/RewrittenWeapons.cpp).
float NativeAnimChannelSkip(void* animated, struct AnimChannel_t* chan, float* grow);

// CWeapon::DoneReloading, after the refill (FRONTLINE_WEAPON_TRACE=1 logs it).
void NativeWeaponReloaded(const CWeapon* weapon);

// CPlayerObject::Init, with the mounted gun's crosshair: loads the scoped
// rifles' crosshair from the level, once.
void NativeLoadRifleCrosshair(void);

// The HUD's crosshair for `weapon`, which has none of its own: the borrowed
// one for a scoped rifle in Rewritten, else null.
CSprite* NativeRifleCrosshair(const CWeapon* weapon);

#endif
