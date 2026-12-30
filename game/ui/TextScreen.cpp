// Text screens (ui/TextScreen.h): laying a screen's lines out, and the painter
// that draws with the menus' fonts (CFont), button icons and paper.
#include "ui/TextScreen.h"

#include <stdio.h>
#include <string.h>

#include "frontline/hooks.h"
#include "render/Color.h"
#include "render/Font.h"
#include "render/MakeShapeFile.h"
#include "render/Screen.h"
#include "render/Sprite.h"
#include "ui/ShellMenu.h"
#include "ui/studio/PolygonControl.h"
#include "world/LevelFile.h"

namespace textscreen {

static const float HINTS_LEFT = 126.0f;

void TextScreen::Clear() {
    m_numLines = 0;
    m_numHints = 0;
    m_numPictures = 0;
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
    line.glyph = NUM_GLYPHS;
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

void TextScreen::Button(Glyph glyph, float x, float y, const char* text) {
    if (m_numLines < MAX_LINES) {
        Text(STYLE_LABEL, TINT_NORMAL, ALIGN_LEFT, x, y, text);
        m_lines[m_numLines - 1].glyph = glyph;
    }
}

void TextScreen::Picture(const char* name, Tint tint, float x, float y, float height) {
    if (m_numPictures < MAX_PICTURES) {
        m_pictures[m_numPictures++] = {name, tint, x, y, height};
    }
}

void TextScreen::Draw(TextPainter& painter) const {
    painter.DrawPaper();
    for (int i = 0; i < m_numPictures; i++) {
        const PlacedPicture& picture = m_pictures[i];
        painter.DrawPicture(picture.name, picture.tint, picture.x, picture.y, picture.height);
    }
    painter.SetPageSize(m_pageSize);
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
        if (line.glyph != NUM_GLYPHS) {
            // As the disc's journals had them, around the middle of the letters.
            const float size = 1.35f * PAGE_TEXT;
            painter.DrawGlyph((Glyph)line.glyph, x - size - 6.0f, line.y - 0.3f * PAGE_TEXT - 0.5f * size, size);
        }
    }

    // The hints, centered as one row, right of the bank note.
    const float height = painter.LineHeight(STYLE_DETAIL);
    const float glyph = 1.4f * height;
    const float gap = 0.4f * height;
    float total = 0.0f;
    for (int i = 0; i < m_numHints; i++) {
        total += glyph + gap + painter.Measure(STYLE_DETAIL, m_hints[i].text);
    }
    float between = 2.0f * height;
    if (m_numHints > 1) {
        const float room = (PAPER_RIGHT - HINTS_LEFT - total) / (m_numHints - 1);
        between = room < between ? room : between;
        total += between * (m_numHints - 1);
    }
    float x = 0.5f * (HINTS_LEFT + PAPER_RIGHT - total);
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
        // (The last two have sizes of their own.)
        static const char* const kFonts[NUM_STYLES] = {
            "data\\MOHFL_exports\\Difficulty_.gfn",
            "data\\MOHFL_exports\\SaveContReplay.gfn",
            "data\\MOHFL_exports\\MissionLogRatingInfo.gfn",
            "data\\MOHFL_exports\\Difficulty_.gfn",
            "data\\MOHFL_exports\\Difficulty_.gfn",
        };
        for (int i = 0; i < NUM_STYLES; i++) {
            // (The disc's fonts have one size each: a page's worth needs the smaller one.)
            const char* font = i == STYLE_PAGE && NativeMode1999() ? kFonts[STYLE_ROW] : kFonts[i];
            m_files[i] = TLT_LoadFileFromShellBigFile(font, NULL);
            m_fonts[i] = new CFont((const char*)m_files[i], (ERenderPriority)0x6F);
            m_fonts[i]->SetScale(1.0f, 1.0f);
            m_fonts[i]->SetDepth(g_screen.GetDepthBufferMax());
            if (i >= STYLE_LABEL) {
                m_fonts[i]->SetSize(PAGE_TEXT);
            }
            float x, y, width;
            m_fonts[i]->Measure("Hg", &x, &y, &width, &m_heights[i]);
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
        m_paper = new CSprite("data\\MOHFL_exports\\Difficulty_master.gsh", CSprite::LOAD_SHELL, (ERenderPriority)0x34);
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
        delete m_paper;
        for (Named& named : m_named) {
            delete named.sprite;
        }
    }

    void DrawPaper() {
        const float right = SCREEN_WIDTH * g_screen.m_widthScale, bottom = SCREEN_HEIGHT * g_screen.m_heightScale;
        _spritepolyvert verts[4] = {
            {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, {0x80, 0x80, 0x80, 0x80}},
            {1.0f, 0.0f, right, 0.0f, 0.0f, {0x80, 0x80, 0x80, 0x80}},
            {1.0f, 1.0f, right, bottom, 0.0f, {0x80, 0x80, 0x80, 0x80}},
            {0.0f, 1.0f, 0.0f, bottom, 0.0f, {0x80, 0x80, 0x80, 0x80}},
        };
        m_paper->DrawPoly(verts, 4, CSprite::POLY_TRIANGLE_FAN);
    }

    void SetPageSize(float em) { m_fonts[STYLE_PAGE]->SetSize(em); }

    int Break(Style style, const char* text, int from, float room) { return m_fonts[style]->Break(text, from, room); }

    float LineHeight(Style style) { return m_heights[style]; }

    float Measure(Style style, const char* text) {
        if (text[0] == 0) {
            return 0.0f;
        }
        float x, y, width, height;
        m_fonts[style]->Measure(text, &x, &y, &width, &height);
        return width;
    }

    void Draw(Style style, Tint tint, float x, float y, const char* text) {
        // By Tint: ink.
        static const u8 kColors[NUM_TINTS][3] = {{0x04, 0x04, 0x04}, {0x11, 0x11, 0x10}, {0x1C, 0x01, 0x01}, {0x20, 0x20, 0x1F}};
        CFont* font = m_fonts[style];
        font->SetColor(CColor(kColors[tint][0], kColors[tint][1], kColors[tint][2], 0x80));
        if (style >= STYLE_LABEL) {
            font->DrawOn(x * g_screen.m_widthScale, y * g_screen.m_heightScale, text);
            return;
        }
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

    void DrawPicture(const char* name, Tint tint, float x, float y, float height) {
        CSprite* sprite = SpriteNamed(name);
        if (sprite == NULL) {
            return;
        }
        // (The quad is the whole texture: what's seen is in its middle.)
        float across, down;
        NativePictureSeen(&sprite->m_texture.m_native, &across, &down);
        const float whole = height / down;
        const float x0 = (x - 0.5f * whole) * g_screen.m_widthScale, x1 = (x + 0.5f * whole) * g_screen.m_widthScale;
        const float y0 = (y - 0.5f * (whole - height)) * g_screen.m_heightScale;
        const float y1 = y0 + whole * g_screen.m_heightScale;
        const u8 alpha = tint == TINT_FAINT ? 0x30 : 0x80;
        _spritepolyvert verts[4] = {
            {0.0f, 0.0f, x0, y0, 0.0f, {0x80, 0x80, 0x80, alpha}},
            {1.0f, 0.0f, x1, y0, 0.0f, {0x80, 0x80, 0x80, alpha}},
            {1.0f, 1.0f, x1, y1, 0.0f, {0x80, 0x80, 0x80, alpha}},
            {0.0f, 1.0f, x0, y1, 0.0f, {0x80, 0x80, 0x80, alpha}},
        };
        sprite->DrawPoly(verts, 4, CSprite::POLY_TRIANGLE_FAN);
    }

private:
    struct Named {
        const char* name;
        CSprite* sprite;
    };

    // Made as it's first drawn (NULL if there's no such picture).
    CSprite* SpriteNamed(const char* name) {
        for (Named& named : m_named) {
            if (named.name != NULL && strcmp(named.name, name) == 0) {
                return named.sprite;
            }
            if (named.name == NULL) {
                named.name = name;
                static const u8 kClear[4 * 4 * 4] = {};
                ShapeFile* file = NativeMakeShapeFile(kClear, 4, 4, "Native picture");
                Shape* shape = (Shape*)((u8*)file + file->firstShape);
                if (NativePictureNamed(name, shape->data)) {
                    named.sprite = new CSprite(file, (ERenderPriority)0x6E);
                } else {
                    TLT_CloseFile(file);
                }
                return named.sprite;
            }
        }
        return NULL;
    }

    Named m_named[12] = {};
    void* m_files[NUM_STYLES];
    CFont* m_fonts[NUM_STYLES];
    float m_heights[NUM_STYLES];
    CSprite* m_icons[NUM_GLYPHS];
    CSprite* m_paper;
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
