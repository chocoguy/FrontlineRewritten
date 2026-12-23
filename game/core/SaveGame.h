// What the game saves (ROADMAP E3, docs/port/save-plan.md): the campaign, in
// the autosave and the manual saves, and the options, shared by all of them.
// The files are the platform's (frontline/save.h); this says what goes in them
// and when they're written.
//
// The autosave is written on the first shell update after a stage is finished,
// and again once the results screen has counted its stars, medals and records
// (they're only added there). The options are written when a menu screen gives
// way to another, and before a level loads; the platform leaves the file alone
// when nothing changed.
#ifndef _GAME_SAVEGAME_H_
#define _GAME_SAVEGAME_H_

#include "frontline/save.h"

class CFont;

namespace savegame {

// A cold boot: the options, then the autosave, into the shell. A save that
// can't be used shows a line on the menu.
void Boot();

// The campaign got somewhere: autosave at the next Update.
void AutosaveSoon();

// The Save and Load screens' (ui/SaveScreens.h): the campaign into a manual
// save (`id` empty for a new one, which it gets), or out of any save.
frontline::save::Status Save(char (&id)[frontline::save::kIdSize], const char* name);
frontline::save::Status Load(const char* id);

// A line at the top of the menus for a few seconds.
void Notify(const char* text);

// A stage's title in the Mission Log ("Nijmegen Bridge").
const char* StageTitle(int mission, int stage);

// Each shell update, with the screen the menus show (-1 for none).
void Update(int screen, float frames);
// Before the shell gives way to a level.
void LeavingShell();
// The notice, if there's one, over the menus. Draws only.
void DrawNotice(CFont* font);

// The options from their file again (after something set them that doesn't
// decide them, such as a memory card save).
void ReloadOptions();

}  // namespace savegame

#endif
