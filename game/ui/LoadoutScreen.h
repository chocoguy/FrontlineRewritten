// The loadout (ROADMAP ME6): the two guns to start a stage with, picked on the
// briefings' paper from those unlocked (weapons/Loadout.h).
//
// It comes as a mission is about to start, whatever asked for that: a briefing's last
// page, or for 6_2, which has none, the menus (and the time of day, ui/TimeScreen.h,
// before it). It holds the mission back
// (GameMessage.cpp's GM_LOAD_MISSION and GM_KILL_SHELL) until the guns are picked, then
// asks for it again. Going back returns to what came before: the time of day, the briefing,
// or else the main menu.
#ifndef _GAME_LOADOUTSCREEN_H_
#define _GAME_LOADOUTSCREEN_H_

#include "ui/OwnScreens.h"

namespace loadoutscreen {

extern const ownscreens::Screen g_screen;

// Whether the stage has a loadout.
bool Has(int mission, int stage);
// GM_LOAD_MISSION with its values: true if it waits, and the screen is open.
bool Ask(int mission, int stage, int controller);

}  // namespace loadoutscreen

#endif
