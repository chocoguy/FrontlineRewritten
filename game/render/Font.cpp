// CFont: text through EA's FONT library. FONT_drawtexta calls the driver,
// which collects the glyphs into stringPacket and queues it on the render
// list; Link then draws the glyphs as textured quads.
#include "render/Font.h"
#include "render/Screen.h"
#include "math/MathFun.h"
#include "render/RenderList.h"
#include "render/Shape.h"
#include "render/ScreenSpace.h"
#include "render/Viewport.h"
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
    NativeFlatMaterial(&m_texture->m_native, NATIVE_BRIGHT_TWICE);
    for (CDmaTag* tag = tags; tag != NULL; tag = tag->m_next) {
        const CFontPacket* p = (const CFontPacket*)tag->m_data;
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

// Copies the string's header and glyphs into the packet.
int CFont::Render(CDmaPacket& packet, void* data) {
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
static inline float CenteredX(FONT* font, const char* text) {
    CScreen* screen = CScreen::GetCurrent();
    float width = screen->GetWidth() * g_viewport.m_width;
    float scale = screen->GetWidthScale();
    float center = (width * 0.5f + screen->GetWidth() * g_viewport.m_left) / scale;
    float rx, ry, w, h;
    FONT_getrecta(font, text, &rx, &ry, &w, &h);
    return -(w * 0.5f - center) * screen->GetWidthScale();
}

void CFont::DrawTextCenteredF(float y, const char* fmt, ...) {
    char text[256];
    va_list args;
    va_start(args, fmt);
    vsprintf(text, fmt, args);
    va_end(args);
    DrawText(CenteredX(m_font, text), y, text);
}

void CFont::DrawTextCentered(float y, const char* text) {
    DrawText(CenteredX(m_font, text), y, text);
}

void CFont::DrawText(float x, float y, const char* text) {
    x += g_nativeHudShift;
    float sx = m_font->scaleX;
    float sy = m_font->scaleY;
    if (strlen(text) != 0) {
        m_font->user = this;
        FONT_drawtexta(m_font, text, x / sx, y / sy);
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
    g_pRenderList->Register(*this);
}
