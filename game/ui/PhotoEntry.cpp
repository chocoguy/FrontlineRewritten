// PHOTO MODE on the pause menu (ui/PhotoEntry.h).
#include "ui/PhotoEntry.h"

#include <string.h>

#include "frontline/hooks.h"
#include "math/MatrixStack.h"
#include "player/InputManager.h"
#include "render/Font.h"
#include "ui/FreeCamera.h"
#include "ui/GameMessage.h"
#include "ui/Pause.h"
#include "ui/ShellMenu.h"
#include "ui/studio/ExportDefs.h"
#include "ui/studio/IStudio.h"
#include "ui/studio/TextControl.h"
#include "ui/studio/UISTypes.h"
#include "ui/studio/UISUtils.h"
#include "ui/studio/UIStudio.h"

namespace photoentry {
namespace {

// PauseScr.SCR: its number, and its two entries' controls.
const int kScreen = 1, kContinue = 2, kQuit = 3;
// The menus' buttons, as the scripts number them (from event 0x79).
enum { LEFT = 4, RIGHT = 5, A = 7, FIRST_ANALOG = 16 };
const u32 kMoves = 1 << LEFT | 1 << RIGHT | 0xF << FIRST_ANALOG;
const int kSoundMove = 1, kSoundPick = 0;  // the script's
// In the middle of the room between the two, on their line.
const float kMiddle = 340.0f, kTop = 358.25f;
const float kSteady[4] = {1.0f, 1.0f, 1.0f, 1.0f}, kNothing[4] = {0.0f, 0.0f, 0.0f, 0.0f};

// The script moves with left and right, stops at the ends, and is on CONTINUE when the
// menu opens and after a question.
bool s_onQuit;
bool s_picked;  // ours, whichever the script is on
bool s_pushed;  // the stick, since it was last let go

UISControl_t* Control(IStudio& studio, int index) {
    UISInfo_t* ui = studio.m_ui;
    const u32 screen = ui != NULL ? UISFindScreen(ui, 0, kScreen) : (u32)-1;
    if (ui == NULL || screen >= ui->numScreens || (u32)index >= ui->screens[screen].data->numControls) {
        return NULL;
    }
    return &ui->screens[screen].data->controls[index];
}

// The one the script is on.
const UISControlInfo_t* Picked(IStudio& studio) {
    const UISControl_t* control = Control(studio, s_onQuit ? kQuit : kContinue);
    return control != NULL ? (const UISControlInfo_t*)control->info : NULL;
}

// The entry's text, as it's drawn.
const TibTextGraphicDataT* Text(IStudio& studio) {
    const UISControl_t* control = Control(studio, kContinue);
    if (control == NULL || control->numLists == 0) {
        return NULL;
    }
    const UISControlList_t* list = control->lists[0];
    for (u32 i = 0; i < list->numEntries; i++) {
        const UISListEntry_t& entry = list->entries[i];
        if (entry.type == 7) {
            return ADDR_TO_PTR(const TibTextGraphicDataT, entry.data);
        }
    }
    return NULL;
}

int Port() { return g_PauseScreenLockedController >= 0 ? g_PauseScreenLockedController : 0; }

bool Pressed(int button) { return g_inputMgr.GetValue(Port(), 0x79 + button) != 0; }

void Send(u32 message, u32 param) {
    UISParam_t params[1], result;
    params[0].value = param;
    GameMessage(message, 0, 0, 1, params, &result);
}

// -1 to the left, 1 to the right.
int Move() {
    int move = (Pressed(RIGHT) ? 1 : 0) - (Pressed(LEFT) ? 1 : 0);
    if (const CDeviceState* pad = g_inputMgr.GetDeviceState(Port())) {
        const int x = pad->analog[ANALOG_STICK_X] - 128;
        const bool pushed = x > 70 || x < -70;
        if (pushed && !s_pushed && move == 0) {
            move = x > 0 ? 1 : -1;
        }
        s_pushed = pushed || (s_pushed && (x > 40 || x < -40));
    }
    return move;
}

bool Offered() { return !g_bInMultiplayerMode && NativeFreeCameraOffered(); }

}  // namespace

void Open() {
    s_onQuit = false;
    s_picked = false;
    s_pushed = true;
}

u32 Update(IStudio& studio, bool shown) {
    if (!Offered() || !shown || Control(studio, kQuit) == NULL) {
        Open();
        return 0;
    }
    if (const int move = Move()) {
        // From left to right: CONTINUE, ours, QUIT.
        const int from = s_picked ? 0 : s_onQuit ? 1 : -1;
        const int to = from + move;
        if (to == 0) {
            s_picked = true;
            Send(0x212, kSoundMove);
        } else if (to == 1 || to == -1) {
            s_picked = false;
            if (s_onQuit != (to == 1)) {
                s_onQuit = to == 1;
                studio.Press(Port(), s_onQuit ? RIGHT : LEFT);  // (with its sound)
            } else {
                Send(0x212, kSoundMove);
            }
        }
    } else if (s_picked && Pressed(A)) {
        Send(0x212, kSoundPick);
        freecamera::Set(freecamera::PHOTO);
    }
    // (A on ours isn't for the script. Start goes on with the game from any.)
    return kMoves | (s_picked ? 1 << A : 0);
}

void BeginDraw(IStudio& studio, bool shown) { g_uisSteady = shown && s_picked ? Picked(studio) : NULL; }

void EndDraw(IStudio& studio, bool shown) {
    g_uisSteady = NULL;
    const TibTextGraphicDataT* like = shown && Offered() ? Text(studio) : NULL;
    const UISControlInfo_t* picked = Picked(studio);
    if (like == NULL || like->library < 0 || picked == NULL) {
        return;
    }
    static char s_label[] = "PHOTO MODE";
    static UISString_t s_string;
    s_string.maxLength = sizeof(s_label) - 1;
    s_string.text = s_label;
    TibTextGraphicDataT text = *like;
    text.string = &s_string;
    CFont* font = (CFont*)LibraryInfo[text.library].images[text.fontIndex];
    font->SetScale(1.0f, 1.0f);
    float x, y, width, height;
    font->Measure(s_label, &x, &y, &width, &height);
    text.x = kMiddle - 0.5f * width;
    text.y = kTop + like->y;
    const float* mul = s_picked ? picked->colorMul : kSteady;
    const float* add = s_picked ? picked->colorAdd : kNothing;
    g_matStack->Ident();
    UISSetColorMultipler(mul[0], mul[1], mul[2], mul[3]);
    UISSetColorAdditive(add[0], add[1], add[2], add[3]);
    TibTextDraw(&text);
    UISSetColorMultipler(1.0f, 1.0f, 1.0f, 1.0f);
    UISSetColorAdditive(0.0f, 0.0f, 0.0f, 0.0f);
}

}  // namespace photoentry
