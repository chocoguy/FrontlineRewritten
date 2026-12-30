// The Save and Load screens (ui/SaveScreens.h).
#include "ui/SaveScreens.h"

#include <stdio.h>
#include <string.h>

#include "core/Memory.h"
#include "core/SaveGame.h"
#include "ui/ShellMenu.h"
#include "ui/TextScreen.h"
#include "frontline/hooks.h"
#include "frontline/save.h"

namespace save = frontline::save;
using namespace ownscreens;
using namespace textscreen;

namespace savescreens {
namespace {

enum State { CLOSED, LIST, CONFIRM, NAME, MESSAGE };
enum Question { OVERWRITE, REMOVE };

const float LEFT_EDGE = PAPER_LEFT;
const float RIGHT_EDGE = PAPER_RIGHT;
const int VISIBLE_ROWS = 5;  // (the bank note is below them)
const float FIRST_ROW = 96.0f;
const float ROW_PITCH = 48.0f;

// The letters a controller picks from, and what's under them.
const char* const LETTERS[] = {"ABCDEFGHIJKLM", "NOPQRSTUVWXYZ", "abcdefghijklm", "nopqrstuvwxyz", "0123456789-'."};
const int LETTER_ROWS = 5;
const int LETTER_COLUMNS = 13;
const char* const COMMANDS[] = {"Space", "Delete", "Done"};
const int NUM_COMMANDS = 3;

State s_state;
bool s_saving;    // the Save screen, else Load
int s_opener;     // the menu screen it was opened from
TextScreen s_screen;

save::Info* s_saves;
int s_numSaves;
int s_row, s_top;  // the row picked, and the first one shown

Question s_question;
bool s_yes;

char s_message[2][80];

char s_name[save::kNameSize];
char s_id[save::kIdSize];  // the save being written over; empty for a new one
int s_letterRow, s_letterColumn;
float s_nameTime;  // frames the name has been up

// Rows: on the Save screen the first is "New save".
int Rows() {
    return s_numSaves + (s_saving ? 1 : 0);
}

save::Info* Picked() {
    const int i = s_row - (s_saving ? 1 : 0);
    return i >= 0 && i < s_numSaves ? &s_saves[i] : NULL;
}

const char* NameOf(const save::Info& info) {
    if (strcmp(info.id, save::kAutosave) == 0) {
        return "Autosave";
    }
    if (strcmp(info.id, save::kPreviousAutosave) == 0) {
        return "Previous autosave";
    }
    return info.summary.name[0] != 0 ? info.summary.name : "Unnamed save";
}

void ReadList() {
    delete[] s_saves;
    s_saves = NULL;
    s_numSaves = 0;
    const int count = save::List(NULL, 0);
    if (count > 0) {
        s_saves = new save::Info[count];
        s_numSaves = save::List(s_saves, count);
        if (s_numSaves > count) {
            s_numSaves = count;
        }
    }
    if (s_saving) {
        // The game's own saves aren't written by hand.
        int kept = 0;
        for (int i = 0; i < s_numSaves; i++) {
            if (strcmp(s_saves[i].id, save::kAutosave) != 0 && strcmp(s_saves[i].id, save::kPreviousAutosave) != 0) {
                s_saves[kept++] = s_saves[i];
            }
        }
        s_numSaves = kept;
    }
    if (s_row >= Rows()) {
        s_row = Rows() > 0 ? Rows() - 1 : 0;
    }
    // One fewer: no empty line at the bottom while there are rows above.
    const int lastTop = Rows() > VISIBLE_ROWS ? Rows() - VISIBLE_ROWS : 0;
    if (s_top > lastTop) {
        s_top = lastTop;
    }
}

void ShowMessage(const char* first, const char* second) {
    snprintf(s_message[0], sizeof(s_message[0]), "%s", first);
    snprintf(s_message[1], sizeof(s_message[1]), "%s", second);
    s_state = MESSAGE;
}

// Back to the menus: the main menu when something was saved or loaded, else
// the one this was opened from.
void Leave(bool done) {
    s_state = CLOSED;
    delete[] s_saves;
    s_saves = NULL;
    s_numSaves = 0;
    GoTo(done ? (int)SCREEN_MAIN_MENU : s_opener);
}

void Load(const save::Info& info) {
    char name[save::kNameSize];
    snprintf(name, sizeof(name), "%s", NameOf(info));
    switch (savegame::Load(info.id)) {
    case save::kOk:
    case save::kRecovered: {
        char text[80];
        snprintf(text, sizeof(text), "Loaded: %s", name);
        savegame::Notify(text);
        Leave(true);
        break;
    }
    case save::kNewer:
        ShowMessage("This save was made by a newer version of the game.", "Update the game to load it.");
        break;
    case save::kDamaged:
        ShowMessage("This save is damaged and can't be loaded.", "");
        break;
    default:
        ShowMessage("This save couldn't be read.", "");
        break;
    }
}

void AskName(const save::Info* over) {
    s_state = NAME;
    snprintf(s_id, sizeof(s_id), "%s", over != NULL ? over->id : "");
    snprintf(s_name, sizeof(s_name), "%s",
             over != NULL ? NameOf(*over) : savegame::StageTitle(g_Shell.field_0xC, g_Shell.field_0xD));
    s_letterRow = LETTER_ROWS;  // on Done, so the name as it is takes one press
    s_letterColumn = NUM_COMMANDS - 1;
    s_nameTime = 0.0f;
    NativeTextEntry(1);
}

void WriteSave() {
    NativeTextEntry(0);
    // Without spaces around it; an empty one gets the stage's.
    char* start = s_name;
    while (*start == ' ') {
        start++;
    }
    char name[save::kNameSize];
    snprintf(name, sizeof(name), "%s", start);
    for (int end = (int)strlen(name) - 1; end >= 0 && name[end] == ' '; end--) {
        name[end] = 0;
    }
    if (name[0] == 0) {
        snprintf(name, sizeof(name), "%s", savegame::StageTitle(g_Shell.field_0xC, g_Shell.field_0xD));
    }
    switch (savegame::Save(s_id, name)) {
    case save::kOk: {
        char text[80];
        snprintf(text, sizeof(text), "Saved: %s", name);
        savegame::Notify(text);
        Leave(true);
        break;
    }
    case save::kNewer:
        ShowMessage("That save was made by a newer version of the game,", "so it can't be saved over.");
        break;
    case save::kOff:
        ShowMessage("Saving is turned off.", "");
        break;
    default:
        ShowMessage("The game couldn't be saved.", "Check that the disk has room.");
        break;
    }
}

void AddLetter(char letter) {
    const size_t length = strlen(s_name);
    if (length + 1 < sizeof(s_name)) {
        s_name[length] = letter;
        s_name[length + 1] = 0;
    }
}

void RemoveLetter() {
    const size_t length = strlen(s_name);
    if (length > 0) {
        s_name[length - 1] = 0;
    }
}

void CancelName() {
    NativeTextEntry(0);
    Sound(SOUND_BACK);
    s_state = LIST;
}

// ---- Updates

void UpdateList() {
    const int rows = Rows();
    if (Pressed(UP) && rows > 1) {
        s_row = (s_row + rows - 1) % rows;
        Sound(SOUND_MOVE);
    }
    if (Pressed(DOWN) && rows > 1) {
        s_row = (s_row + 1) % rows;
        Sound(SOUND_MOVE);
    }
    if (s_row < s_top) {
        s_top = s_row;
    }
    if (s_row >= s_top + VISIBLE_ROWS) {
        s_top = s_row - VISIBLE_ROWS + 1;
    }
    if (Pressed(B)) {
        Sound(SOUND_BACK);
        Leave(false);
        return;
    }
    save::Info* picked = Picked();
    if (Pressed(X) && picked != NULL) {
        Sound(SOUND_SELECT);
        s_question = REMOVE;
        s_yes = false;
        s_state = CONFIRM;
        return;
    }
    if ((Pressed(A) || Pressed(START)) && rows > 0) {
        Sound(SOUND_SELECT);
        if (!s_saving) {
            Load(*picked);
        } else if (picked == NULL) {
            AskName(NULL);
        } else {
            s_question = OVERWRITE;
            s_yes = false;
            s_state = CONFIRM;
        }
    }
}

void UpdateConfirm() {
    if (Pressed(LEFT) || Pressed(RIGHT) || Pressed(UP) || Pressed(DOWN)) {
        s_yes = !s_yes;
        Sound(SOUND_MOVE);
    }
    const bool chosen = Pressed(A) || Pressed(START);
    if (Pressed(B) || (chosen && !s_yes)) {
        Sound(SOUND_BACK);
        s_state = LIST;
        return;
    }
    if (!chosen) {
        return;
    }
    Sound(SOUND_SELECT);
    save::Info* picked = Picked();
    if (s_question == OVERWRITE) {
        AskName(picked);
        return;
    }
    if (save::Delete(picked->id) == save::kFailed) {
        ShowMessage("The save couldn't be deleted.", "");
    } else {
        s_state = LIST;
    }
    ReadList();
}

void UpdateName(float frames) {
    s_nameTime += frames;
    // What was typed on the Mac's keyboard.
    char typed[32];
    NativeTakeTyped(typed, sizeof(typed));
    for (const char* c = typed; *c != 0; c++) {
        if (*c == '\r') {
            // (Not the press that opened this.)
            if (s_nameTime > 10.0f) {
                Sound(SOUND_SELECT);
                WriteSave();
                return;
            }
        } else if (*c == 0x1B) {
            CancelName();
            return;
        } else if (*c == '\b') {
            RemoveLetter();
        } else {
            AddLetter(*c);
        }
    }
    // A controller picks letters.
    if (Pressed(B)) {
        CancelName();
        return;
    }
    if (Pressed(START)) {
        Sound(SOUND_SELECT);
        WriteSave();
        return;
    }
    if (Pressed(X)) {
        RemoveLetter();
        Sound(SOUND_MOVE);
    }
    const int vertical = (Pressed(DOWN) ? 1 : 0) - (Pressed(UP) ? 1 : 0);
    if (vertical != 0) {
        const bool wasCommand = s_letterRow == LETTER_ROWS;
        s_letterRow = (s_letterRow + vertical + LETTER_ROWS + 1) % (LETTER_ROWS + 1);
        // The commands lie under about four letters each.
        if (s_letterRow == LETTER_ROWS) {
            s_letterColumn = s_letterColumn * NUM_COMMANDS / LETTER_COLUMNS;
        } else if (wasCommand) {
            s_letterColumn = (2 * s_letterColumn + 1) * LETTER_COLUMNS / (2 * NUM_COMMANDS);
        }
        Sound(SOUND_MOVE);
    }
    const int horizontal = (Pressed(RIGHT) ? 1 : 0) - (Pressed(LEFT) ? 1 : 0);
    if (horizontal != 0) {
        const int columns = s_letterRow == LETTER_ROWS ? NUM_COMMANDS : LETTER_COLUMNS;
        s_letterColumn = (s_letterColumn + horizontal + columns) % columns;
        Sound(SOUND_MOVE);
    }
    if (Pressed(A)) {
        Sound(SOUND_SELECT);
        if (s_letterRow < LETTER_ROWS) {
            AddLetter(LETTERS[s_letterRow][s_letterColumn]);
        } else if (s_letterColumn == 0) {
            AddLetter(' ');
        } else if (s_letterColumn == 1) {
            RemoveLetter();
        } else {
            WriteSave();
        }
    }
}

// ---- What's on the screen

void Title(const char* title) {
    s_screen.Text(STYLE_TITLE, TINT_NORMAL, ALIGN_LEFT, LEFT_EDGE, 52.0f, title);
}

void Describe(const save::Info& info, char* out, size_t size) {
    static const char* const kDifficulties[] = {"", "Easy", "Normal", "Hard"};
    if (info.status == save::kDamaged) {
        snprintf(out, size, "Damaged");
        return;
    }
    const char* note = info.status == save::kNewer ? "  \xB7  from a newer version" : "";
    snprintf(out, size, "%s  \xB7  %s%s", savegame::StageTitle(info.summary.mission, info.summary.stage),
             kDifficulties[info.summary.difficulty & 3], note);
}

void ShowList() {
    Title(s_saving ? "Save Game" : "Load Game");
    const int rows = Rows();
    if (rows == 0) {
        s_screen.Text(STYLE_ROW, TINT_DIM, ALIGN_CENTER, PAPER_MIDDLE, 200.0f, "There are no saved games yet.");
    }
    if (rows > VISIBLE_ROWS) {
        char count[32];
        snprintf(count, sizeof(count), "%d of %d", s_row + 1, rows);
        s_screen.Text(STYLE_DETAIL, TINT_DIM, ALIGN_RIGHT, RIGHT_EDGE, 60.0f, count);
    }
    for (int row = s_top; row < rows && row < s_top + VISIBLE_ROWS; row++) {
        const float y = FIRST_ROW + (row - s_top) * ROW_PITCH;
        const Tint tint = row == s_row ? TINT_SELECTED : TINT_NORMAL;
        const int i = row - (s_saving ? 1 : 0);
        if (i < 0) {
            s_screen.Text(STYLE_ROW, tint, ALIGN_LEFT, LEFT_EDGE, y, "New save");
            continue;
        }
        char detail[96];
        Describe(s_saves[i], detail, sizeof(detail));
        s_screen.Text(STYLE_ROW, tint, ALIGN_LEFT, LEFT_EDGE, y, NameOf(s_saves[i]), 330.0f);
        s_screen.Text(STYLE_DETAIL, TINT_DIM, ALIGN_RIGHT, RIGHT_EDGE, y + 2.0f, s_saves[i].when);
        s_screen.Text(STYLE_DETAIL, TINT_DIM, ALIGN_LEFT, LEFT_EDGE, y + 25.0f, detail, RIGHT_EDGE - LEFT_EDGE);
    }
    if (rows > 1) {
        s_screen.Hint(GLYPH_DPAD, "Browse");
    }
    if (rows > 0) {
        s_screen.Hint(GLYPH_A, s_saving ? "Save" : "Load");
    }
    if (Picked() != NULL) {
        s_screen.Hint(GLYPH_X, "Delete");
    }
    s_screen.Hint(GLYPH_B, "Go back");
}

void ShowConfirm() {
    const save::Info& picked = *Picked();
    Title(s_question == OVERWRITE ? "Save Game" : "Delete Save");
    const float middle = PAPER_MIDDLE;
    s_screen.Text(STYLE_ROW, TINT_NORMAL, ALIGN_CENTER, middle, 150.0f,
                  s_question == OVERWRITE ? "Save over this one?" : "Delete this save?");
    s_screen.Text(STYLE_ROW, TINT_NORMAL, ALIGN_CENTER, middle, 184.0f, NameOf(picked), 440.0f);
    char detail[96];
    Describe(picked, detail, sizeof(detail));
    s_screen.Text(STYLE_DETAIL, TINT_DIM, ALIGN_CENTER, middle, 211.0f, detail);
    s_screen.Text(STYLE_DETAIL, TINT_DIM, ALIGN_CENTER, middle, 232.0f, picked.when);
    s_screen.Text(STYLE_ROW, s_yes ? TINT_SELECTED : TINT_NORMAL, ALIGN_CENTER, middle - 60.0f, 270.0f, "Yes");
    s_screen.Text(STYLE_ROW, s_yes ? TINT_NORMAL : TINT_SELECTED, ALIGN_CENTER, middle + 60.0f, 270.0f, "No");
    s_screen.Hint(GLYPH_DPAD, "Browse");
    s_screen.Hint(GLYPH_A, "Select");
    s_screen.Hint(GLYPH_B, "Go back");
}

void ShowName() {
    Title("Name This Save");
    const bool typing = NativePromptDevice() == NATIVE_DEVICE_KEYBOARD;
    char name[save::kNameSize + 1];
    // The cursor blinks; a space keeps the line's length.
    snprintf(name, sizeof(name), "%s%c", s_name, ((int)s_nameTime / 30) % 2 == 0 ? '_' : ' ');
    s_screen.Text(STYLE_TITLE, TINT_NORMAL, ALIGN_LEFT, LEFT_EDGE, typing ? 190.0f : 96.0f, name,
                  RIGHT_EDGE - LEFT_EDGE);
    if (typing) {
        s_screen.Text(STYLE_DETAIL, TINT_DIM, ALIGN_LEFT, LEFT_EDGE, 226.0f,
                      "Type a name. Return saves, Esc goes back.");
        return;
    }
    for (int row = 0; row < LETTER_ROWS; row++) {
        for (int column = 0; column < LETTER_COLUMNS; column++) {
            const char letter[2] = {LETTERS[row][column], 0};
            const bool on = row == s_letterRow && column == s_letterColumn;
            s_screen.Text(STYLE_TITLE, on ? TINT_SELECTED : TINT_DIM, ALIGN_CENTER, 84.0f + column * 35.0f,
                          142.0f + row * 34.0f, letter);
        }
    }
    for (int i = 0; i < NUM_COMMANDS; i++) {
        const bool on = s_letterRow == LETTER_ROWS && i == s_letterColumn;
        s_screen.Text(STYLE_ROW, on ? TINT_SELECTED : TINT_DIM, ALIGN_CENTER, 154.0f + i * 140.0f, 326.0f,
                      COMMANDS[i]);
    }
    s_screen.Hint(GLYPH_DPAD, "Browse");
    s_screen.Hint(GLYPH_A, "Select");
    s_screen.Hint(GLYPH_X, "Delete letter");
    s_screen.Hint(GLYPH_B, "Go back");
}

void ShowMessageScreen() {
    Title(s_saving ? "Save Game" : "Load Game");
    s_screen.Text(STYLE_ROW, TINT_NORMAL, ALIGN_CENTER, PAPER_MIDDLE, 190.0f, s_message[0]);
    s_screen.Text(STYLE_ROW, TINT_NORMAL, ALIGN_CENTER, PAPER_MIDDLE, 216.0f, s_message[1]);
    s_screen.Hint(GLYPH_A, "Continue");
}

bool TakeScreen(unsigned screen, int opener) {
    if (screen != SCREEN_LOAD && screen != SCREEN_SAVE) {
        return false;
    }
    s_saving = screen == SCREEN_SAVE;
    s_opener = opener;
    s_row = 0;
    s_top = 0;
    s_state = LIST;
    s_screen.Clear();
    ReadList();
    return true;
}

bool IsSaveOpen() {
    return s_state != CLOSED;
}

void UpdateSave(float frames) {
    switch (s_state) {
    case LIST:
        UpdateList();
        break;
    case CONFIRM:
        UpdateConfirm();
        break;
    case NAME:
        UpdateName(frames);
        break;
    case MESSAGE:
        if (Pressed(A) || Pressed(START) || Pressed(B)) {
            Sound(SOUND_SELECT);
            s_state = LIST;
            ReadList();
        }
        break;
    case CLOSED:
        break;
    }
    s_screen.Clear();
    switch (s_state) {
    case LIST:
        ShowList();
        break;
    case CONFIRM:
        ShowConfirm();
        break;
    case NAME:
        ShowName();
        break;
    case MESSAGE:
        ShowMessageScreen();
        break;
    case CLOSED:
        break;
    }
}

void DrawSave() {
    s_screen.Draw(ShellPainter());
}

void ShutdownSave() {
    if (s_state == NAME) {
        NativeTextEntry(0);
    }
    s_state = CLOSED;
    delete[] s_saves;
    s_saves = NULL;
    s_numSaves = 0;
}

}  // namespace

const Screen g_screen = {TakeScreen, IsSaveOpen, UpdateSave, DrawSave, ShutdownSave};

void Reword(char* text) {
    static const struct {
        const char *was, *now;  // (no longer: it's written over)
    } kReworded[] = {
        {"Continue without saving?", "Are you sure?"},
        // Health comes back by itself, and every level starts with all of it.
        {"Player is a skilled marksman and heals fully", "Player is a skilled marksman."},
        {"between levels.  Enemies are new recruits.", "Enemies are new recruits."},
        {"and some healing occurs between levels.", "and wounds take longer to heal."},
        {"dangerous and no healing occurs between levels.", "dangerous and wounds heal slowly."},
    };
    for (const auto& line : kReworded) {
        // (In 1999 mode the disc's words about health are right.)
        if (NativeMode1999() && &line != kReworded) {
            return;
        }
        if (strcmp(text, line.was) == 0) {
            strcpy(text, line.now);
            return;
        }
    }
}

}  // namespace savescreens
