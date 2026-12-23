// Text screens (ui/TextScreen.h): laying a screen's lines out, and the painter
// that draws with the disc's menu fonts (EA's FONT library, through CFont) and
// button icons.
#include "ui/TextScreen.h"

#include <stdio.h>
#include <string.h>

#include "ea/sys/fontdraw.h"
#include "render/Color.h"
#include "render/Font.h"
#include "render/Screen.h"
#include "render/Sprite.h"
#include "ui/ShellMenu.h"
#include "ui/studio/PolygonControl.h"
#include "world/LevelFile.h"

namespace textscreen {

void TextScreen::Clear() {
    m_numLines = 0;
    m_numHints = 0;
}

void TextScreen::Text(Style style, Tint tint, Align align, float x, float y, const char* text, float maxWidth) {
    if (m_numLines >= MAX_LINES) {
        return;
    }
    Line& line = m_lines[m_numLines++];
    line.style = style;
    line.tint = tint;
    line.align = align;
    line.x = x;
    line.y = y;
    line.maxWidth = maxWidth;
    snprintf(line.text, sizeof(line.text), "%s", text);
}

void TextScreen::Hint(Glyph glyph, const char* text) {
    if (m_numHints >= MAX_HINTS) {
        return;
    }
    ButtonHint& hint = m_hints[m_numHints++];
    hint.glyph = glyph;
    snprintf(hint.text, sizeof(hint.text), "%s", text);
}

void TextScreen::Draw(TextPainter& painter) const {
    for (int i = 0; i < m_numLines; i++) {
        const Line& line = m_lines[i];
        char text[MAX_TEXT + 4];
        strcpy(text, line.text);
        float width = painter.Measure(line.style, text);
        if (line.maxWidth > 0.0f && width > line.maxWidth) {
            size_t length = strlen(text);
            while (length > 0 && width > line.maxWidth) {
                length--;
                strcpy(text + length, "...");
                width = painter.Measure(line.style, text);
            }
        }
        const float x = line.align == ALIGN_LEFT ? line.x : line.align == ALIGN_CENTER ? line.x - 0.5f * width
                                                                                       : line.x - width;
        painter.Draw(line.style, line.tint, x, line.y, text);
    }

    // The hints, centered as one row.
    const float height = painter.LineHeight(STYLE_DETAIL);
    const float glyph = 1.4f * height;
    const float gap = 0.4f * height, between = 2.0f * height;
    float total = 0.0f;
    for (int i = 0; i < m_numHints; i++) {
        total += glyph + gap + painter.Measure(STYLE_DETAIL, m_hints[i].text) + (i > 0 ? between : 0.0f);
    }
    float x = 0.5f * (SCREEN_WIDTH - total);
    const float y = SCREEN_HEIGHT - 26.0f - height;
    for (int i = 0; i < m_numHints; i++) {
        painter.DrawGlyph(m_hints[i].glyph, x, y + 0.5f * (height - glyph), glyph);
        x += glyph + gap;
        painter.Draw(STYLE_DETAIL, TINT_NORMAL, x, y, m_hints[i].text);
        x += painter.Measure(STYLE_DETAIL, m_hints[i].text) + between;
    }
}

namespace {

class FontPainter : public TextPainter {
public:
    FontPainter() {
        // The Garamond the Mission Log and the memory card screens use.
        static const char* const kFonts[NUM_STYLES] = {
            "data\\MOHFL_exports\\Difficulty_.gfn",
            "data\\MOHFL_exports\\SaveContReplay.gfn",
            "data\\MOHFL_exports\\MissionLogRatingInfo.gfn",
        };
        for (int i = 0; i < NUM_STYLES; i++) {
            m_files[i] = TLT_LoadFileFromShellBigFile(kFonts[i], NULL);
            m_fonts[i] = new CFont((const char*)m_files[i], (ERenderPriority)0x6F);
            m_fonts[i]->SetScale(1.0f, 1.0f);
            m_fonts[i]->SetDepth(g_screen.GetDepthBufferMax());
            float x, y, width;
            FONT_getrecta(m_fonts[i]->m_font, "Hg", &x, &y, &width, &m_heights[i]);
        }
        // (The icons are named for the PS2's buttons.)
        static const char* const kIcons[NUM_GLYPHS] = {
            "data\\MOHFL_exports\\X_button.gsh",
            "data\\MOHFL_exports\\Tri_button.gsh",
            "data\\MOHFL_exports\\Cir_button.gsh",
            "data\\MOHFL_exports\\DPad_blank.gsh",
        };
        for (int i = 0; i < NUM_GLYPHS; i++) {
            m_icons[i] = new CSprite(kIcons[i], (CSprite::ESpriteLoadType)2, (ERenderPriority)0x6E);
            NativeHintIconLoaded(kIcons[i], m_icons[i]);
        }
    }
    ~FontPainter() {
        for (int i = 0; i < NUM_STYLES; i++) {
            delete m_fonts[i];
            TLT_CloseFile(m_files[i]);
        }
        for (int i = 0; i < NUM_GLYPHS; i++) {
            NativeHintIconUnloaded(m_icons[i]);
            delete m_icons[i];
        }
    }

    float LineHeight(Style style) { return m_heights[style]; }

    float Measure(Style style, const char* text) {
        if (text[0] == 0) {
            return 0.0f;
        }
        float x, y, width, height;
        FONT_getrecta(m_fonts[style]->m_font, text, &x, &y, &width, &height);
        return width;
    }

    void Draw(Style style, Tint tint, float x, float y, const char* text) {
        // By Tint. The fonts are full bright from about 0x46.
        static const u8 kColors[][3] = {{0x3C, 0x3A, 0x35}, {0x22, 0x21, 0x1E}, {0x46, 0x16, 0x11}};
        CFont* font = m_fonts[style];
        font->SetColor(CColor(kColors[tint][0], kColors[tint][1], kColors[tint][2], 0x80));
        font->DrawText(x * g_screen.m_widthScale, y * g_screen.m_heightScale, text);
    }

    void DrawGlyph(Glyph glyph, float x, float y, float size) {
        const float x0 = x * g_screen.m_widthScale, x1 = (x + size) * g_screen.m_widthScale;
        const float y0 = y * g_screen.m_heightScale, y1 = (y + size) * g_screen.m_heightScale;
        _spritepolyvert verts[4] = {
            {0.0f, 0.0f, x0, y0, 0.0f, {0x7F, 0x7F, 0x7F, 0x7F}},
            {1.0f, 0.0f, x1, y0, 0.0f, {0x7F, 0x7F, 0x7F, 0x7F}},
            {1.0f, 1.0f, x1, y1, 0.0f, {0x7F, 0x7F, 0x7F, 0x7F}},
            {0.0f, 1.0f, x0, y1, 0.0f, {0x7F, 0x7F, 0x7F, 0x7F}},
        };
        NativeHintIcon(m_icons[glyph])->DrawPoly(verts, 4, CSprite::POLY_TRIANGLE_FAN);
    }

private:
    void* m_files[NUM_STYLES];
    CFont* m_fonts[NUM_STYLES];
    float m_heights[NUM_STYLES];
    CSprite* m_icons[NUM_GLYPHS];
};

FontPainter* s_painter;

}  // namespace

TextPainter& ShellPainter() {
    if (s_painter == NULL) {
        s_painter = new FontPainter;
    }
    return *s_painter;
}

void ClosePainter() {
    delete s_painter;
    s_painter = NULL;
}

}  // namespace textscreen
