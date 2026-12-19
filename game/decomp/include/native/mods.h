// Native build only: Rewritten's mods (ROADMAP Phase 4), implemented in
// FrontlineRewritten's game/native/mods/.
//
// A mod is a change to the game the player turns on in the app's Mods list.
// The catalog (names and descriptions) is the platform's (platform/src/
// mods.cpp); NativeMods says which are on. The game takes the app's choice
// the first time it asks after booting, so it holds for the whole level (a
// new level is a new boot). Mods are Rewritten single player only; Classic
// and multiplayer never see them.
#ifndef _NATIVE_MODS_H_
#define _NATIVE_MODS_H_

#ifdef FRONTLINE_NATIVE

#ifdef __cplusplus
extern "C" {
#endif

// The mods, as bits of NativeMods. The platform's catalog lists them in
// this order.
enum {
    NATIVE_MOD_ENEMY_KNIVES,  // enemies throw knives instead of shooting
    NATIVE_MOD_FIST_FIGHTERS,  // enemies charge and punch instead of shooting
    NATIVE_MOD_FLYING,         // the player flies
    NATIVE_MOD_IGNORE_PLAYER,  // enemies never target or hear the player
    NATIVE_NUM_MODS,
};

// Provided by the platform: the mods the app has on now (1 << NATIVE_MOD_*),
// 0 in Classic. FRONTLINE_MODS=<key>,<key> overrides the app's choice.
unsigned int NativeMods(void);

#ifdef __cplusplus
}
#endif

class CAIObject;
class CAISoldierObject;
class CAnimObject;
class CPlayerObject;

// CAISoldierDoodad::FireAtCurrentTarget and FireMMGAtCurrentTarget: whether
// the soldier of `ai` holds its fire (the shot is dropped). `bullets`: the
// shot is a gun's (not a grenade's).
bool NativeModHoldFire(CAIObject* ai, bool bullets);

// CAISoldierObject::Update, each frame.
void NativeModSoldierUpdate(CAISoldierObject* ai);

// The soldier scripts' PlayAnimation, PlayLocomotion and
// PlayAnimationNoTranslation: whether `obj`'s request to play `state` is
// ignored (a mod is animating it).
bool NativeModBlockAnimation(CAnimObject* obj, int state);

// GetRandomInteger and RegisterTimerEvent: the result a mod gives the
// running script instead (`value`, `delay` when none).
int NativeModScriptRandom(int lo, int hi, int value);
int NativeModScriptTimer(int delay, int event);

// CAIFilterGlobal::ChooseCoverPointByType and GetClosestUsableCoverPoint:
// whether `ai` finds no cover at all.
bool NativeModNoCover(CAIObject* ai);

// Whether `ai` ignores `other` altogether: never targets it and never hears
// it. CAIObject::SetTarget, the soldiers' and tanks' ChooseTarget, and the
// sounds AI objects hear (PropagateSoundToAllObjects, NativeAITellHeard).
bool NativeModIgnores(const CAIObject* ai, const CAIObject* other);

// CPlayerObject::BeginUpdate, after gravity and falling damage: whether the
// player is flying this frame. If so, a mod has set its velocity, cleared
// its fall, and the frame takes no jump. `grounded`: ground under the feet;
// `jump`: Jump pressed this frame (and taken by nothing else).
bool NativeModPlayerFly(CPlayerObject* player, float dt, bool grounded, bool jump);

#endif

#endif
