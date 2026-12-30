// The disguise for whole levels (ROADMAP GP17), implemented in
// game/ai/enhanced/Disguise.cpp: the stages in content/levels/disguise.json, On Track
// (4_1) and Operation Repunzel (2_3). The design is docs/port/disguise-plan.md.
//
// On the disc one soldier who sees through the player ends the disguise for the whole
// level, and some attack whatever he wears. Here each soldier is fooled or knows, on his
// own: he knows once he has seen the player with a gun out, was hit, saw him shoot, was
// told by a squadmate who sees him, or found his papers wanting. The disguise is "blown"
// while anyone who knows has him, or lost him a moment ago. Whoever knows stays that way;
// everyone else is still fooled by the papers.
//
// Every hook does nothing in other stages, in multiplayer and without the enhanced AI.
// FRONTLINE_DISGUISE=off leaves the disc's rules; FRONTLINE_DISGUISE_TRACE=1 says who
// learns what (tools/disguise_survey.py reads it).
#ifndef _GAME_DISGUISE_H_
#define _GAME_DISGUISE_H_

class CAnimObject;
class ISceneNode;
struct BSObject;
struct TriggerObject_struct;
namespace nai {
struct State;
}

namespace disguise {

// At level load, before the records' scripts start (after NativeAILevelStart); and when
// the level restarts or ends.
void LevelStart(int mission, int stage, bool multiplayer);
void Reset();

// At level load, once the stage's own animations are in: the paper check's, where the
// stage lacks them.
void BorrowGestures();

// LoadPropertyData, once the overlay's soldiers have their ranks: gives those on patrol
// their spawn group and path. And CreateSplinePathManager: how many paths that adds, and
// one's id (its points in *points).
void SetPatrols();
int NumPatrols();
int PatrolPath(int i, const float (**points)[3], int* numPoints);

// CScene::Update, after the AI's director (`dt` in frames).
void Update(float dt);

// Whether the player is in disguise and holds nothing that gives him away: the ID
// papers or nothing at all. The disc's own rule, in any stage.
bool Holds();

// BIFunc_IsPlayerDisguised: that rule, for the soldier whose script asks.
bool Fools(const BSObject* asker);

// DoTargetSearch: whether `found`, whom `asker`'s search came up with, is the player
// and fools him, so that he has found nobody. If not, he knows from now on.
bool Fools(const BSObject* asker, const BSObject* found);

// MakeNoise: whether the player's steps go unnoticed: in disguise, and not blown.
bool Quiet();

// Director.cpp: a squadmate who sees the player has told him.
void Told(nai::State* s);

// CSoldierObject::HandleBulletCollision: `victim` is hit by `firedBy`'s bullet or blow.
void Hit(const ISceneNode* victim, const ISceneNode* firedBy);

// CPlayerObject::FireMyWeapon: whoever is close enough notices, whatever he looks at.
void Fired();

// BIFunc_PlaySound: whether the running script may play `sound`. The station's alarm only
// sounds while the disguise is blown.
bool MayPlay(int sound);

// PlayAnimation and its kind (BuiltIns.cpp): whether a soldier is held (while he asks for
// the papers), so that what his script wants him to do waits till he's let go.
bool HoldsBack(CAnimObject* obj, int state, int event, void* data, bool locomotion, bool translate);

// PlayAnimTriggeredSound: whether his animation's own line is left out: he says another.
bool Silent(const CAnimObject* obj);

// BSSendMessage: whether `message` goes no further. "Blown" (29, 30) is only its sender's
// to know.
bool Intercepts(int message, const BSObject* sender);

// BSSendMessage: whether `to`, who listens to `message`, doesn't get it (yet): a character a
// trigger would set on the player is left alone while he's fooled.
bool Withholds(int message, BSObject* to, TriggerObject_struct* trigger);

// BSSendMessage: nobody listened to `message`. The men at On Track's doors do nothing but
// stand there for their first 15 s or so, and papers accepted sooner never opened the
// doors. (On the disc that didn't show: the disguise was blown there anyway, and a dead
// guard opens them.) So that message is said again until they hear it.
void NobodyHeard(int message, BSObject* sender);

}  // namespace disguise

#endif
