// Screens made only of text and button glyphs (ui/OwnScreens.h), on the paper of
// the disc's difficulty screen.
//
// A screen says what's on it, as styled lines at places on the menus' 640 x 448
// screen (TextScreen), and never how text is drawn: that's a TextPainter's. Sizes
// come from Measure and LineHeight, never from a font's own numbers.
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
    // Placed by the line they stand on, not by its top:
    STYLE_LABEL,  // the journals' titles and buttons
    STYLE_PAGE,   // their text, as large as SetPageSize says
    NUM_STYLES,
};

enum Tint {
    TINT_NORMAL,
    TINT_DIM,
    TINT_SELECTED,
    TINT_FAINT,  // what can't be had
    NUM_TINTS,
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
// The paper on it.
const float PAPER_LEFT = 66.0f, PAPER_RIGHT = 536.0f, PAPER_MIDDLE = 294.0f;
// The size of the journals' text in the mockup.
const float PAGE_TEXT = 22.4f;

// Draws text and glyphs. Text is the game's Latin-1; y is a line's top (but for
// STYLE_LABEL and STYLE_PAGE).
class TextPainter {
public:
    virtual void DrawPaper() = 0;
    virtual void SetPageSize(float em) = 0;
    // Where a line of `text` from `from` ends (CFont::Break).
    virtual int Break(Style style, const char* text, int from, float room) = 0;
    virtual float LineHeight(Style style) = 0;
    virtual float Measure(Style style, const char* text) = 0;
    virtual void Draw(Style style, Tint tint, float x, float y, const char* text) = 0;
    // A glyph `size` high and wide.
    virtual void DrawGlyph(Glyph glyph, float x, float y, float size) = 0;
    // A picture of content/hud's (overrides.json has the names), `height` high by what's
    // seen of it, its middle at `x`. Nothing if there's none of that name.
    virtual void DrawPicture(const char* name, Tint tint, float x, float y, float height) = 0;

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
    // One at a place of its own: its text starts at `x`, the glyph before it.
    void Button(Glyph glyph, float x, float y, const char* text);
    // DrawPicture's; `name` has to stay.
    void Picture(const char* name, Tint tint, float x, float y, float height);
    void SetPageSize(float em) { m_pageSize = em; }

    void Draw(TextPainter& painter) const;

    enum { MAX_LINES = 128, MAX_HINTS = 5, MAX_PICTURES = 4, MAX_TEXT = 128 };

private:
    struct Line {
        Style style;
        Tint tint;
        Align align;
        float x, y, maxWidth;
        int glyph;  // or NUM_GLYPHS
        char text[MAX_TEXT];
    };
    struct ButtonHint {
        Glyph glyph;
        char text[32];
    };
    struct PlacedPicture {
        const char* name;
        Tint tint;
        float x, y, height;
    };
    Line m_lines[MAX_LINES];
    PlacedPicture m_pictures[MAX_PICTURES];
    ButtonHint m_hints[MAX_HINTS];
    int m_numLines = 0;
    int m_numHints = 0;
    int m_numPictures = 0;
    float m_pageSize = PAGE_TEXT;
};

// The painter with the shell's fonts, icons and paper, made the first time (it reads
// them from the shell's big file). ClosePainter frees it with the shell.
TextPainter& ShellPainter();
void ClosePainter();

}  // namespace textscreen

#endif
