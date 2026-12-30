// CFont: text through the render list. Ours (frontline/letters.h) is queued a
// line at a time, as text. The disc's goes through EA's FONT library:
// FONT_drawtexta calls the driver, which collects the glyphs into stringPacket
// and queues it; Link then draws the glyphs as textured quads.
#include "frontline/hooks.h"
#include "render/Font.h"
#include "render/Screen.h"
#include "math/MathFun.h"
#include "render/RenderList.h"
#include "render/Shape.h"
#include "render/ScreenSpace.h"
#include "render/Viewport.h"
#include "ea/sys/fontdraw.h"
#include "frontline/scene.h"
#include "stdarg.h"
#include "stdio.h"
#include "string.h"

#define FONT_MAX_GLYPHS 256

// A glyph as queued (size 0x10).
struct CFontGlyph {
    /* 0x0 */ u8 width;
    /* 0x1 */ u8 height;
    /* 0x2 */ u16 texX;
    /* 0x4 */ u16 texY;
    /* 0x8 */ f32 x;
    /* 0xC */ f32 y;
};

// One string's draw (size 0x1010).
struct CFontPacket {
    /* 0x00 */ s32 numGlyphs;
    /* 0x04 */ f32 scaleX;
    /* 0x08 */ f32 scaleY;
    /* 0x0C */ CColor color;
    /* 0x10 */ CFontGlyph glyphs[FONT_MAX_GLYPHS];

    CFontPacket() : color(0, 0, 0, 0x80) {}
};

// A line of ours, as queued: this, then its text.
struct CLettersPacket {
    s32 numGlyphs;  // LETTERS, where a CFontPacket has its glyphs' number
    s32 length;     // of the text with its terminator, in fours
    f32 x, baseline;
    CColor color;
    NativeLetters look;
};
enum { LETTERS = -1, MAX_LINE = 256 };

static CFontPacket stringPacket;
static CFontDriver g_FontDriver;
static CRenderList* g_pRenderList;
static CScreen* g_pScreen;
static bool g_bReady;
static CFont* g_pCurrentFont;  // the CFont being created (for CreateFont)
static float g_ScreenXOffset;
static float g_ScreenYOffset;

void CFontDriver::DestroyFont(FONT*) {}

// Builds the font's texture from the Shape inside the font file.
void CFontDriver::CreateFont(FONT* font) {
    if (g_pCurrentFont == NULL) {
        return;
    }
    Shape* shape = (Shape*)((u8*)font + font->shapeOffset);
    CFontTexture* texture = (CFontTexture*)operator new(sizeof(CFontTexture));
    if (texture != NULL) {
        memset(texture, 0, sizeof(CFontTexture));
    }
    texture->Set(shape, false);
    texture->m_font = font;
    g_pCurrentFont->m_texture = texture;
    texture->m_owner = g_pCurrentFont;
    font->user = g_pCurrentFont;
}

void CFontDriver::EndDraw(FONT* font) {
    CFont* owner = (CFont*)font->user;
    FONT* f = owner->m_font;
    CColor color = *(CColor*)&f->color;
    stringPacket.color.g = color.g;
    stringPacket.color.r = color.r;
    stringPacket.color.b = color.b;
    stringPacket.color.a = color.a;
    stringPacket.scaleX = f->scaleX;
    stringPacket.scaleY = f->scaleY;
    g_pRenderList->Render(*owner, &stringPacket);
}

void CFontDriver::StartDraw(FONT*) {
    stringPacket.numGlyphs = 0;
}

void CFontDriver::Draw(FONT*, const FONTCHAR* ch, float x, float y) {
    stringPacket.glyphs[stringPacket.numGlyphs].width = ch->width;
    stringPacket.glyphs[stringPacket.numGlyphs].height = ch->height;
    stringPacket.glyphs[stringPacket.numGlyphs].texX = ch->texX;
    stringPacket.glyphs[stringPacket.numGlyphs].texY = ch->texY;
    stringPacket.glyphs[stringPacket.numGlyphs].x = x + ch->xOffset;
    stringPacket.glyphs[stringPacket.numGlyphs].y = y + ch->yOffset;
    stringPacket.numGlyphs++;
}

CFontDriver::~CFontDriver() {}

// A queued glyph's place on the screen, in whole pixels (the console's
// vertices had 16-bit ones), and in the texture.
struct GlyphBox {
    s16 x0, y0, x1, y1;
    f32 u0, v0, u1, v1;
};
static GlyphBox BoxOf(const CFontGlyph& glyph, const CFontPacket& packet, const CTexture& texture) {
    const f32 sx = packet.scaleX, sy = packet.scaleY;
    const s16 texWidth = texture.m_width;
    const s32 texHeight = texture.m_height;
    GlyphBox box;
    box.x0 = (s16)(sx * glyph.x);
    box.y0 = (s16)(sy * glyph.y);
    box.x1 = (s16)(sx * (glyph.x + glyph.width));
    box.y1 = (s16)(sy * (glyph.y + glyph.height));
    if (NativeMode1999()) {  // its pixels are two by two of the screen's: one half-way on two is a blur
        const int left = (box.x0 + 1) & ~1, top = (box.y0 + 1) & ~1;
        box.x1 += left - box.x0;
        box.y1 += top - box.y0;
        box.x0 = left;
        box.y0 = top;
    }
    box.u0 = (float)glyph.texX / (float)texWidth;
    box.u1 = (float)(glyph.texX + glyph.width) / (float)texWidth;
    box.v0 = (float)glyph.texY / (float)texHeight;
    box.v1 = (float)(glyph.texY + glyph.height) / (float)texHeight;
    return box;
}

// Draws the queued strings.
void CFont::Link(CDmaTag* tags, CDmaPacket&) {
    if (tags == NULL) {
        return;
    }
    const CScreenSpace screen;
    NativeFlatBegin(NATIVE_PART_2D, screen.m_view);
    if (!NativeLettersReady()) {
        NativeFlatMaterial(&m_texture->m_native, NATIVE_BRIGHT_TWICE);
    }
    for (CDmaTag* tag = tags; tag != NULL; tag = tag->m_next) {
        const CFontPacket* p = (const CFontPacket*)tag->m_data;
        if (p->numGlyphs == LETTERS) {
            const CLettersPacket* line = (const CLettersPacket*)tag->m_data;
            NativeLettersDraw(&line->look, (const char*)(line + 1), line->x, line->baseline,
                              VtxColors(line->color.r, line->color.g, line->color.b, line->color.a));
            continue;
        }
        const u32 color = VtxColors(p->color.r, p->color.g, p->color.b, p->color.a);
        for (int i = 0; i < p->numGlyphs; i++) {
            const GlyphBox box = BoxOf(p->glyphs[i], *p, *m_texture);
            NativeCorner* corner = NativeFlatShape(4, 0);
            NativeCornerSet(corner++, box.x0, box.y0, 0.0f, color, box.u0, box.v0);
            NativeCornerSet(corner++, box.x1, box.y0, 0.0f, color, box.u1, box.v0);
            NativeCornerSet(corner++, box.x1, box.y1, 0.0f, color, box.u1, box.v1);
            NativeCornerSet(corner++, box.x0, box.y1, 0.0f, color, box.u0, box.v1);
        }
    }
    NativeFlatEnd();
}

// Copies the string's header and glyphs, or the line, into the packet.
int CFont::Render(CDmaPacket& packet, void* data) {
    if (*(s32*)data == LETTERS) {
        const u32 size = sizeof(CLettersPacket) + ((CLettersPacket*)data)->length;
        memcpy(packet.m_ptr, data, size);
        packet.m_ptr += size;
        return 0;
    }
    CFontPacket* p = (CFontPacket*)data;
    *(s32*)packet.m_ptr = p->numGlyphs;
    packet.m_ptr += 4;
    *(f32*)packet.m_ptr = p->scaleX;
    packet.m_ptr += 4;
    *(f32*)packet.m_ptr = p->scaleY;
    packet.m_ptr += 4;
    CColor* c = (CColor*)packet.m_ptr;
    c->r = p->color.r;
    c->g = p->color.g;
    c->b = p->color.b;
    c->a = p->color.a;
    packet.m_ptr += 4;
    u32 size = p->numGlyphs * sizeof(CFontGlyph);
    memcpy(packet.m_ptr, p->glyphs, size);
    packet.m_ptr += size;
    return 0;
}

float CFont::GetHeight() {
    return m_font->height;
}

void CFont::SetHeight(float height) {
    m_font->height = height;
}

void CFont::SetScale(float x, float y) {
    m_font->scaleX = x;
    m_font->scaleY = y;
}

void CFont::GetScale(float& x, float& y) {
    x = m_font->scaleX;
    y = m_font->scaleY;
}

void CFont::SetDepth(unsigned long depth) {
    m_font->depth = *(f32*)&depth;
}

CColor CFont::GetColor() {
    CColor color = *(CColor*)&m_font->color;
    return CColor(color.r, color.g, color.b, color.a);
}

void CFont::SetColor(CColor color) {
    m_font->color = *(u32*)&color;
}

// x for `text` to be centered in the viewport.
static inline float CenteredX(CFont* font, const char* text) {
    CScreen* screen = CScreen::GetCurrent();
    float width = screen->GetWidth() * g_viewport.m_width;
    float scale = screen->GetWidthScale();
    float center = (width * 0.5f + screen->GetWidth() * g_viewport.m_left) / scale;
    float rx, ry, w, h;
    font->Measure(text, &rx, &ry, &w, &h);
    return -(w * 0.5f - center) * screen->GetWidthScale();
}

void CFont::DrawTextCenteredF(float y, const char* fmt, ...) {
    char text[256];
    va_list args;
    va_start(args, fmt);
    vsprintf(text, fmt, args);
    va_end(args);
    DrawText(CenteredX(this, text), y, text);
}

void CFont::DrawTextCentered(float y, const char* text) {
    DrawText(CenteredX(this, text), y, text);
}

void CFont::DrawText(float x, float y, const char* text) {
    x += g_nativeHudShift;
    if (NativeLettersReady()) {
        DrawLetters(x, y, text);
        return;
    }
    float sx = m_font->scaleX;
    float sy = m_font->scaleY;
    if (strlen(text) != 0) {
        m_font->user = this;
        FONT_drawtexta(m_font, text, x / sx, y / sy);
    }
}

// Our letters in place of the disc font's: as large, and standing on the same
// line.
void CFont::SizeLetters() {
    float y, capital, small, narrow, wide;
    FONT_getrecta(m_font, "H", NULL, &y, NULL, &capital);
    FONT_getrecta(m_font, "x", NULL, NULL, NULL, &small);
    m_baseline = y + capital;
    m_lineHeight = m_font->ascent + m_font->descent;
    // (In a typewriter font an "i" takes as much room as an "M".)
    FONT_getrecta(m_font, "MiiiiiiiiiiiM", NULL, NULL, &narrow, NULL);
    FONT_getrecta(m_font, "MMMMMMMMMMMMM", NULL, NULL, &wide, NULL);
    m_letters = NativeLettersLike(capital, small, narrow > 0.98f * wide);
    m_sized = false;
}

// How `line` is drawn: in no more room than it took in the disc's font, or hardly.
NativeLetters CFont::Fit(const char* line) {
    const float scale = m_font->scaleX;
    NativeLetters look = m_letters;
    if (!m_sized) {
        m_font->scaleX = 1.0f;
        float room;
        FONT_getrecta(m_font, line, NULL, NULL, &room, NULL);
        m_font->scaleX = scale;
        look = NativeLettersFit(m_letters, line, room);
    }
    // Across and down can be scaled apart (split screen).
    look.em *= m_font->scaleY;
    look.narrow *= scale / m_font->scaleY;
    return look;
}

int CFont::Break(const char* text, int from, float room) {
    int end = from;
    for (int at = from; text[at] != 0 && text[at] != '\n';) {
        while (text[at] == ' ') {
            at++;
        }
        while (text[at] != 0 && text[at] != ' ' && text[at] != '\n') {
            at++;
        }
        if (end != from && at - from < MAX_LINE) {
            char line[MAX_LINE];
            memcpy(line, text + from, at - from);
            line[at - from] = 0;
            float x, y, width, height;
            Measure(line, &x, &y, &width, &height);
            if (width > room) {
                break;
            }
        }
        end = at;
    }
    return end;
}

void CFont::SetSize(float em) {
    m_letters = NativeLettersOf(em);
    m_sized = true;
}

void CFont::DrawOn(float x, float baseline, const char* text) {
    DrawText(x, baseline - m_baseline * m_font->scaleY, text);
}

void CFont::DrawEndingAt(float right, float baseline, const char* text) {
    float x, y, width, height;
    Measure(text, &x, &y, &width, &height);
    DrawOn(right - width, baseline, text);
}

// The next line of `text`, or false after the last.
static bool NextLine(const char*& text, char (&line)[MAX_LINE]) {
    if (*text == 0) {
        return false;
    }
    int length = 0;
    for (; *text != 0 && *text != '\n'; text++) {
        if (length < MAX_LINE - 1) {
            line[length++] = *text;
        }
    }
    line[length] = 0;
    if (*text == '\n') {
        text++;
    }
    return true;
}

void CFont::Measure(const char* text, float* x, float* y, float* width, float* height) {
    FONT_getrecta(m_font, text, x, y, width, height);
    if (!NativeLettersReady() || *text == 0) {
        return;
    }
    *width = 0.0f;
    char line[MAX_LINE];
    while (NextLine(text, line)) {
        const NativeLetters look = Fit(line);
        const float w = NativeLettersWidth(&look, line);
        *width = w > *width ? w : *width;
    }
}

void CFont::DrawLetters(float x, float y, const char* text) {
    struct {
        CLettersPacket line;
        char text[MAX_LINE];
    } packet;
    const CColor color = GetColor();
    y += m_baseline * m_font->scaleY;
    for (; NextLine(text, packet.text); y += (int)(m_font->scaleY * m_lineHeight)) {
        if (packet.text[0] == 0) {
            continue;
        }
        packet.line.numGlyphs = LETTERS;
        packet.line.length = (strlen(packet.text) + 4) & ~3;
        packet.line.x = x;
        packet.line.baseline = y;
        packet.line.color = color;
        packet.line.look = Fit(packet.text);
        g_pRenderList->Render(*this, &packet);
    }
}

void CFont::InitClass(CRenderList* renderList, CScreen* screen) {
    g_pRenderList = renderList;
    g_pScreen = screen;
    g_ScreenXOffset = 2048.0f - (screen->GetWidth() >> 1);
    g_ScreenYOffset = 2048.0f - (g_pScreen->GetHeight() >> 1);
    FONT_installdriver(&g_FontDriver);
    FONT_init();
    g_bReady = true;
}

CFont::~CFont() {
    g_pRenderList->UnRegister(*this);
    FONT_destroy(m_font);
    m_font = NULL;
}

CFont::CFont(const char* data, ERenderPriority priority) {
    m_type = priority;
    g_pCurrentFont = this;
    m_font = FONT_create(data);
    g_pCurrentFont = NULL;
    SizeLetters();
    g_pRenderList->Register(*this);
}
