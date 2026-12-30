// The menu screens that are ours, in place of the disc's: Save and Load
// (ui/SaveScreens.h), the briefings' journals (ui/JournalScreen.h) and the controls
// (ui/ControlsScreen.h). The disc hasn't got the time of day (ui/TimeScreen.h) and the
// loadout (ui/LoadoutScreen.h): they open as a mission is about to start.
//
// The menus' scripts load a screen by its number, and Take catches ours. While one
// is open the shell updates and draws it instead of the menus, which wait
// underneath. Closing it goes to a menu screen (GoTo) or into a mission.
#ifndef _GAME_OWNSCREENS_H_
#define _GAME_OWNSCREENS_H_

struct UISInfo_t;

namespace ownscreens {

// The shell's screens (ui/studio/ShellGroup.cpp).
enum { SCREEN_MAIN_MENU = 0, SCREEN_LOAD = 16, SCREEN_SAVE = 17 };
// The menus' buttons (CInputManager): events that are set on a press only.
enum { START = 0x79, UP = 0x7B, DOWN = 0x7C, LEFT = 0x7D, RIGHT = 0x7E, B = 0x7F, A = 0x80, X = 0x82 };
// Their sounds.
enum { SOUND_MOVE = 0, SOUND_SELECT = 1, SOUND_BACK = 2 };

bool Pressed(int event);
void Sound(int sound);

// One of ours. `take`: opens for the shell's `screen` if it's the one for it, from
// the menu screen `opener`.
struct Screen {
    bool (*take)(unsigned screen, int opener);
    bool (*isOpen)();
    void (*update)(float frames);
    void (*draw)();
    void (*shutdown)();
};

// Shows the shell's menu screen `screen`.
void GoTo(int screen);

// A menu script loads `screen`: true if one of ours opens instead.
bool Take(UISInfo_t* ui, unsigned group, unsigned screen);
bool IsOpen();
void Update(float frames);
void Draw();
// The shell goes.
void Shutdown();

}  // namespace ownscreens

#endif
