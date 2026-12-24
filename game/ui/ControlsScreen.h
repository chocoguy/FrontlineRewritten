// The controls screen (docs/port/menu-plan.md, UI6), in place of the disc's
// pictures of a GameCube controller: every control with the keys or buttons it's
// bound to, for the device in use, and the game's switches. The bindings are the
// app's (frontline/controls.h). Without them the disc's screens stay.
#ifndef _GAME_CONTROLSSCREEN_H_
#define _GAME_CONTROLSSCREEN_H_

#include "ui/OwnScreens.h"

namespace controls {

extern const ownscreens::Screen g_screen;

}  // namespace controls

#endif
