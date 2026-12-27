// What the American dead leave on D-Day's beach (docs/port/dday-plan.md, D4),
// implemented in game/world/Gear.cpp.
//
// A man's gun leaves his hands as he falls and lies beside him, and now and then his
// helmet does too. On the disc the gun vanished with him. It's only for the eye: nobody
// can pick it up (an enemy's gun he can, weapons/GroundGuns.h). It takes nothing from
// the game's pools, and stays till the level ends or there's no room.
#ifndef _GAME_GEAR_H_
#define _GAME_GEAR_H_

class CDrawContext;
class CSoldierObject;

namespace gear {

// The level restarts or ends: there is none.
void Reset();
// The gun in his hands, if there is one, falls; with it, by a chance of `helmets`, his helmet.
void Drop(CSoldierObject* soldier, float helmets);
// CScene::Update (`dt` in frames): what still falls.
void Update(float dt);
// CScene::Draw and DrawSolid, after the bodies.
void Draw(CDrawContext& ctx);
// FRONTLINE_GEAR_LOOK=<meters>[,<degrees above>[,helmets]] (development) draws from beside what lies
// there, the newest first, another every 4 s of the game: where from, or false.
bool Camera(float rows[3][3], float position[3]);

}  // namespace gear

#endif
