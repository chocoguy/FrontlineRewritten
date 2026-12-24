// The two guns picked before a stage (ROADMAP ME6), and which there are to pick from:
// the rules. The screen is ui/LoadoutScreen.h; Slots.cpp hands them over.
//
// A stage finished unlocks the guns it has (content/levels/guns.json's "unlocks"), so
// nothing about them is saved but the stages, and older saves count. A stage's own
// starting guns can always be picked for it, and the Carrot Rifle while its setting is
// on. The stages with a story start (6_1, 2_3, 4_1) have no loadout.
//
// What was picked is for the stage about to load, in this run of the game. The last
// choice is kept with the options, for the screen to start with.
//
// FRONTLINE_LOADOUT=14,20 (tests) gives those guns, by weapon type, to whatever stage is
// started, unlocked or not. A stage started without the menus has its own pair.
#ifndef _GAME_LOADOUT_H_
#define _GAME_LOADOUT_H_

#include "frontline/guns.h"

namespace loadout {

enum { kMaxGuns = 16 };

struct Gun {
    int type;
    const char* name;     // as on the HUD
    const char* picture;  // its ammo, in content/hud/overrides.json
    int rounds;           // it starts with: a quarter of the most
    bool issued;          // the stage's own
    bool open;
    int mission, stage;  // if it isn't: the first stage that unlocks it
};

struct Choice {
    int mission, stage;
    int count;
    Gun guns[kMaxGuns];         // the open ones first
    int picked[NATIVE_GUN_SLOTS];  // to start with, in `guns`; -1: nothing to put there
    int issued[NATIVE_GUN_SLOTS];  // the stage's own pair, likewise
};

// What there is to pick for the stage. False if it has no loadout.
bool For(int mission, int stage, Choice* choice);
// The last choice, for the next time the screen opens.
void Remember(const int types[NATIVE_GUN_SLOTS]);
// The guns for the stage that's loaded next, by type; the second may be -1.
void Pick(int mission, int stage, const int types[NATIVE_GUN_SLOTS]);
// slots::LevelStart: how many were picked for this stage; 0: it has its own.
int Picked(int mission, int stage, int types[NATIVE_GUN_SLOTS]);

// A quarter of the most rounds it has.
inline int StartRounds(int most) { return (most + 3) / 4; }

}  // namespace loadout

#endif
