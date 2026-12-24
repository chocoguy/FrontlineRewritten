// The player's guns by stage (ROADMAP GPM9, ME6): content/levels/guns.json, read by
// platform/src/guns.mm. The game uses it in weapons/Slots.cpp and Loadout.cpp;
// tools/gun_survey.py checks it against the disc.
#ifndef FRONTLINE_GUNS_H
#define FRONTLINE_GUNS_H

#ifdef __cplusplus
extern "C" {
#endif

enum { NATIVE_GUN_SLOTS = 2, NATIVE_MAX_LEAST = 4, NATIVE_MAX_SKIPPED = 32, NATIVE_MAX_BORROWED = 8,
       NATIVE_MAX_GUN_TYPES = 64, NATIVE_MAX_CRATES = 32, NATIVE_MAX_UNLOCKS = 16 };

typedef struct {
    int type;  // the player's weapon type
    int rounds;
} NativeGunRounds;

typedef struct {
    int type;
    int mission, stage;  // whose it is
} NativeBorrowedGun;

typedef struct {
    int story;  // the stage's own start, with what was carried from the one before
    // Else the guns it starts with, the first in hand, and the records of the
    // disc's starting guns and their ammo, which aren't made.
    int numStart, start[NATIVE_GUN_SLOTS];
    int numSkipped, skipped[NATIVE_MAX_SKIPPED];
    // A story start's: the rounds a gun has at least.
    int numLeast;
    NativeGunRounds least[NATIVE_MAX_LEAST];
    // The guns its enemies carry and it hasn't got for the player.
    int numBorrowed;
    NativeBorrowedGun borrowed[NATIVE_MAX_BORROWED];
    // Its own guns whose textures its pack hasn't got (2_3's P38 and Panzerschreck):
    // drawn as that stage's.
    int numLooks;
    NativeBorrowedGun looks[NATIVE_MAX_BORROWED];
    // What finishing it unlocks for the loadouts: every gun it has for the player, and in
    // 1_1 the Kar98k.
    int numUnlocks, unlocks[NATIVE_MAX_UNLOCKS];
    // For every stage: the player's gun that each enemy gun is (-1: none), and the
    // rounds in one an enemy leaves, by the player's gun.
    int enemyGuns[NATIVE_MAX_GUN_TYPES], rounds[NATIVE_MAX_GUN_TYPES];
    // The most rounds a gun has in reserve (0: not one of the player's), and the stage
    // that lends it (its mission 0: none does).
    int most[NATIVE_MAX_GUN_TYPES];
    NativeBorrowedGun donors[NATIVE_MAX_GUN_TYPES];
} NativeStageGuns;

// 0, having said why, without the file or the stage in it.
int NativeGunsFor(int mission, int stage, NativeStageGuns* guns);
// The same for a stage that isn't being played (the loadout screen's): NativeCrates stay.
int NativeGunsIn(int mission, int stage, NativeStageGuns* guns);

// The ammo crates of the stage NativeGunsFor read last, as the editor has them now: how
// many. `version` is another number each time they change, never 0.
typedef struct {
    float at[3];  // its foot's middle; it goes down (or up) to a floor that's not about there
    float yaw;    // degrees
} NativeCrate;
int NativeCrates(NativeCrate crates[NATIVE_MAX_CRATES], unsigned* version);

#ifdef __cplusplus
}
#endif

#endif
