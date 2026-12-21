// How well enemies shoot, by whether the player can see them.
//
// FRONTLINE_SHOT_TRACE=1 (development) counts the shots enemies aim at the
// player and the ones that hit, and prints the totals every ten seconds:
//   [shots] in view: 120 shots, 4 off by over 1 degree (worst 12.0, mean 0.1), 31 hits
//   [shots] unseen: ...
// "Off" is how far a shot leaves from where the enemy aimed: a gun can turn
// it at most 10 degrees from its barrel (CSoldierObject::FireWeapon), so a
// barrel pointing elsewhere sends it wide. Weapon spread comes after that.
// FRONTLINE_SHOT_TRACE=2 also keeps the player from being hurt, so a run goes on.
#ifndef _GAME_SHOTTRACE_H_
#define _GAME_SHOTTRACE_H_

class CSoldierObject;
class CVector3;
class ISceneNode;

namespace shottrace {

bool On();

// Once a game frame.
void Tick();

// CSoldierObject::Draw: he is in view this frame.
void Drawn(const CSoldierObject* soldier);

// He fires along `dir`, having aimed along `wanted`; from a mounted gun or his own.
void Fired(CSoldierObject* soldier, const CVector3& dir, const CVector3& wanted, bool mounted);

// A bullet of `firedBy`'s hit the player.
void HitPlayer(const ISceneNode* firedBy);

}  // namespace shottrace

#endif
