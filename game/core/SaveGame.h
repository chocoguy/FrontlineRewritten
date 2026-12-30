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
struct SLevelStats;
namespace levelstate {
struct State;
}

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

// The autosave with a level under way (core/LevelState.h), and that level out
// of it (kMissing if it has none that can be started). The next autosave, once
// the stage is finished, has none.
frontline::save::Status AutosaveLevel(levelstate::State& level);
frontline::save::Status ReadLevel(levelstate::State& level);

// What was fired, hit and killed, in the section the archive is in.
void ShotStats(frontline::save::Archive& ar, SLevelStats& stats);

// A line at the top of the menus for a few seconds.
void Notify(const char* text);

// Whether the campaign has finished the stage.
bool Finished(int mission, int stage);
// A stage's title in the Mission Log ("Nijmegen Bridge").
const char* StageTitle(int mission, int stage);

// The options, now: a screen of ours changed them.
void SaveOptions();

// Each shell update, with the screen the menus show (-1 for none).
void Update(int screen, float frames);
// Before the shell gives way to a level.
void LeavingShell();
// The notice, if there's one, over the menus. Draws only.
void DrawNotice(CFont* font);

}  // namespace savegame

#endif
