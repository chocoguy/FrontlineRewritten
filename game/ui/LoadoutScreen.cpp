// The loadout screen (ui/LoadoutScreen.h).
#include "ui/LoadoutScreen.h"

#include <stdio.h>

#include "core/SaveGame.h"
#include "ui/GameMessage.h"
#include "ui/JournalScreen.h"
#include "ui/TextScreen.h"
#include "ui/TimeScreen.h"
#include "ui/studio/UISTypes.h"
#include "weapons/Loadout.h"

using namespace ownscreens;
using namespace textscreen;

namespace loadoutscreen {
namespace {

// Places: each gun's lines hang from its top.
const float kTitle = 48.0f, kFirst = 100.0f, kPitch = 116.0f;
const float kPicture = 106.0f, kPictureTop = 26.0f, kPictureHeight = 58.0f;  // its middle, across
const float kText = 176.0f, kName = 24.0f, kRounds = 58.0f, kNote = 78.0f;
const float kStatusMiddle = 330.0f, kStatus = 344.0f;  // right of the bank note
const float kPatience = 4.0f * 60.0f;  // frames a refusal shows

bool s_open;
bool s_done;  // picked: the next GM_LOAD_MISSION goes through
int s_controller;
int s_slot;
float s_refused;  // frames left to say so
loadout::Choice s_choice;
TextScreen s_screen;

const loadout::Gun* Picked(int slot) {
    const int gun = s_choice.picked[slot];
    return gun >= 0 ? &s_choice.guns[gun] : NULL;
}

// The next gun for the slot, past the other slot's.
void Turn(int by) {
    int& gun = s_choice.picked[s_slot];
    const int other = s_choice.picked[1 - s_slot];
    if (gun < 0) {
        return;
    }
    int next = gun;
    do {
        next = (next + by + s_choice.count) % s_choice.count;
    } while (next == other);
    if (next != gun) {
        gun = next;
        Sound(SOUND_MOVE);
    }
}

// The guns picked, by type; -1 for none, or a locked one. False if one is locked.
bool PickedTypes(int types[NATIVE_GUN_SLOTS]) {
    bool open = true;
    for (int slot = 0; slot < NATIVE_GUN_SLOTS; slot++) {
        const loadout::Gun* gun = Picked(slot);
        types[slot] = gun != NULL && gun->open ? gun->type : -1;
        open = open && (gun == NULL || gun->open);
    }
    return open;
}

void ShowGun(int slot) {
    const float top = kFirst + slot * kPitch;
    const bool here = slot == s_slot;
    const loadout::Gun* gun = Picked(slot);
    s_screen.Text(STYLE_DETAIL, TINT_DIM, ALIGN_LEFT, PAPER_LEFT, top, slot == 0 ? "First gun" : "Second gun");
    if (gun == NULL) {
        s_screen.Text(STYLE_TITLE, TINT_FAINT, ALIGN_LEFT, kText, top + kName, "Nothing yet");
        return;
    }
    char text[TextScreen::MAX_TEXT];
    s_screen.Picture(gun->picture, gun->open ? TINT_NORMAL : TINT_FAINT, kPicture, top + kPictureTop, kPictureHeight);
    // (Arrows either side of the one that left and right change.)
    snprintf(text, sizeof(text), here ? "\xAB  %s  \xBB" : "%s", gun->name);
    s_screen.Text(STYLE_TITLE, !gun->open ? TINT_FAINT : here ? TINT_SELECTED : TINT_NORMAL, ALIGN_LEFT, kText,
                  top + kName, text);
    if (!gun->open) {
        snprintf(text, sizeof(text), "Locked: finish \"%s\"", savegame::StageTitle(gun->mission, gun->stage));
        s_screen.Text(STYLE_DETAIL, TINT_DIM, ALIGN_LEFT, kText, top + kRounds, text, PAPER_RIGHT - kText);
        return;
    }
    snprintf(text, sizeof(text), "%d %s", gun->rounds, gun->rounds == 1 ? "round" : "rounds");
    s_screen.Text(STYLE_DETAIL, TINT_DIM, ALIGN_LEFT, kText, top + kRounds, text);
    if (gun->issued) {
        s_screen.Text(STYLE_DETAIL, TINT_DIM, ALIGN_LEFT, kText, top + kNote, "Issued for this mission");
    }
}

void Show() {
    s_screen.Clear();
    s_screen.Text(STYLE_TITLE, TINT_NORMAL, ALIGN_LEFT, PAPER_LEFT, kTitle, "Loadout");
    s_screen.Text(STYLE_DETAIL, TINT_DIM, ALIGN_RIGHT, PAPER_RIGHT, kTitle + 8.0f,
                  savegame::StageTitle(s_choice.mission, s_choice.stage));
    for (int slot = 0; slot < NATIVE_GUN_SLOTS; slot++) {
        ShowGun(slot);
    }
    char status[TextScreen::MAX_TEXT];
    int open = 0;
    for (int i = 0; i < s_choice.count; i++) {
        open += s_choice.guns[i].open;
    }
    if (s_refused > 0.0f) {
        snprintf(status, sizeof(status), "The %s is still locked.", Picked(s_slot)->name);
    } else {
        snprintf(status, sizeof(status), "%d of %d guns unlocked", open, s_choice.count);
    }
    s_screen.Text(STYLE_DETAIL, TINT_DIM, ALIGN_CENTER, kStatusMiddle, kStatus, status);
    s_screen.Hint(GLYPH_DPAD, "Browse");
    s_screen.Hint(GLYPH_A, "Begin");
    s_screen.Hint(GLYPH_X, "Issued");
    s_screen.Hint(GLYPH_B, "Go back");
}

void Begin() {
    int types[NATIVE_GUN_SLOTS];
    if (!PickedTypes(types)) {
        Sound(SOUND_BACK);
        s_slot = Picked(s_slot)->open ? 1 - s_slot : s_slot;
        s_refused = kPatience;
        return;
    }
    Sound(SOUND_SELECT);
    loadout::Pick(s_choice.mission, s_choice.stage, types);
    s_open = false;
    s_done = true;
    journal::g_screen.shutdown();  // (if it came from there)
    UISParam_t params[3], result;
    params[0].value = s_choice.mission;
    params[1].value = s_choice.stage;
    params[2].value = s_controller;
    GameMessage(0x82, 0, 0, 3, params, &result);  // GM_LOAD_MISSION
    GameMessage(0, 0, 0, 0, NULL, &result);       // GM_KILL_SHELL
}

bool TakeScreen(unsigned, int) { return false; }  // (no screen of the disc's)

bool IsLoadoutOpen() { return s_open; }

void UpdateLoadout(float frames) {
    s_refused -= frames;
    if (Pressed(START) || Pressed(A)) {
        Begin();
        if (!s_open) {
            return;
        }
    } else if (Pressed(B)) {
        Sound(SOUND_BACK);
        s_open = false;
        int types[NATIVE_GUN_SLOTS];
        PickedTypes(types);
        loadout::Remember(types);
        if (!timescreen::Back() && !journal::g_screen.isOpen()) {
            GoTo(SCREEN_MAIN_MENU);
        }
        return;
    } else if (Pressed(X)) {
        Sound(SOUND_SELECT);
        s_refused = 0.0f;
        for (int slot = 0; slot < NATIVE_GUN_SLOTS; slot++) {
            s_choice.picked[slot] = s_choice.issued[slot];
        }
    } else if ((Pressed(UP) || Pressed(DOWN)) && Picked(1) != NULL) {
        s_slot = 1 - s_slot;
        s_refused = 0.0f;
        Sound(SOUND_MOVE);
    } else if (Pressed(LEFT) || Pressed(RIGHT)) {
        s_refused = 0.0f;
        Turn(Pressed(RIGHT) ? 1 : -1);
    }
    Show();
}

void DrawLoadout() { s_screen.Draw(ShellPainter()); }

void CloseLoadout() { s_open = false; }

}  // namespace

const Screen g_screen = {TakeScreen, IsLoadoutOpen, UpdateLoadout, DrawLoadout, CloseLoadout};

bool Has(int mission, int stage) { return loadout::For(mission, stage, &s_choice); }

bool Ask(int mission, int stage, int controller) {
    if (mission == 0) {  // (as the message has it)
        mission = stage = 1;
    }
    if (s_done || !Has(mission, stage)) {
        s_done = false;
        return false;
    }
    s_open = true;
    s_controller = controller;
    s_slot = 0;
    s_refused = 0.0f;
    Show();
    return true;
}

}  // namespace loadoutscreen
