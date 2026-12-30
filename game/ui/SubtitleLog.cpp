// Single player's subtitles (ui/SubtitleLog.h).
//
// A message is wrapped once, in Update, for both of its places: the sounds that
// bring them don't come at a time for measuring text. Places and sizes are the
// screen's 640 x 448 units, from the mockups.
//
// FRONTLINE_SUBTITLE_TEST=<s>:<text>|<s>:<text>... (development) shows lines of
// its own, `s` seconds into the stage.
#include "ui/SubtitleLog.h"

#include "frontline/hooks.h"
#include "player/PlayerObject.h"
#include "render/Font.h"
#include "render/Screen.h"
#include "ui/ShellMenu.h"
#include "ui/UserInterface.h"
#include "world/LevelFile.h"
#include "world/Scene.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {

const float kFrame = 0.016683351f;  // seconds

// In play.
const float kPlayText = 12.0f;
const float kPlayRoom = 352.0f;  // about 76 characters
const float kPlayLeft = 6.0f;    // the stamp's
const float kPlayBottom = 439.0f, kPlayPitch = 15.5f;
const float kPlayRoomOld = 560.0f, kPlayPitchOld = 20.0f;  // in 1999 mode, whose letters are larger
const int kPlayLines = 4;
const float kOverStamp = 89.0f;    // higher, while the stamp shows
const float kRiseSpeed = 240.0f;   // a second

// In cinematics: the bar is from 362 to 448.
const float kSceneText = 22.4f;
const float kSceneRoom = 560.0f;
const float kSceneMiddle = 405.0f, kScenePitch = 29.0f;  // the lines' baselines
const float kSceneTop = 366.0f, kCapital = 0.65f;        // the letters' top, at the highest; of their size
const int kSceneLines = 3;                               // more are made smaller

const float kLeast = 5.0f;        // seconds a message shows, or longer:
const float kPerLetter = 0.06f;   // (1.5 seconds for each of the disc's lines, of 25)
const float kFade = 0.4f;         // at its end

enum Place { PLAY, SCENE, PLACES };
const int kMostLines = 8;
const int kMostMessages = 4;

struct Line {
    short from, length;  // in the message's text
};
struct Message {
    char text[400];  // ">" and what's said
    float left;      // seconds it still shows
    bool wrapped;
    int count[PLACES];
    Line lines[PLACES][kMostLines];
};
Message s_messages[kMostMessages];  // the oldest first
int s_count;
float s_rise;  // how much higher they are than at the bottom, for the stamp

CFont* s_fonts[PLACES];

Place Where() { return g_scene.GetPlayer(0)->m_ui.m_letterbox ? SCENE : PLAY; }

float WidthOf(CFont* font, const char* text, int length) {
    char part[sizeof(Message::text)];
    memcpy(part, text, length);
    part[length] = 0;
    float x, y, width, height;
    font->Measure(part, &x, &y, &width, &height);
    return width;
}

// Breaks `text` from `from` on into lines no wider than `room`.
int Wrap(CFont* font, const char* text, int from, float room, Line* lines) {
    int count = 0;
    while (text[from] != 0 && count < kMostLines) {
        const int end = font->Break(text, from, room);
        lines[count].from = from;
        lines[count].length = end - from;
        count++;
        from = end;
        while (text[from] == ' ') {
            from++;
        }
    }
    return count;
}

// Where the second of exactly two sentences starts, or 0.
int SecondSentence(const char* text) {
    int second = 0;
    for (int i = 1; text[i] != 0 && text[i + 1] != 0; i++) {
        if (text[i + 1] == ' ' && strchr(".!?", text[i]) != NULL) {
            if (second != 0) {
                return 0;
            }
            second = i + 2;
        }
    }
    return second;
}

void WrapMessage(Message& m) {
    m.count[PLAY] = Wrap(s_fonts[PLAY], m.text, 0, NativeMode1999() ? kPlayRoomOld : kPlayRoom, m.lines[PLAY]);
    m.count[SCENE] = Wrap(s_fonts[SCENE], m.text, 1, kSceneRoom, m.lines[SCENE]);
    // Two sentences have a line each, if they fit.
    const int second = SecondSentence(m.text);
    if (second != 0 && m.count[SCENE] <= 2) {
        const int length = strlen(m.text);
        if (WidthOf(s_fonts[SCENE], m.text + 1, second - 2) <= kSceneRoom &&
            WidthOf(s_fonts[SCENE], m.text + second, length - second) <= kSceneRoom) {
            m.lines[SCENE][0] = {1, (short)(second - 2)};
            m.lines[SCENE][1] = {(short)second, (short)(length - second)};
            m.count[SCENE] = 2;
        }
    }
    m.wrapped = true;
}

// Takes down the first `n`.
void Drop(int n) {
    memmove(s_messages, s_messages + n, (s_count - n) * sizeof(Message));
    s_count -= n;
}

void ShowTests(float seconds) {
    static const char* next = getenv("FRONTLINE_SUBTITLE_TEST");
    static float played;
    played += seconds;
    while (next != NULL && played >= (float)atof(next)) {
        const char* text = strchr(next, ':');
        const char* end = strchr(next, '|');
        if (text == NULL) {
            next = NULL;
            break;
        }
        char line[sizeof(Message::text)];
        snprintf(line, sizeof(line), "%.*s", end != NULL ? (int)(end - text - 1) : (int)strlen(text + 1), text + 1);
        subtitles::Show(line);
        next = end != NULL ? end + 1 : NULL;
    }
}

void DrawLine(Place place, const Message& m, const Line& line, float x, float baseline) {
    char text[sizeof(Message::text)];
    memcpy(text, m.text + line.from, line.length);
    text[line.length] = 0;
    const float alpha = m.left < kFade ? m.left / kFade : 1.0f;
    s_fonts[place]->SetColor(CColor(0x80, 0x80, 0x80, (int)(128.0f * alpha)));
    s_fonts[place]->DrawOn(x, baseline, text);
}

void DrawInPlay() {
    float y = kPlayBottom - s_rise;
    const float pitch = NativeMode1999() ? kPlayPitchOld : kPlayPitch;
    g_nativeHudShift = -HudReach();
    for (int i = s_count - 1; i >= 0; i--) {
        const Message& m = s_messages[i];
        for (int l = m.count[PLAY] - 1; l >= 0; l--, y -= pitch) {
            DrawLine(PLAY, m, m.lines[PLAY][l], kPlayLeft, y);
        }
    }
    g_nativeHudShift = 0.0f;
}

// The lines start at the same place, and the widest is in the middle.
void DrawInScene() {
    int count = 0;
    for (int i = 0; i < s_count; i++) {
        count += s_messages[i].count[SCENE];
    }
    const float scale = count > kSceneLines ? (float)kSceneLines / count : 1.0f;
    s_fonts[SCENE]->SetScale(scale, scale);
    float widest = 0.0f;
    for (int i = 0; i < s_count; i++) {
        const Message& m = s_messages[i];
        for (int l = 0; l < m.count[SCENE]; l++) {
            const float width = WidthOf(s_fonts[SCENE], m.text + m.lines[SCENE][l].from, m.lines[SCENE][l].length);
            widest = width > widest ? width : widest;
        }
    }
    const float pitch = kScenePitch * scale;
    float y = kSceneMiddle - 0.5f * pitch * (count - 1);
    const float highest = kSceneTop + kCapital * kSceneText * scale;
    y = y < highest ? highest : y;
    for (int i = 0; i < s_count; i++) {
        const Message& m = s_messages[i];
        for (int l = 0; l < m.count[SCENE]; l++, y += pitch) {
            DrawLine(SCENE, m, m.lines[SCENE][l], 320.0f - 0.5f * widest, y);
        }
    }
    s_fonts[SCENE]->SetScale(1.0f, 1.0f);
}

}  // namespace

// The fonts are made from the level's subtitle font, with sizes of their own.
void subtitles::Init() {
    if (g_bInMultiplayerMode) {
        return;
    }
    LevelFileContentsStruct_* level = TLT_FindNextResourceByType((TLTResourceID)0xB, NULL);
    void* data = TLT_LoadFileFromLevelBigFile(ADDR_TO_PTR(char, level->fields[2].value), NULL);
    for (int i = 0; i < PLACES; i++) {
        s_fonts[i] = new CFont((const char*)data, (ERenderPriority)0x70);
        s_fonts[i]->SetScale(1.0f, 1.0f);
        s_fonts[i]->SetSize(i == PLAY ? kPlayText : kSceneText);
        s_fonts[i]->SetDepth(g_screen.GetDepthBufferMax());
    }
}

void subtitles::Shutdown() {
    Clear();
    for (CFont*& font : s_fonts) {
        delete font;
        font = NULL;
    }
}

void subtitles::Show(const char* text) {
    if (const char* replaced = NativeTextSubtitle(g_Shell.Get_currentMission(), g_Shell.Get_currentStage(), text)) {
        text = replaced;  // ("" hides the line)
    }
    if (g_bInMultiplayerMode) {
        return;
    }
    while (*text == ' ') {
        text++;
    }
    if (*text == 0) {
        return;
    }
    if (s_count == kMostMessages) {
        Drop(1);
    }
    Message& m = s_messages[s_count++];
    m.wrapped = false;  // (no lines yet)
    m.count[PLAY] = m.count[SCENE] = 0;
    // (The disc has two spaces between sentences, and some at the end.)
    int length = 0;
    m.text[length++] = '>';
    for (; *text != 0 && length < (int)sizeof(m.text) - 1; text++) {
        if (*text != ' ' || (text[1] != ' ' && text[1] != 0)) {
            m.text[length++] = *text;
        }
    }
    m.text[length] = 0;
    m.left = kPerLetter * length > kLeast ? kPerLetter * length : kLeast;
    // (No sooner gone than the one above it.)
    if (s_count > 1 && s_messages[s_count - 2].left > m.left) {
        m.left = s_messages[s_count - 2].left;
    }
}

void subtitles::Update(float dt) {
    if (g_bInMultiplayerMode) {
        return;
    }
    const float seconds = kFrame * dt;
    ShowTests(seconds);
    int kept = 0;
    for (int i = 0; i < s_count; i++) {
        Message& m = s_messages[i];
        if (!m.wrapped) {
            WrapMessage(m);
        } else {
            m.left -= seconds;
        }
        if (m.left > 0.0f) {
            if (kept != i) {
                s_messages[kept] = m;
            }
            kept++;
        }
    }
    s_count = kept;
    // The newest, and as many before it as there's room for.
    const Place place = Where();
    int lines = 0;
    for (int i = s_count - 1; i >= 0; i--) {
        lines += s_messages[i].count[place];
        if (i < s_count - 1 && lines > (place == PLAY ? kPlayLines : kSceneLines)) {
            Drop(i + 1);
            break;
        }
    }
    const float rise = StampShows() ? kOverStamp : 0.0f;
    const float step = kRiseSpeed * seconds;
    s_rise = rise > s_rise ? (s_rise + step < rise ? s_rise + step : rise)
                           : (s_rise - step > rise ? s_rise - step : rise);
}

void subtitles::Draw() {
    if (s_count == 0) {
        return;
    }
    if (Where() == SCENE) {
        DrawInScene();
    } else {
        DrawInPlay();
    }
}

void subtitles::Clear() { s_count = 0; }
