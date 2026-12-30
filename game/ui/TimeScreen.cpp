// The day or night screen (ui/TimeScreen.h).
#include "ui/TimeScreen.h"

#include "core/SaveGame.h"
#include "frontline/hooks.h"
#include "ui/GameMessage.h"
#include "ui/JournalScreen.h"
#include "ui/LoadoutScreen.h"
#include "ui/TextScreen.h"
#include "ui/studio/UISTypes.h"

using namespace ownscreens;
using namespace textscreen;

namespace timescreen {
namespace {

// Places: each time's lines hang from its top, as the loadout's guns do.
const float kTitle = 48.0f, kFirst = 112.0f, kPitch = 104.0f;
const float kPicture = 112.0f, kPictureHeight = 68.0f;  // its middle, across
const float kText = 176.0f, kName = 8.0f, kNote = 42.0f;

enum { DAY, NIGHT, NUM_TIMES };
const struct {
    int time;
    const char* name;
    const char* picture;  // in content/hud/overrides.json
    const char* again;    // for a stage that's at the other time on the disc
} kTimes[NUM_TIMES] = {
    {NATIVE_TIME_DAY, "Day", "sun", "The same mission, by daylight"},
    {NATIVE_TIME_NIGHT, "Night", "moon", "The same mission, after dark"},
};

enum { CLOSED, OPEN, PICKED } s_state;  // PICKED: until the mission starts
int s_mission, s_stage, s_controller;
int s_own;     // the disc's time, of kTimes
int s_choice;  // the one that's marked
TextScreen s_screen;

void Show() {
    s_screen.Clear();
    s_screen.Text(STYLE_TITLE, TINT_NORMAL, ALIGN_LEFT, PAPER_LEFT, kTitle, "Time of Day");
    s_screen.Text(STYLE_DETAIL, TINT_DIM, ALIGN_RIGHT, PAPER_RIGHT, kTitle + 8.0f,
                  savegame::StageTitle(s_mission, s_stage));
    for (int i = 0; i < NUM_TIMES; i++) {
        const float top = kFirst + i * kPitch;
        s_screen.Picture(kTimes[i].picture, i == s_choice ? TINT_NORMAL : TINT_FAINT, kPicture, top, kPictureHeight);
        s_screen.Text(STYLE_TITLE, i == s_choice ? TINT_SELECTED : TINT_NORMAL, ALIGN_LEFT, kText, top + kName,
                      kTimes[i].name);
        s_screen.Text(STYLE_DETAIL, TINT_DIM, ALIGN_LEFT, kText, top + kNote,
                      i == s_own ? "As you played it first" : kTimes[i].again);
    }
    s_screen.Hint(GLYPH_DPAD, "Browse");
    s_screen.Hint(GLYPH_A, loadoutscreen::Has(s_mission, s_stage) ? "Loadout" : "Begin");
    s_screen.Hint(GLYPH_B, "Go back");
}

void Pick() {
    Sound(SOUND_SELECT);
    s_state = PICKED;
    UISParam_t params[3], result;
    params[0].value = s_mission;
    params[1].value = s_stage;
    params[2].value = s_controller;
    GameMessage(0x82, 0, 0, 3, params, &result);  // GM_LOAD_MISSION
    if (loadoutscreen::g_screen.isOpen()) {
        return;  // (it starts the mission)
    }
    journal::g_screen.shutdown();            // (if it came from there)
    GameMessage(0, 0, 0, 0, NULL, &result);  // GM_KILL_SHELL
}

bool TakeScreen(unsigned, int) { return false; }  // (no screen of the disc's)

bool IsTimeOpen() { return s_state == OPEN; }

void UpdateTime(float) {
    if (Pressed(START) || Pressed(A)) {
        Pick();
        return;
    }
    if (Pressed(B)) {
        Sound(SOUND_BACK);
        s_state = CLOSED;
        if (!journal::g_screen.isOpen()) {
            GoTo(SCREEN_MAIN_MENU);
        }
        return;
    }
    if (Pressed(UP) || Pressed(DOWN) || Pressed(LEFT) || Pressed(RIGHT)) {
        s_choice = NUM_TIMES - 1 - s_choice;
        Sound(SOUND_MOVE);
    }
    Show();
}

void DrawTime() { s_screen.Draw(ShellPainter()); }

void CloseTime() { s_state = CLOSED; }

}  // namespace

const Screen g_screen = {TakeScreen, IsTimeOpen, UpdateTime, DrawTime, CloseTime};

bool Has(int mission, int stage) {
    return NativeOtherTime(mission, stage) != NATIVE_TIME_ORIGINAL && savegame::Finished(mission, stage);
}

bool Ask(int mission, int stage, int controller) {
    if (mission == 0) {  // (as the message has it)
        mission = stage = 1;
    }
    if (s_state == PICKED && mission == s_mission && stage == s_stage) {
        return false;
    }
    if (!Has(mission, stage)) {
        s_state = CLOSED;
        return false;
    }
    s_state = OPEN;
    s_mission = mission;
    s_stage = stage;
    s_controller = controller;
    s_choice = s_own = NativeOtherTime(mission, stage) == NATIVE_TIME_NIGHT ? DAY : NIGHT;
    Show();
    return true;
}

bool Back() {
    if (s_state != PICKED) {
        return false;
    }
    s_state = OPEN;
    Show();
    return true;
}

void Start() {
    // (Its own time is the disc's, whatever else was asked for.)
    NativeChooseTime(s_state != PICKED ? -1 : s_choice == s_own ? NATIVE_TIME_ORIGINAL : kTimes[s_choice].time);
    s_state = CLOSED;
}

}  // namespace timescreen
