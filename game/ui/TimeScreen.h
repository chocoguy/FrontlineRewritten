// Day or night (ROADMAP ME7): a stage that's been finished can be played again at the
// other time of day than its own, picked on the briefings' paper.
//
// It comes as a mission is about to start, before the loadout (ui/LoadoutScreen.h) and
// just as that does: it holds GM_LOAD_MISSION and GM_KILL_SHELL back
// (ui/GameMessage.cpp) until one is picked, then asks for the mission again. A stage
// that isn't finished yet, or has no other version (NativeOtherTime: 1_2 and 5_2, which
// never see the sky), goes on without it.
//
// The pick is for the stage about to load, and what's played after it is as on the disc
// again. The versions themselves are content/levels' (platform/src/overlay.h).
#ifndef _GAME_TIMESCREEN_H_
#define _GAME_TIMESCREEN_H_

#include "ui/OwnScreens.h"

namespace timescreen {

extern const ownscreens::Screen g_screen;

// Whether there's a time to pick for the stage.
bool Has(int mission, int stage);
// GM_LOAD_MISSION with its values: true if it waits, and the screen is open.
bool Ask(int mission, int stage, int controller);
// The loadout is left: true if this is what came before it, and it's open again.
bool Back();
// The mission starts: at the time that was picked, or its own.
void Start();

}  // namespace timescreen

#endif
