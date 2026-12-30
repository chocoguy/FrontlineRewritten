// The menu screens that are ours (ui/OwnScreens.h).
#include "ui/OwnScreens.h"

#include "player/InputManager.h"
#include "ui/ControlsScreen.h"
#include "ui/JournalScreen.h"
#include "ui/LoadoutScreen.h"
#include "ui/SaveScreens.h"
#include "ui/ShellMenu.h"
#include "ui/TextScreen.h"
#include "ui/TimeScreen.h"
#include "ui/studio/UIStudio.h"
#include "ui/studio/UISTypes.h"

namespace ownscreens {
namespace {

// (The loadout's opens over the journals', and gives way to them again; so does the time of day's.)
const Screen* const kScreens[] = {&loadoutscreen::g_screen, &timescreen::g_screen, &savescreens::g_screen,
                                  &journal::g_screen, &controls::g_screen};

const Screen* Open() {
    for (const Screen* screen : kScreens) {
        if (screen->isOpen()) {
            return screen;
        }
    }
    return nullptr;
}

}  // namespace

bool Pressed(int event) { return g_inputMgr.GetValueAnyPlayer(event); }

void Sound(int sound) { g_Shell.PlayShellSound(sound); }

void GoTo(int screen) {
    UISInfo_t* ui = g_Shell.m_studio.m_ui;
    UISLoadScreen(ui, 0, screen, 0, NULL);  // (nothing if it's there already)
    UISSetScreenActive(ui, 0, screen);
}

bool Take(UISInfo_t* ui, unsigned group, unsigned screen) {
    if (ui != g_Shell.m_studio.m_ui || group != 0) {
        return false;
    }
    const int opener = g_Shell.m_studio.ActiveScreen();
    for (const Screen* ours : kScreens) {
        if (ours->take(screen, opener < 0 ? (int)SCREEN_MAIN_MENU : opener)) {
            return true;
        }
    }
    return false;
}

bool IsOpen() { return Open() != nullptr; }

void Update(float frames) {
    if (const Screen* screen = Open()) {
        screen->update(frames);
    }
}

void Draw() {
    if (const Screen* screen = Open()) {
        screen->draw();
    }
}

void Shutdown() {
    for (const Screen* screen : kScreens) {
        screen->shutdown();
    }
    textscreen::ClosePainter();
}

}  // namespace ownscreens
