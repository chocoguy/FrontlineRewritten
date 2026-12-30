// Rewritten's enhanced enemy AI, implemented in
// game/native/ai/. The soldiers' decisions stay in their
// scripts (SoldierA_Roamer and its subclasses); these hooks change the
// engine services the scripts call: aim, perception, cover choice, grenades,
// and a squad director that shares what soldiers see.
//
// Every hook is called only when NativeAIOn(), so multiplayer (and
// FRONTLINE_AI=off) runs the original code.
#ifndef _NATIVE_AI_H_
#define _NATIVE_AI_H_

#include "types.h"

class CAIObject;
class CAIFilterRealPosition;
class CAISoldierObject;
class CCoverPoint;
class CProjectileBullet;
class CThrownBullet;
class CVector3;
class CSearchNodeList;
struct CPathNode;
class ISceneNode;
struct _PropBSPLeaf;
struct BSObject;
struct CAIFilterSoundInfo;

// Whether the enhanced AI runs this level: Rewritten, single player, and not
// turned off with FRONTLINE_AI=off. Resolved by NativeAILevelStart.
extern bool g_nativeAIOn;
inline bool NativeAIOn() { return g_nativeAIOn; }

// At level load (before the scripts start): picks the profile from the
// difficulty (1 easy, 2 medium, 3 hard).
void NativeAILevelStart(int difficulty, bool multiplayer);

// Gameloop_Init, after the imports' level start and before TLT_Init: the
// speech banks the stage needs join the imports (Speech.cpp).
void NativeSpeechLevelStart(int mission, int stage, bool multiplayer);

// The speech director (SpeechDirector.cpp). A soldier script's own shout
// (AEMS event 15 {category, variant}, from BIFunc_AEMSEvent): the donor its voice
// bank is routed to, so every shout of a soldier is in one voice, or -1 to leave it
// alone. A character's own (a high variant: a cook's, Sturmgeist's) go to the one
// bank of the stage that has them.
int NativeSpeechShoutRoute(BSObject* script, int variant);
// A script said a line of dialogue (event 7 or 0xE, category 1): the director
// keeps quiet for a while so it doesn't talk over a scene.
void NativeSpeechSceneLine();

// The player starts to die, single player (GP24, DeathTaunt.cpp): an enemy
// near him taunts him.
void NativeDeathTaunts();
// A sample's subtitle comes up: the text to show in its place if it's the taunt
// just begun and its phrase has one of its own (lines.json), else NULL.
const char* NativeDeathTauntSubtitle();
// Its next phrase is drawn and the bank loaded, which takes longer than a frame:
// as the level loads (NativeSpeechLevelStart; before TLT_Init, the bank then
// loads with the level's) and at each restart, while the screen is black.
void NativeDeathTauntsPrepare(int mission, bool multiplayer, bool restart);
// Going back in time (core/Rewind.cpp) would have him hear the same one each
// time. So what's been said is kept across it (Keep before, PutBack after), and if
// one was since the save, another is drawn.
enum { NATIVE_DEATH_TAUNT_MEMORY = 32 };
struct NativeDeathTauntsSaid {
    int bag[NATIVE_DEATH_TAUNT_MEMORY];
    int inBag, last;
    bool drawn;  // the next one still waits to be said
};
void NativeDeathTauntsKeep(NativeDeathTauntsSaid& said);
void NativeDeathTauntsPutBack(const NativeDeathTauntsSaid& said, int mission);

// The AI object list: an object was added (CAIObject::Init, after its
// one-time settings), removed, or the whole list was reset (level restart).
void NativeAIAdded(CAIObject* ai);
void NativeAIRemoved(CAIObject* ai);
void NativeAIReset();

// CreateGerman, once a soldier is made (its AI object added): its rank
// (NATIVE_RANK_*, frontline/ranks.h), which the squads use to pick leaders.
void NativeAISetRank(ISceneNode* soldier, int rank);

// CreateGerman: the placement record a soldier was made from (the speech
// director's assignments name soldiers by it).
void NativeAISetRecord(ISceneNode* soldier, int record);

// Ranks.cpp: whether placement record `record` is the one an overlay entry
// names (a hand-set rank's or a speech assignment's): a clone by its
// ordinal, a disc record by index, class and disc position (a moved one's
// move edit has it).
bool NativeRecordIs(int record, int handRecord, bool clone, unsigned int classCRC, const float at[3]);

// Each soldier's AI update, before it aims: refreshes whether the target is
// really visible and restarts the aim error after the target was hidden.
void NativeAISoldierUpdate(CAISoldierObject* ai);

// Once a frame, after every object's AI update: the squad director.
void NativeAIDirectorUpdate();

// GP9's squad AI, around CAIObject::ComputeAStarPath: the search starts
// (returns the cost limit to use, raised when its steps are priced), each
// step's extra cost (CSearchNode::Setup; added to its length), and the result.
float NativeAIPathBegin(CAIObject* ai, float maxCost);
// GP9's suppression: whether the soldier's scripts should be told it sees its
// target (CheckLineOfSightModeObject), while its aim goes to where the squad
// last saw him (NativeAIAdjustAim).
bool NativeAISuppressing(CAIObject* ai);
float NativeAIStepCost(const CPathNode* from, const CPathNode* to, float length);
void NativeAIPathEnd(CAIObject* ai, CSearchNodeList& path, bool reached);

// UpdateTargetPosition, once the aim point is filtered: leads a moving
// target and adds the error of soldiers without an attack token. `dt` is the
// time since the last update (seconds), `dist` the distance to the target.
void NativeAIAdjustAim(CAIObject* ai, float dt, float dist);

// Unfair AI: whether an enemy soldier's shot leaves without the weapon's
// spread (CWeapon::FireBullet).
bool NativeAIPerfectShot(ISceneNode* shooter);

// The damage of a hit (script event 0x2B) on `target` as Unfair AI's enemy
// soldiers take it: a third, for three times the health. Other targets and
// profiles keep it.
int NativeAIDamageTaken(ISceneNode* target, int damage);

// What a hit on `target`'s head multiplies its damage by: 3, or 1.5 on Unfair
// AI's enemy soldiers.
float NativeAIHeadShotScale(ISceneNode* target);

// Unfair AI: a bullet that doesn't kill an enemy fighting on a balcony is
// taken off his health here (true), not by his script, whose handler always
// stops him for its hit reaction. The other soldier scripts have a switch for
// that (SyncFlinch in Aim.cpp).
bool NativeAIShrugsOff(ISceneNode* target, int damage);

// The damage a bullet does to the player: twice on Unfair AI from an enemy
// soldier. D-Day's beach guns, which no soldier fires, keep theirs.
int NativeAIDamageDealt(ISceneNode* shooter, int damage);

// Whether a soldier should hold fire: a squadmate is in the line of fire.
bool NativeAIHoldFire(CAIObject* ai, const CVector3& from, const CVector3& to);

// CAISoldierObject::ChooseTarget: whether the current target keeps its
// preference (not when it is dead or has been out of sight for a while).
bool NativeAIKeepTarget(CAIObject* ai, CAIObject* target);

// Reaction delays (in frames) of target searches and heard sounds, scaled.
// (`ai` the reacting object: its rank's reactScale applies too.)
int NativeAIReactionFrames(CAIObject* ai, int frames);

// The radius of the "the player is right there" check (5 originally).
float NativeAIProximityRange();

// How many registrations a perception schedule polls at once (5 originally).
int NativeAIScheduleBatch(int original);

// Cover: picks a cover point of `type` against `threat` by score (replaces
// CAIFilterGlobal::ChooseCoverPointByType); the peek side to claim at a
// cover point and where to peek from; whether the target has been able to
// see the soldier at its cover for a while (time to move).
CCoverPoint* NativeAIChooseCover(const CAIFilterRealPosition& pos, const CAIFilterRealPosition* threat, int type,
                                 float maxDistSq, float maxThreatDistSq, CAIObject* ai);
int NativeAIChoosePeek(CAIObject* ai, CCoverPoint* cover, int original);
CAIFilterRealPosition NativeAIPeekLocation(CCoverPoint* cover, int type);
bool NativeAICoverExposed(CAIObject* ai, const CAIFilterRealPosition& spot);

// A path node position to run to, at least `dist` from `threat` (replaces
// the greedy walk of FindRunAwayPoint). False if there is none.
bool NativeAIFindRunAwayPoint(CAIObject* ai, const ISceneNode* threat, float dist, CAIFilterRealPosition* out);

// Grenades: the launch speed for a throw at the aim point, or -1 (replaces
// CAIObject::TestGrenadeShot); the launch slope (tan of the angle) the
// soldier's next grenade leaves at (0.577, 30 degrees, originally).
float NativeAITestGrenadeShot(CAIObject* ai);
float NativeAIGrenadeLaunchTan(ISceneNode* thrower);

// CAISoldierDoodad::FireAtCurrentTarget: true when the shot would throw a
// hand grenade (the weapon in hand) with almost no power. The soldier
// scripts fire guns with an accuracy of 0, so a gun's fire call made while
// the grenade is out for a throw would drop it at the soldier's feet as a
// live dud. The call is skipped; the throw's own call (its saved speed)
// still comes. Throw-backs of caught grenades (128) aren't affected.
class CWeapon;
bool NativeAISkipDudThrow(CAIObject* ai, CWeapon* weapon, float power);

// A thrown grenade's update: soldiers near where it will land are warned
// early. NativeAIGrenadeWarned tells CheckEnemies to skip the original
// warning once it comes to rest.
void NativeAIWatchGrenade(CThrownBullet* grenade);
bool NativeAIGrenadeWarned(CThrownBullet* grenade);

// A projectile's update: soldiers it passes close to hear where it came from.
void NativeAIBulletFlying(CProjectileBullet* bullet, float dt);

// Script decision bias: a soldier script's GetRandomInteger result or
// RegisterTimerEvent delay, adjusted by profile at the call sites listed in
// game/ai/enhanced/ScriptBias.cpp (found with tools/bsdis.py). Other calls
// keep their value.
int NativeAIScriptRandom(int lo, int hi, int value);
int NativeAIScriptTimer(int delay, int event);

// Rewritten (with or without the enhanced AI): an enemy's drop appears as it
// dies. AISetStatusVar marking a soldier dead calls NativeEnemyDied, which
// makes the drop at the soldier's death states that end in one
// (game/ai/enhanced/Drops.cpp); CreateDumpObject then skips it
// (NativeEnemyDropDone returns true once for that soldier).
void NativeEnemyDied(ISceneNode* self);
bool NativeEnemyDropDone(ISceneNode* self);

// Defined in bsmachin.cpp: the instruction (BIFNCALL) the running built-in
// was called from.
u32* NativeBSInstruction();

// Defined in AIObject.cpp: tells one object about a sound (as hearing it
// would, with the same event data), after `delay` frames.
void NativeAITellHeard(CAIObject* obj, const CAIFilterSoundInfo& info, int delay);

#endif
