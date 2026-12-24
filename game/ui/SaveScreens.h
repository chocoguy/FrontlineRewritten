// The Save and Load screens (ROADMAP E3, docs/port/save-plan.md), in place of
// the disc's memory card ones: a list of saves, a question, a name to type.
// Text and button glyphs only, through ui/TextScreen.h.
//
// The menus open the disc's screens 16 and 17 from the Mission Log and after a
// stage, and get these (ui/OwnScreens.h). After saving or loading the main menu
// comes up, as on the disc; going back returns to the menu it was opened from.
#ifndef _GAME_SAVESCREENS_H_
#define _GAME_SAVESCREENS_H_

#include "ui/OwnScreens.h"

namespace savescreens {

extern const ownscreens::Screen g_screen;

// A menu screen's own text, as it loads: "Continue without saving?" isn't true
// with an autosave; it asks before leaving for the War Room. Nor is what the
// difficulties say of healing. Rewritten in place.
void Reword(char* text);

}  // namespace savescreens

#endif
