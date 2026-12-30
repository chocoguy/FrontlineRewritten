// Ammo crates (ROADMAP GPM9), single player only: a wooden crate with AMMO stenciled on
// it. Action opens it, once: both guns and the grenades are filled to the most they
// hold, and its paint wears off. With nothing to fill, it stays as it was.
//
// Where they stand is content/levels/guns.json's "crates" (frontline/guns.h), which the
// editor's Level window can change as one plays. The crate is one of the disc's
// (Crate_Wood_Train.msh, a plain box), brought to the stages that lack it
// (world/imports/Imports.h). Its stencil is a sticker (frontline/stickers.h).
//
// All of it is in the game's memory, so quick saves and checkpoints have it.
// FRONTLINE_GUN_TRACE=1 logs them with the guns.
#ifndef _GAME_AMMOCRATES_H_
#define _GAME_AMMOCRATES_H_

#include "types.h"

class BSGO_Basic;
class CPlayerObject;
class CVector3;

namespace crates {

// slots::LevelStart, for a stage with guns.json's: what they're made of.
void LevelStart();
// slots::PlayerInit.
void Reset();

// Each frame of the player's: makes them on the first, and what Action would open.
void Update(CPlayerObject* player);
// ... for the HUD: "Press ACTION to Refill Ammo", or that there's no need. NULL without
// one in reach. `looking`: whether he's looking at it.
const char* Prompt(bool* looking);
// A health pack (1999 mode) that lies in a crate, or half: many crates stand where the
// disc keeps one. It's laid on the floor beside, where there's room.
void MakeRoomFor(BSGO_Basic* pack);
// Action: whether it was for a crate.
bool Use(CPlayerObject* player);

// The editor's, each frame: puts them where it wants them now, if they're made.
void EditorChanged();
// The editor's: where one would stand if it were put where `dir` leads from `from`: its
// back to a wall, or facing whoever looks. False if that's nowhere near.
bool Aimed(const CVector3& from, const CVector3& dir, float at[3], float* yaw);

}  // namespace crates

#endif
