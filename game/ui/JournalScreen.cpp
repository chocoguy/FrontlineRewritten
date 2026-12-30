// The briefings' journals (ui/JournalScreen.h).
#include "ui/JournalScreen.h"

#include <string.h>

#include "frontline/hooks.h"
#include "player/InputManager.h"
#include "ui/GameMessage.h"
#include "ui/LoadoutScreen.h"
#include "ui/TextScreen.h"
#include "ui/TimeScreen.h"
#include "ui/studio/UISTypes.h"

using namespace ownscreens;
using namespace textscreen;

namespace journal {
namespace {

// The shell's screen for each stage's journal, by the disc's folders
// (ui/studio/ShellGroup.cpp).
const struct {
    unsigned char screen, mission, stage;
} kJournals[] = {
    {30, 1, 1}, {19, 1, 2}, {20, 1, 3}, {36, 1, 4}, {21, 2, 1}, {22, 2, 2}, {23, 2, 3}, {24, 3, 1}, {25, 3, 2},
    {26, 3, 3}, {27, 4, 1}, {28, 4, 2}, {29, 4, 3}, {31, 5, 1}, {32, 5, 2}, {33, 5, 3}, {34, 5, 4},
};

// Places, from the mockup: the lines' baselines.
const float kFirstLine = 69.0f, kUntitled = 90.0f, kPitch = 29.5f;
const float kUnderTitles = 41.0f;  // from the last title to the text
const float kLastLine = 352.0f;    // the bank note is below, on the left
const float kRoom = 490.0f;
const float kButtons = 415.0f, kNext = 233.0f, kBack = 397.0f;
const float kSmallest = 0.6f;  // the text's size, times the mockup's
// In 1999 mode the text has one size: a page that's too long goes on on another sheet.
// And its buttons are wider.
const float kPitchOld = 23.0f, kNextOld = 160.0f, kBackOld = 366.0f;
float Pitch() { return NativeMode1999() ? kPitchOld : kPitch; }

int s_mission, s_stage;  // 0: closed
// What's shown at a time: a page of the briefing, or in 1999 mode a part of one.
struct Sheet {
    int page, from;  // where in its text
};
const int kMostSheets = 16;
Sheet s_sheets[kMostSheets];
int s_sheet, s_numSheets;
const char* s_next;  // what the last page goes on to
float s_size;
TextScreen s_screen;

const char* Part(int page, int part) { return NativeTextBriefing(s_mission, s_stage, page, part); }

// How many lines `text` takes in `room`, and how long its last one is.
int CountLines(TextPainter& painter, const char* text, float room, int* last) {
    int count = 0;
    for (int from = 0; text[from] != 0; count++) {
        if (text[from] == '\n') {
            from++;
            continue;
        }
        const int end = painter.Break(STYLE_PAGE, text, from, room);
        *last = end - from;
        for (from = end; text[from] == ' ';) {
            from++;
        }
    }
    return count;
}

// A little less room, if that saves the last line from being a word or so.
float RoomFor(TextPainter& painter, const char* text) {
    const int enough = 14;
    int last = 0;
    const int count = CountLines(painter, text, kRoom, &last);
    for (float room = kRoom; last < enough && count > 2 && room > 0.85f * kRoom; room -= 5.0f) {
        int shorter = 0;
        if (CountLines(painter, text, room, &shorter) == count && shorter >= enough) {
            return room;
        }
    }
    return kRoom;
}

// Lays a page's text out from `y` on, on `screen` if there's one. Returns the last
// line's baseline. With `more`, it stops at the last line there's room for, and that's
// where it goes on, or 0.
float LayText(const char* text, float y, float size, TextScreen* screen, int start = 0, int* more = NULL) {
    TextPainter& painter = ShellPainter();
    painter.SetPageSize(PAGE_TEXT * size);
    const float room = RoomFor(painter, text);
    float last = y;
    if (more != NULL) {
        *more = 0;
    }
    for (int from = start; text[from] != 0;) {
        if (more != NULL && y > kLastLine) {
            *more = from;
            break;
        }
        if (text[from] == '\n') {
            y += 0.5f * Pitch() * size;  // a paragraph
            from++;
            continue;
        }
        const int end = painter.Break(STYLE_PAGE, text, from, room);
        if (screen != NULL) {
            char line[TextScreen::MAX_TEXT];
            const int length = end - from < (int)sizeof(line) - 1 ? end - from : (int)sizeof(line) - 1;
            memcpy(line, text + from, length);
            line[length] = 0;
            screen->Text(STYLE_PAGE, TINT_NORMAL, ALIGN_CENTER, PAPER_MIDDLE, y, line);
        }
        last = y;
        y += Pitch() * size;
        from = end;
        while (text[from] == ' ') {
            from++;
        }
    }
    return last;
}

// The titles, and where the text starts under them.
float LayTitles(int page, TextScreen* screen) {
    float y = kFirstLine;
    float text = kUntitled;
    for (int i = 0; i < NATIVE_BRIEFING_TEXT; i++) {
        const char* title = Part(page, i);
        if (title != NULL && title[0] != 0) {
            if (screen != NULL) {
                screen->Text(STYLE_LABEL, TINT_NORMAL, ALIGN_CENTER, PAPER_MIDDLE, y, title);
            }
            text = y + kUnderTitles;
            y += kPitch;
        }
    }
    return text;
}

// The largest size every page fits at, so it's the same on all of them.
float FitPages(int pages) {
    float size = 1.0f;
    for (int page = 0; page < pages; page++) {
        const float top = LayTitles(page, NULL);
        while (size > kSmallest && LayText(Part(page, NATIVE_BRIEFING_TEXT), top, size, NULL) > kLastLine) {
            size -= 0.01f;
        }
    }
    return size;
}

void Close() { s_mission = 0; }

// The sheets for `pages` pages, with the size it's all shown at.
void MakeSheets(int pages) {
    const bool old = NativeMode1999() != 0;
    s_size = old ? 1.0f : FitPages(pages);
    s_sheet = s_numSheets = 0;
    for (int page = 0; page < pages; page++) {
        int from = 0;
        do {
            if (s_numSheets == kMostSheets) {
                return;
            }
            s_sheets[s_numSheets++] = {page, from};
            if (old) {
                const float top = from == 0 ? LayTitles(page, NULL) : kUntitled;
                LayText(Part(page, NATIVE_BRIEFING_TEXT), top, s_size, NULL, from, &from);
            }
        } while (from != 0);
    }
}

// As the disc's script does it: the mission, and which controller plays it.
void Begin(int event) {
    int port = 0;
    while (port < 3 && g_inputMgr.GetValue(port, event) == 0) {
        port++;
    }
    UISParam_t params[3], result;
    params[0].value = s_mission;
    params[1].value = s_stage;
    params[2].value = port + 1;
    GameMessage(0x82, 0, 0, 3, params, &result);  // GM_LOAD_MISSION
    if (timescreen::g_screen.isOpen() || loadoutscreen::g_screen.isOpen()) {
        return;  // (this page is there to come back to)
    }
    Close();
    GameMessage(0, 0, 0, 0, NULL, &result);       // GM_KILL_SHELL
}

bool TakeScreen(unsigned screen, int) {
    for (const auto& journal : kJournals) {
        if (journal.screen != screen) {
            continue;
        }
        s_mission = journal.mission;
        s_stage = journal.stage;
        int pages = 0;
        while (Part(pages, NATIVE_BRIEFING_TEXT) != NULL) {
            pages++;
        }
        if (pages == 0) {
            Close();
            return false;
        }
        s_next = timescreen::Has(s_mission, s_stage)      ? "Time of Day"
                 : loadoutscreen::Has(s_mission, s_stage) ? "Loadout"
                                                          : "Begin Level";
        MakeSheets(pages);
        s_screen.Clear();
        return true;
    }
    return false;
}

bool IsJournalOpen() { return s_mission != 0; }

void UpdateJournal(float) {
    // Start begins the mission from any page.
    const bool last = s_sheet == s_numSheets - 1;
    if (Pressed(START) || (Pressed(A) && last)) {
        Sound(SOUND_SELECT);
        Begin(Pressed(START) ? START : A);
        return;
    }
    if ((Pressed(A) || Pressed(RIGHT)) && !last) {
        Sound(SOUND_MOVE);
        s_sheet++;
    } else if (Pressed(B) && s_sheet == 0) {
        Sound(SOUND_BACK);
        Close();
        GoTo(SCREEN_MAIN_MENU);
        return;
    } else if ((Pressed(B) || Pressed(LEFT)) && s_sheet > 0) {
        Sound(SOUND_MOVE);
        s_sheet--;
    }
    s_screen.Clear();
    s_screen.SetPageSize(PAGE_TEXT * s_size);
    const Sheet& sheet = s_sheets[s_sheet];
    const bool old = NativeMode1999() != 0;
    int more;
    LayText(Part(sheet.page, NATIVE_BRIEFING_TEXT), sheet.from == 0 ? LayTitles(sheet.page, &s_screen) : kUntitled, s_size,
            &s_screen, sheet.from, old ? &more : NULL);
    s_screen.Button(GLYPH_A, old ? kNextOld : kNext, kButtons, s_sheet < s_numSheets - 1 ? "Next Page" : s_next);
    s_screen.Button(GLYPH_B, old ? kBackOld : kBack, kButtons, s_sheet == 0 ? "Exit Journal" : "Previous Page");
}

void DrawJournal() { s_screen.Draw(ShellPainter()); }

}  // namespace

const Screen g_screen = {TakeScreen, IsJournalOpen, UpdateJournal, DrawJournal, Close};

}  // namespace journal
