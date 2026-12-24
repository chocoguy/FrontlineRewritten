// Guns lying on the ground (ROADMAP GPM9): single player only.
//
// A dead enemy's gun falls from his hands, the very one he held, and lies there for the
// rest of the stage, as his body does (world/Corpses.h). So does a gun the player puts
// down for another, with the rounds that were in it, and one a crate or a soldier's
// record drops. What the stage's designers placed keeps the disc's scripts.
//
// - Walking over a gun he carries takes its rounds; the empty gun stays.
// - With a slot free (weapons/Slots.h), walking over one takes it.
// - With both full, the nearest is offered at the bottom of the screen, and Action
//   swaps it for the one in hand. A door or the like in reach comes first, unless he's
//   looking at the gun.
//
// Which of the player's guns each enemy gun is, and the rounds in it, are in
// content/levels/guns.json; the ones a stage hasn't got are borrowed (Slots.cpp).
// FRONTLINE_GUN_TRACE=1 logs them with the rest.
#ifndef _GAME_WEAPONS_GROUNDGUNS_H_
#define _GAME_WEAPONS_GROUNDGUNS_H_

#include "types.h"

class CPlayerObject;
class CQuaternion;
class CSoldierObject;
class CVector3;
struct BSObject;

namespace groundguns {

// Gameloop_Init, once the borrowed guns are asked for: the models they lie as.
void LevelStart();
// CPlayerObject::Init: there are none.
void Reset();
// The CRC the disc knows the player's gun `type` by, as a pickup; 0 for none.
u32 PickupCrc(int type);
// Each frame of the player's (slots::Update).
void Update(CPlayerObject* player);

// The gun in the hands of `soldier`, a dead enemy, falls from them. True if it does, or
// did before; false if the player has no such gun, or it isn't an enemy.
bool FromSoldier(CSoldierObject* soldier);
// The player puts his gun of `type` down.
void PutDown(CPlayerObject* player, int type, int rounds);
// CreateDumpObject: if pickup `crc` is a gun, not its ammo, it lies here instead.
bool Lay(int crc, int rounds, const CVector3& pos, const CQuaternion& orientation);
// Whether pickup `crc` is a gun of the player's or its ammo.
bool IsGunPickup(int crc);

// A placed pickup there's no room for: it's offered while he stands by it.
void Offer(const BSObject* pickup, int type);

// Action: true if it took a gun.
bool Use(CPlayerObject* player);
// The line on the screen, or NULL.
const char* Prompt();

// For tests: how many lie about.
int Count();

}  // namespace groundguns

#endif
