// Rewritten's enemy grenades (GP13), implemented in
// game/weapons/EnemyGrenades.cpp. The design is in
// docs/port/enemy-grenades-plan.md.
//
// Every enemy soldier carries grenades. In the original only the soldiers
// placed with a grenade in a weapon slot throw them (236 of 1,508). The
// soldier scripts decide to throw by that slot (SetGrenadeSlot), so arming
// a soldier is all it takes. Arming follows the app's setting as each stage
// loads (NativeEnemyGrenades()). Single player only.
#ifndef _NATIVE_ENEMY_GRENADES_H_
#define _NATIVE_ENEMY_GRENADES_H_

class CSoldierObject;

// At level load: latches whether this stage's enemies are armed and takes
// the difficulty (1 easy, 2 medium, 3 hard).
void NativeGrenadesLevelStart(int difficulty, bool multiplayer);

// CreateGerman, after the placed weapons are added: gives an enemy (team 2)
// without a grenade the stick grenade (the egg grenade where the stage has
// no stick grenade) in its first empty slot of 2, 1, 4..8. Slot 0 stays its
// gun, and slot 3 stays free for grenades it catches (GiveEnemyGrenadeWeapon).
void NativeArmEnemyGrenade(CSoldierObject* soldier, int team);

// The spam (G2), for the AI's grenade gate (game/ai/enhanced/Grenades.cpp,
// NativeAITestGrenadeShot): how many enemy grenades may be out at once, the
// seconds between enemy throws, and the closest target a soldier throws at.
// False while the setting is off or in multiplayer; the AI then keeps its
// own limits (one at a time, its profile's cooldown, 10).
struct NativeGrenadeLimits {
    int cap;
    float cooldown;
    float minRange;
};
bool NativeGrenadeSpam(NativeGrenadeLimits* out);

// BIFunc_GetRandomInteger: for an enemy (team 2) with the setting on, the
// soldier scripts' throw roll is pulled toward throwing and the wait before
// a soldier may throw again is shortened, by difficulty. Any other roll keeps
// `value`. The sites are kSites in game/weapons/EnemyGrenades.cpp.
int NativeGrenadeScriptRandom(int lo, int hi, int value);

// Bigger blasts (G3). The scale on hand grenades' blast radius (thrown
// bullet types 3 and 4, the egg and stick grenades, whoever threw them): 1.5
// while the setting is on in single player, else 1. Soldiers' grenade
// warnings and the distance they run from a grenade scale with it.
float NativeGrenadeRadiusScale(void);

// Detonate (thrownbullet.cpp): the blast radius of thrown bullet type
// `type`, from its properties' `radius`. Damage still falls from full at the
// centre to half at the edge.
float NativeGrenadeRadius(int type, float radius);

// The danger indicator (G4, game/ui/GrenadeIndicator.cpp).
// CThrownBullet::CheckEnemies, each frame of a thrown bullet: notes a live
// hand grenade (thrown types 3 and 4, anyone's).
class CThrownBullet;
void NativeTrackGrenade(CThrownBullet* grenade);

// UserInterface::Draw, single player, while the HUD shows: a stick grenade
// marker on a ring around the crosshair for each live grenade within its
// blast radius (plus 1) of `player`, in its direction from the view, with an
// arrow; it pulses faster and reddens as the fuse runs down. Only with the
// setting on.
class CPlayerObject;
void NativeGrenadeIndicator(CPlayerObject* player);
// Once a frame while the HUD shows: which grenades have a marker, and its
// fade and pulse (UserInterface::Update).
void NativeGrenadeIndicatorUpdate(CPlayerObject* player);

#endif
