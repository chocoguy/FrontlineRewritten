// Screens made only of text and button glyphs (the Save and Load screens,
// ui/SaveScreens.h).
//
// A screen says what's on it, as styled lines at places on the menus' 640 x 448
// screen (TextScreen), and never how text is drawn: that's a TextPainter's.
// Today's draws with the disc's menu fonts and button icons. GR8's CoreText
// text is another TextPainter, and the screens don't change: sizes come from
// Measure and LineHeight, never from a font's own numbers.
//
// Filling a TextScreen is part of the update; Draw only reads it
// (docs/architecture/0005).
#ifndef _GAME_TEXTSCREEN_H_
#define _GAME_TEXTSCREEN_H_

namespace textscreen {

enum Style {
    STYLE_TITLE,
    STYLE_ROW,
    STYLE_DETAIL,  // under a row, and the hints
    NUM_STYLES,
};

enum Tint {
    TINT_NORMAL,
    TINT_DIM,
    TINT_SELECTED,
};

enum Align {
    ALIGN_LEFT,  // x is the text's left edge
    ALIGN_CENTER,
    ALIGN_RIGHT,
};

// Buttons, shown as the device in use has them: the controller's, or the
// keyboard's keys.
enum Glyph {
    GLYPH_A,
    GLYPH_B,
    GLYPH_X,
    GLYPH_DPAD,
    NUM_GLYPHS,
};

const float SCREEN_WIDTH = 640.0f;
const float SCREEN_HEIGHT = 448.0f;

// Draws text and glyphs. Text is the game's Latin-1; y is a line's top.
class TextPainter {
public:
    virtual float LineHeight(Style style) = 0;
    virtual float Measure(Style style, const char* text) = 0;
    virtual void Draw(Style style, Tint tint, float x, float y, const char* text) = 0;
    // A glyph `size` high and wide.
    virtual void DrawGlyph(Glyph glyph, float x, float y, float size) = 0;

protected:
    ~TextPainter() {}
};

// What a screen shows.
class TextScreen {
public:
    void Clear();
    // A line; with `maxWidth`, text that's wider ends in "...".
    void Text(Style style, Tint tint, Align align, float x, float y, const char* text, float maxWidth = 0.0f);
    // A button and what it does, on the row of them along the bottom.
    void Hint(Glyph glyph, const char* text);

    void Draw(TextPainter& painter) const;

private:
    enum { MAX_LINES = 128, MAX_HINTS = 5, MAX_TEXT = 96 };
    struct Line {
        Style style;
        Tint tint;
        Align align;
        float x, y, maxWidth;
        char text[MAX_TEXT];
    };
    struct ButtonHint {
        Glyph glyph;
        char text[32];
    };
    Line m_lines[MAX_LINES];
    ButtonHint m_hints[MAX_HINTS];
    int m_numLines = 0;
    int m_numHints = 0;
};

// The painter with the shell's fonts and icons, made the first time (it reads
// them from the shell's big file). ClosePainter frees it with the shell.
TextPainter& ShellPainter();
void ClosePainter();

}  // namespace textscreen

#endif
