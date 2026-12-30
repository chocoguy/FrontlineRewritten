// The "level" section of a save (ROADMAP E3, docs/port/save-plan.md): the
// player's part of a level being played, saved to a file and put back in a
// later run. It proves the format for checkpoints (GP15), which will add the
// enemies, doors and scripts; until then nothing in the game uses it but the
// developer switches below, and the level's scripts start over around the
// player.
//
// It goes through a State, never straight between the file and the game:
// Capture fills one in from the level, Fields writes and reads it, and Restore
// puts it into a level that has just loaded. So a bad file can't half-change
// the game.
//
// Developer switches (docs/port/save-plan.md):
// - FRONTLINE_LEVEL_SAVE=<seconds>: that far into each stage, autosave with a
//   level section, as soon as the player can be saved (CannotSave).
// - FRONTLINE_LEVEL_LOAD=1: a cold boot starts inside the autosave's level,
//   and names every value that didn't come back.
#ifndef _GAME_LEVELSTATE_H_
#define _GAME_LEVELSTATE_H_

#include "types.h"
#include "weapons/NewGuns.h"
#include "ui/ShellMenu.h"
#include "world/WorldObject.h"
#include "frontline/save.h"

namespace levelstate {

const int kMaxObjectives = 100;

struct Gun {
    int clip, reserve;
    bool there;    // the level has this gun
    bool carried;  // the player has it
};

struct Objective {
    int message;  // the user message it shows; -1 none
    bool done;
};

struct State {
    // What the level loads as.
    int mission, stage;
    int difficulty;
    u32 mods;  // 1 << NATIVE_MOD_*
    int time;  // of day: NATIVE_TIME_*
    CWorldObject::SCompartmentSet compartments;  // the last loader's: all are loaded, a few stages show by it

    int speechBank;  // the Load<n>.abk the enemies shout from, 0 none

    CVector3 position;  // the feet
    float yaw, pitch;
    float eyeHeight;
    bool crouched;
    int health;
    int gun;  // in hand, by EWeaponTypes; -1 none
    Gun guns[newguns::kSlots];

    Objective objectives[kMaxObjectives];
    int highestObjective;
    int objectivesDone;
    SLevelStats stats;
};

// Why the level can't be saved right now ("on a ladder"), or NULL: the player
// is somewhere a State doesn't describe, or won't be for long.
const char* CannotSave();
void Capture(State& state);
// Writes or reads the section. Reading: false if there's none, or it lacks
// what a level can't start without.
bool Fields(frontline::save::Archive& ar, State& state);

// main, on a cold boot: the stage to start in, if FRONTLINE_LEVEL_LOAD asks
// for it and the autosave has a level.
bool Resume(int* mission, int* stage, int* difficulty);
// Gameloop_Init, once the world is there: the set to start with. `start`, unless
// resuming from a save with four this level has.
const CWorldObject::SCompartmentSet& Compartments(const CWorldObject::SCompartmentSet& start);
// main, once the level has loaded and its results are cleared: puts the rest
// back, if resuming.
void Restore();
// Each played frame of a level, after its update: the developer switches.
void Tick(float dt);
// Seconds of the level played, by which the test switches run.
float Seconds();

}  // namespace levelstate

#endif
