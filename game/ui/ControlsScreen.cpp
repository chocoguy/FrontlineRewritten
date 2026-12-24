// The controls screen (ui/ControlsScreen.h).
#include "ui/ControlsScreen.h"

#include <stdio.h>
#include <string.h>

#include "core/SaveGame.h"
#include "frontline/controls.h"
#include "frontline/hooks.h"
#include "ui/ShellMenu.h"
#include "ui/TextScreen.h"

using namespace ownscreens;
using namespace textscreen;

namespace controls {
namespace {

const int SCREEN_CONTROLLER = 11;  // the disc's (ui/studio/ShellGroup.cpp)

// Under the controls: the switches, in SetupControllerOptionsSettings' order, and
// one more row.
const char* const kSwitches[] = {"Invert-Y", "Crosshair", "Vibration", "Grenade Cook"};
enum { INVERT, NUM_SWITCHES = 4, RESET = NUM_SWITCHES, NUM_OTHERS };

const int VISIBLE_ROWS = 9;
const float FIRST_ROW = 90.0f, ROW_PITCH = 27.0f;
const float kSlots[NATIVE_CONTROL_SLOTS] = {236.0f, 390.0f};
const float SLOT_WIDTH = 146.0f;
const float STATUS_MIDDLE = 330.0f, STATUS_TOP = 344.0f;  // right of the bank note
const float PATIENCE = 5.0f * 60.0f;  // frames to wait for a controller's button

bool s_open;
int s_opener;
int s_device;
NativeControl s_controls[NATIVE_MAX_CONTROLS];
int s_count;
int s_row, s_top, s_slot;
bool s_sure;       // "Reset" was picked once
float s_waited;    // frames since a key or button was asked for
TextScreen s_screen;

// The device used last, unless there's nothing to show for it.
void ReadControls() {
    const int device = NativePromptDevice();
    int count = NativeControls(device, s_controls);
    s_device = device;
    if (count == 0) {
        s_device = device == NATIVE_DEVICE_KEYBOARD ? NATIVE_DEVICE_CONTROLLER : NATIVE_DEVICE_KEYBOARD;
        count = NativeControls(s_device, s_controls);
    }
    if (count != s_count) {
        // The other device's: the rows aren't the same ones.
        s_count = count;
        s_row = s_top = s_slot = 0;
        s_sure = false;
    }
}

void ReadSwitches(int on[NUM_SWITCHES]) {
    g_Shell.PassControllerOptionsSettingToIStudio(on);
    if (s_device == NATIVE_DEVICE_KEYBOARD) {
        on[INVERT] = NativeMouseInverted();
    }
}

void Flip(int which) {
    int on[NUM_SWITCHES];
    if (which == INVERT && s_device == NATIVE_DEVICE_KEYBOARD) {
        NativeInvertMouse(!NativeMouseInverted());
        return;
    }
    g_Shell.PassControllerOptionsSettingToIStudio(on);
    on[which] = on[which] == 0;
    g_Shell.SetupControllerOptionsSettings(on);
}

// ---- What's on the screen

// A key's or button's name, in the room there is: "Left Mouse Button" without its
// last word.
const char* ShortName(const char* name) {
    static char out[NATIVE_CONTROL_NAME];
    snprintf(out, sizeof(out), "%s", name[0] != 0 ? name : "-");
    char* mouse = strstr(out, " Mouse Button");
    if (mouse != NULL) {
        mouse[strlen(" Mouse")] = 0;
    }
    return out;
}

void Show(bool waiting) {
    s_screen.Clear();
    s_screen.Text(STYLE_TITLE, TINT_NORMAL, ALIGN_LEFT, PAPER_LEFT, 48.0f, "Controls");
    s_screen.Text(STYLE_DETAIL, TINT_DIM, ALIGN_RIGHT, PAPER_RIGHT, 56.0f,
                  s_device == NATIVE_DEVICE_KEYBOARD ? "Keyboard and mouse" : "Controller");
    int on[NUM_SWITCHES];
    ReadSwitches(on);
    const int rows = s_count + NUM_OTHERS;
    for (int row = s_top; row < rows && row < s_top + VISIBLE_ROWS; row++) {
        const float y = FIRST_ROW + (row - s_top) * ROW_PITCH;
        const bool picked = row == s_row;
        const Tint tint = picked ? TINT_SELECTED : TINT_NORMAL;
        const int other = row - s_count;
        if (other == RESET) {
            s_screen.Text(STYLE_ROW, tint, ALIGN_LEFT, PAPER_LEFT, y, "Reset to defaults");
        } else if (other >= 0) {
            s_screen.Text(STYLE_ROW, tint, ALIGN_LEFT, PAPER_LEFT, y, kSwitches[other]);
            s_screen.Text(STYLE_ROW, tint, ALIGN_LEFT, kSlots[0], y, on[other] ? "On" : "Off");
        } else {
            s_screen.Text(STYLE_ROW, tint, ALIGN_LEFT, PAPER_LEFT, y, s_controls[row].name, kSlots[0] - PAPER_LEFT - 8);
            for (int slot = 0; slot < NATIVE_CONTROL_SLOTS; slot++) {
                const bool here = picked && slot == s_slot;
                s_screen.Text(STYLE_ROW, here ? TINT_SELECTED : picked ? TINT_NORMAL : TINT_DIM, ALIGN_LEFT,
                              kSlots[slot], y, here && waiting ? "Press..." : ShortName(s_controls[row].bound[slot]), SLOT_WIDTH);
            }
        }
    }

    char status[NATIVE_CONTROL_NOTE];
    NativeControlNote(status);
    if (waiting) {
        snprintf(status, sizeof(status), "%s",
                 s_device == NATIVE_DEVICE_KEYBOARD ? "Press a key or mouse button. Esc leaves it as it was."
                                                    : "Press a button, or wait to leave it as it was.");
    } else if (s_sure) {
        snprintf(status, sizeof(status), "%s", "Select it again to reset every control on this list.");
    } else if (status[0] == 0) {
        snprintf(status, sizeof(status), "%d of %d", s_row + 1, rows);
    }
    s_screen.Text(STYLE_DETAIL, TINT_DIM, ALIGN_CENTER, STATUS_MIDDLE, STATUS_TOP, status, 400.0f);
    if (waiting) {
        return;
    }
    s_screen.Hint(GLYPH_DPAD, "Browse");
    s_screen.Hint(GLYPH_A, "Change");
    if (s_row < s_count && s_controls[s_row].bound[s_slot][0] != 0) {
        s_screen.Hint(GLYPH_X, "Clear");
    }
    s_screen.Hint(GLYPH_B, "Go back");
}

// ---- Updates

void Browse() {
    const int rows = s_count + NUM_OTHERS;
    const int vertical = (Pressed(DOWN) ? 1 : 0) - (Pressed(UP) ? 1 : 0);
    if (vertical != 0) {
        s_row = (s_row + vertical + rows) % rows;
        s_sure = false;
        Sound(SOUND_MOVE);
    }
    s_top = s_row < s_top ? s_row : s_row >= s_top + VISIBLE_ROWS ? s_row - VISIBLE_ROWS + 1 : s_top;

    const int other = s_row - s_count;
    if (Pressed(LEFT) || Pressed(RIGHT)) {
        if (other < 0) {
            s_slot = (s_slot + 1) % NATIVE_CONTROL_SLOTS;
            Sound(SOUND_MOVE);
        } else if (other < NUM_SWITCHES) {
            Flip(other);
            Sound(SOUND_MOVE);
        }
    }
    if (Pressed(X) && other < 0 && s_controls[s_row].bound[s_slot][0] != 0) {
        NativeControlClear(s_device, s_row, s_slot);
        Sound(SOUND_SELECT);
    }
    if (Pressed(A) || Pressed(START)) {
        Sound(SOUND_SELECT);
        if (other < 0) {
            NativeControlAsk(s_device, s_row, s_slot);
            s_waited = 0.0f;
        } else if (other < NUM_SWITCHES) {
            Flip(other);
        } else if (s_sure) {
            NativeControlReset(s_device);
            s_sure = false;
        } else {
            s_sure = true;
        }
    }
}

bool TakeScreen(unsigned screen, int opener) {
    if (screen != SCREEN_CONTROLLER || !NativeControlsReady()) {
        return false;
    }
    s_open = true;
    s_opener = opener;
    s_count = 0;
    ReadControls();
    s_screen.Clear();
    return true;
}

bool IsControlsOpen() { return s_open; }

void UpdateControls(float frames) {
    if (NativeControlWaiting()) {
        s_waited += frames;
        // (What's being set gives the game no presses: these are the other device's.)
        if (Pressed(B) || (s_device == NATIVE_DEVICE_CONTROLLER && s_waited > PATIENCE)) {
            s_waited = 0.0f;
            NativeControlCancel();
        }
    } else {
        ReadControls();
        if (Pressed(B)) {
            Sound(SOUND_BACK);
            s_open = false;
            savegame::SaveOptions();
            GoTo(s_opener);
            return;
        }
        Browse();
    }
    Show(NativeControlWaiting() != 0);
}

void DrawControls() { s_screen.Draw(ShellPainter()); }

void CloseControls() {
    if (s_open && NativeControlWaiting()) {
        NativeControlCancel();
    }
    s_open = false;
}

}  // namespace

const Screen g_screen = {TakeScreen, IsControlsOpen, UpdateControls, DrawControls, CloseControls};

}  // namespace controls
