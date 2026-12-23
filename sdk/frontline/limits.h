// The game's object limits, raised above the GameCube's for bigger battles
// (ROADMAP GP2; docs/port/editor-status.md "E3"). The larger pools change
// nothing until a level uses the room. How many soldiers may be alive at once
// stays the level's own number unless a level overlay raises it
// (NativeMaxActiveSoldiers).
#ifndef _NATIVE_LIMITS_H_
#define _NATIVE_LIMITS_H_

#ifdef __cplusplus
extern "C" {
#endif

// Live soldiers and tanks at once: the actor pool (GameCube: 25) and the
// animated object factory's slots beyond the GameCube's 26.
#define NATIVE_MAX_ACTORS 160

// Placed objects a level may have, clones included (GameCube: 2000).
#define NATIVE_MAX_TRIGGERS 4096

// Plain props alive at once, on top of the level's own number (GameCube: 170 in
// all). No stage places more than 300, but their scripts make them as the
// player comes near: someone who flies wakes them all, and running out crashed.
#define NATIVE_EXTRA_PROPS 512

// Everything in the scene at once: props, characters, bullets (GameCube: 250).
#define NATIVE_MAX_SCENE_NODES 2048

// Script objects (GameCube: 0x370) and the script instance pools' elements
// (GameCube: 800 small, 50 medium, 30 large).
#define NATIVE_MAX_SCRIPT_OBJECTS 0x1000
#define NATIVE_SCRIPT_POOL_SMALL 4000
#define NATIVE_SCRIPT_POOL_MEDIUM 400
#define NATIVE_SCRIPT_POOL_LARGE 400

// Animated lights placed in the level (GameCube: 10), and those made on
// demand by id (muzzle flashes and the like; GameCube: 10).
#define NATIVE_MAX_ANIM_LIGHTS 64

// The script system's own pools (pending events and their memory blocks,
// timers, schedules, message registrations), natively this many times the
// GameCube's: each soldier's script uses its share of them.
#define NATIVE_SCRIPT_SCALE 8

// Platform (platform/src/overlay.mm): how many soldiers stage
// <mission>_<stage> lets be alive at once: the level's own `levelValue`, or in
// Rewritten its overlay's "maxActiveSoldiers" (at most NATIVE_MAX_ACTORS).
int NativeMaxActiveSoldiers(int mission, int stage, int levelValue);

// Game: how full the pools are (for the level editor's Limits panel).
// Each returns the elements in use and sets *capacity.
int NativeActorPoolUse(int* capacity);         // objcreate.cpp
int NativeScriptObjectUse(int* capacity);      // bsobject.cpp
int NativeScriptPoolUse(int pool, int* capacity);  // bsutil.cpp, pool 0-2
int NativeLevelMaxActiveSoldiers(void);        // objcreate.cpp: the level's own number
int NativeAnimLightUse(int* capacity);         // light.cpp: placed animated lights

#ifdef __cplusplus
}
#endif

#endif
