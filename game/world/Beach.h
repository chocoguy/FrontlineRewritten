// D-Day's beach director (docs/port/dday-plan.md), implemented in
// game/world/Beach.cpp.
//
// On the disc the beach looks empty because hardly anyone may cross it: 14
// spawners at the boats keep one man alive each, and invisible volumes kill
// every man at the water's edge and again at the foot of the shingle. Here the
// boats keep sending men, up to a number alive at once. The director runs them
// from cover to cover in small groups, picks who falls, and lets the rest
// stay at the shingle. The men are the disc's own (the script class
// DDayWader): the director only says where they walk, which of their script's
// states they're in, and when they're hit.
//
// It touches no one else: the pinned men, the captain and the player keep the
// disc's volumes and scripts. A stage has a director if
// content/levels/beach.json has the stage; every hook does nothing without.
// Everything it knows is in the game's memory, so quick saves and checkpoints
// bring it back with the men (docs/architecture/0015).
//
// FRONTLINE_BEACH=off leaves the disc's beach; FRONTLINE_BEACH_TRACE=1 says
// each second who is where, either way (tools/beach_survey.py reads it).
#ifndef _GAME_BEACH_H_
#define _GAME_BEACH_H_

class CAnimObject;
class CSoldierObject;
class CVector3;
class ISceneNode;

namespace beach {

// At level load, before the records' scripts start; and when the level restarts
// or ends.
void LevelStart(int mission, int stage, bool multiplayer);
void Reset();

// CScene::Update, before the nodes commit their AI (`dt` in frames).
void Update(float dt);

// BIFunc_GetRandomInteger: a death volume's roll over one of the director's men
// spares him.
int ScriptRandom(int lo, int hi, int value);

// BIFunc_PlaySound: whether the running script may play `sound`. A man who huddles down
// shouts, always the same line; only one of them does every so often.
bool MayPlay(int sound);

// The disc's bullets come from emitters (ProjectileGenerator) at the bunkers' windows. With
// the director there are gunners at those windows from the landing on:
// BIFunc_RegisterTimerEvent: the emitters fire at twice the disc's rate, nearer an MG42's.
int ScriptTimer(int delay);
// BIFunc_GetRandomFloat: a dead gunner's script lets him go sooner, so his relief comes in about 10 s.
float ScriptFloat(float value);
// CSoldierObject::HandleBulletCollision: only the player's bullets hurt the gunners (the men on
// the beach fire at them too), and none of the others' hurts a man on the beach before it's his
// turn.
bool Shielded(const CSoldierObject* soldier, const ISceneNode* firedBy);
// The effects and bullets of the running script, if it's an emitter whose gunner is dead, are left out.
bool EmitterSilent();
// CPlayerObject::HandleBulletCollision: whether this bullet counts. Of the emitters' (fired by
// nobody) every other one does, so twice as many hurt as much as the disc's.
bool PlayerHit(const ISceneNode* firedBy);
// CWeapon, as a round leaves a mounted gun `holder` fires.
void GunnerFired(const ISceneNode* holder);

// CExplosion: a blast on the dry sand leaves a mark (render/ScorchMarks.h).
void Blast(const CVector3& center);
// NativeCorpseKeep: an American who died with his gun still in his hands drops it (world/Gear.h).
void Dropped(CSoldierObject* soldier);

// BIFunc_CanICreateChild: whether the running script, if it's a boat's spawner, may
// send a man now (otherwise `can`, the game's own answer).
bool CanCreate(bool can);

// CAnimObject::DetectGround: whether he's coming out of a landing craft (world/Boats.h), and how
// high its deck or ramp is under him.
bool OnDeck(const CAnimObject* soldier, float* z);

}  // namespace beach

#endif
