// The Save and Load screens (ROADMAP E3, docs/port/save-plan.md), in place of
// the disc's memory card ones: a list of saves, a question, a name to type.
// Text and button glyphs only, through ui/TextScreen.h.
//
// The menus open the disc's screens 16 and 17 from the Mission Log and after a
// stage; Take catches that. While one of ours is open the shell updates and
// draws it instead of the menus, which wait underneath. After saving or
// loading the main menu comes up, as on the disc; going back returns to the
// menu it was opened from.
#ifndef _GAME_SAVESCREENS_H_
#define _GAME_SAVESCREENS_H_

struct UISInfo_t;

namespace savescreens {

// A menu script loads `screen`: true if it's one of ours, which opens instead.
bool Take(UISInfo_t* ui, unsigned group, unsigned screen);
bool IsOpen();
void Update(float frames);
void Draw();
// The shell goes.
void Shutdown();

// A menu screen's own text, as it loads: "Continue without saving?" isn't true
// with an autosave; it asks before leaving for the War Room. Rewritten in
// place.
void Reword(char* text);

}  // namespace savescreens

#endif
