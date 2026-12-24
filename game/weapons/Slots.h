// Two guns and a grenade button (ROADMAP GPM9): single player only.
//
// The player carries at most two guns. Which ones is what it always was: the
// m_selectable of their slots in CPlayerObject::m_weapons. Grenades and the ID papers
// aren't guns. Switching goes through the two guns, and the papers where there are
// any; grenades are only taken in hand by their button.
//
// A stage starts with the two guns picked for it (weapons/Loadout.h), or the ones
// content/levels/guns.json gives it (frontline/guns.h), with a quarter of the ammo each
// can have, in place of the disc's: those start records (StartPowerUpOnInit) aren't made. A stage with a story
// start keeps the disc's, and what was carried out of the stage before.
//
// The grenade button runs the Player script through its own states: it switches to
// the grenade, "holds" the fire button for as long as the key is, and switches back.
// So the pin, the throw, cooking and blowing up in hand are the disc's.
//
// FRONTLINE_GUN_TRACE=1 logs guns given, taken and refused, and each throw.
#ifndef _GAME_WEAPONS_SLOTS_H_
#define _GAME_WEAPONS_SLOTS_H_

#include "types.h"

class CPlayerObject;
class CPlayerWeaponObject;
class CWeapon;
struct BSObject;

namespace slots {

// What Action would do here: a crate or a gun on the ground, the one he's looking at
// first. For the HUD (NULL: neither), and doing it.
const char* Prompt();
bool Use(CPlayerObject* player);

// FRONTLINE_GUN_TRACE's lines.
void Trace(const char* format, ...);

// Gameloop_Init, before the stage's records run. Asks for the guns its enemies carry
// and it hasn't got (guns.json's "borrow").
void LevelStart(int mission, int stage, bool multiplayer);
bool On();

// Whether `type` takes a slot.
bool IsGun(int type);
// The player's gun that enemy gun `type` is, and the rounds one leaves; -1 for none.
int PlayersGun(int type, int* rounds);
// Whether pickup script `pickup` gives a gun, not only its ammo.
bool GivesGun(const BSObject* pickup);
// Whether there's a slot free.
bool Room(const CPlayerObject* player);

// CPlayerObject::Init: whether weapon `type` starts with what was carried out of the
// stage before.
bool KeepsCarried(int type);
// ... and once all of them are there: a restart begins again.
void PlayerInit(CPlayerObject* player);
// LevelState::Restore: he has a save's guns, and no start to be given.
void Restored();
// Each frame of the player's, before he fires.
void Update(CPlayerObject* player);

// BIFunc_CreateChild: whether the running record is one of the disc's starting guns,
// which isn't made.
bool SkipChild(BSObject* parent);
// BIFunc_GetPlayerAmmo: whether the running pickup's script is to find no such weapon,
// and so leave itself where it is.
bool HidesFrom(const BSObject* pickup, const CPlayerObject* player, int type);  // (it's offered: GroundGuns.h)
// CPlayerObject::AddAmmoOrWeapon: whether a dropped gun or its ammo stays there.
bool Refuses(const CPlayerObject* player, int type, bool ammoOnly);
// BIFunc_AddPlayerAmmo and AddAmmoOrWeapon, as gun `type` becomes the player's: one he holds goes if
// there's no room, onto the ground once the next is in hand.
void MakeRoom(CPlayerObject* player, int type);
// ... and once it is: never an empty one.
void Taken(CPlayerObject* player, int type);

// Whether switching may take up weapon `type`.
bool Switches(int type);
// PlayerCanSwitchWeapon, PlayerSwitchWeapons: the weapon the button switches to, or -1.
// `take`: it's being taken up now.
int Wanted(bool take);

// The grenades the button throws, or NULL if there are none.
const CWeapon* Grenades(const CPlayerObject* player);
// The grenade is on its way, in hand, or being put away: the player's own fire, switch
// and melee buttons do nothing.
bool Throwing();
// The fire button's value, or the grenade button's in its place.
float Fire(CPlayerObject* player, float fire);
// NativeAnimChannelSpeed: how fast `weapon` plays animation `state`.
float AnimSpeed(const CPlayerWeaponObject* weapon, int state);

}  // namespace slots

#endif
