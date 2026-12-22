// 2D sprites: screen-space images and polygons, queued through the render
// list and drawn together.
#include "render/Sprite.h"
#include "core/Main.h"
#include "render/Screen.h"
#include "core/GameConfig.h"
#include "math/MathFun.h"
#include "render/RenderList.h"
#include "render/Shape.h"
#include "world/LevelFile.h"
#include "render/ScreenSpace.h"
#include "render/Viewport.h"
#include "frontline/scene.h"

static CSpriteNoTextureBin g_SpriteNoTexture;
static CSpriteDrawContext g_DrawContext;
static float g_HeightScale = 1.0f;
static CRenderList* g_pRenderList;
static CScreen* g_pScreen;
static float g_ScreenXOffset;
static float g_ScreenYOffset;

void CSpriteNoTextureBin::Link(CDmaTag*, CDmaPacket&) {}

int CSpriteNoTextureBin::Render(CDmaPacket&, void*) {
    return 0;
}

CSprite::CSprite(const char* name, CSprite::ESpriteLoadType type, ERenderPriority priority) {
    int size;
    m_type = priority;
    m_file = NULL;
    if (name == NULL) {
        return;
    }

    ShapeFile* file;
    switch (type) {
    case LOAD_BRIEFING_LOG:
        file = (ShapeFile*)TLT_LoadFileFromShellBriefingLogBigFile(name, &size);
        break;
    case LOAD_SHELL:
        file = (ShapeFile*)TLT_LoadFileFromShellBigFile(name, &size);
        break;
    case LOAD_SLIDES:
        file = (ShapeFile*)TLT_LoadFileFromSlidesBigFile(name, &size);
        break;
    default:
        file = (ShapeFile*)TLT_LoadFileFromLevelBigFile(name, &size);
        break;
    }
    if (file == NULL) {
        DebugMsg("CSprite::CSprite(%s):  TLT_LoadFile... FAILED!!!\n", name);
        return;
    }
    // "SHPN": already swapped to little-endian (see ShapeFileFromBigEndian).
    if (file->magic[0] != 'S' || file->magic[1] != 'H' || file->magic[2] != 'P' ||
        (file->magic[3] != 'G' && file->magic[3] != 'N')) {
        DebugMsg("CCSprite::CCSprite():  File is not a GAMECUBE Shape, type = %s\n", file);
        return;
    }
    m_file = file;
    g_pRenderList->Register(*this);
    m_texture.Set(m_file, false);
}

CSprite::CSprite(ShapeFile* file, ERenderPriority priority) {
    m_type = priority;
    m_file = file;
    g_pRenderList->Register(*this);
    m_texture.Set(m_file, false);
}

CSprite::~CSprite() {
    g_pRenderList->UnRegister(*this);
    if (m_file != NULL) {
        TLT_CloseFile(m_file);
        m_file = NULL;
    }
}

void CSprite::InitClass(CRenderList* renderList, CScreen* screen) {
    g_pRenderList = renderList;
    renderList->Register(g_SpriteNoTexture);
    g_pScreen = screen;
    g_ScreenXOffset = 2048.0f - (screen->GetWidth() >> 1);
    float halfHeight = g_pScreen->GetHeight() >> 1;
    g_HeightScale = 1.4285715f;
    g_HeightScale = 1.4285715f * 0.5f;
    g_ScreenYOffset = 2048.0f - halfHeight;
}

void CSprite::Draw(float x, float y, CColor color) {
    if (g_config.noSprites) {
        return;
    }
    g_DrawContext.sprite = this;
    g_DrawContext.type = 0;
    g_DrawContext.x = x;
    g_DrawContext.y = y;
    g_DrawContext.color.r = color.r;
    g_DrawContext.color.g = color.g;
    g_DrawContext.color.b = color.b;
    g_DrawContext.color.a = color.a;
    g_pRenderList->Render(*this, &g_DrawContext);
}

void CSprite::DrawPoly(_spritepolyvert* verts, int numVerts, CSprite::EPolyPrimType prim) {
    if (g_config.noSprites) {
        return;
    }
    g_DrawContext.verts = verts;
    g_DrawContext.numVerts = numVerts;
    g_DrawContext.sprite = this;
    g_DrawContext.type = 1;
    g_DrawContext.prim = prim;
    g_pRenderList->Render(*this, &g_DrawContext);
}

void CSprite::DrawPolyNoTex(_spritepolyvert* verts, int numVerts, CSprite::EPolyPrimType prim) {
    if (g_config.noSprites) {
        return;
    }
    g_DrawContext.verts = verts;
    g_DrawContext.numVerts = numVerts;
    g_DrawContext.prim = prim;
    g_DrawContext.sprite = NULL;
    g_DrawContext.type = 1;
    g_pRenderList->Render(g_SpriteNoTexture, &g_DrawContext);
}

// Copies the draw (and its vertices) into the packet.
int CSprite::Render(CDmaPacket& packet, void* data) {
    CSpriteDrawContext* ctx = (CSpriteDrawContext*)data;
    switch (ctx->type) {
    case 0:
        *(CSpriteDrawContext*)packet.m_ptr = *ctx;
        ((CSpriteDrawContext*)packet.m_ptr)->x += g_nativeHudShift;
        packet.m_ptr += sizeof(CSpriteDrawContext);
        break;
    case 1: {
        int n = ctx->numVerts;
        _spritepolyvert* v = ctx->verts;
        *(CSpriteDrawContext*)packet.m_ptr = *ctx;
        packet.m_ptr += sizeof(CSpriteDrawContext);
        for (int i = 0; i < n; i++) {
            *(_spritepolyvert*)packet.m_ptr = v[i];
            ((_spritepolyvert*)packet.m_ptr)->x += g_nativeHudShift;
            packet.m_ptr += sizeof(_spritepolyvert);
        }
        break;
    }
    }
    return 0;
}

// A queued image's corners on the screen, in whole pixels (the console's vertices
// had 16-bit ones).
struct SpriteBox {
    s16 x0, y0, x1, y1;
};
static SpriteBox BoxOf(const CSpriteDrawContext& ctx, const CTexture& texture) {
    // At its size, top-left at (x, y).
    float x0 = ctx.x;
    float y0 = ctx.y;
    float x1 = (float)texture.m_width * g_screen.m_widthScale + x0;
    float y1 = (float)(u16)(texture.m_height * g_HeightScale) * g_screen.m_heightScale + y0;
    SpriteBox box = {(s16)x0, (s16)y0, (s16)x1, (s16)y1};
    return box;
}

// Draws the queued images and polygons.
void CSprite::Link(CDmaTag* tags, CDmaPacket&) {
    if (tags == NULL) {
        return;
    }
    const CScreenSpace screen;
    // Before the weapon in hand it's a muzzle flash.
    NativeFlatBegin(m_type < RENDER_TYPE_WEAPON ? NATIVE_PART_FLASH : NATIVE_PART_2D, screen.m_view);
    NativeFlatMaterial(&m_texture.m_native, NATIVE_BRIGHT_ONCE);
    for (CDmaTag* tag = tags; tag != NULL; tag = tag->m_next) {
        const CSpriteDrawContext* ctx = (CSpriteDrawContext*)tag->m_data;
        if (ctx->type == 0) {
            const SpriteBox box = BoxOf(*ctx, m_texture);
            const u32 color = VtxColors(ctx->color.r, ctx->color.g, ctx->color.b, ctx->color.a);
            NativeCorner* corner = NativeFlatShape(4, 0);
            NativeCornerSet(corner++, box.x0, box.y0, 0.0f, color, 0.0f, 0.0f);
            NativeCornerSet(corner++, box.x1, box.y0, 0.0f, color, 1.0f, 0.0f);
            NativeCornerSet(corner++, box.x1, box.y1, 0.0f, color, 1.0f, 1.0f);
            NativeCornerSet(corner++, box.x0, box.y1, 0.0f, color, 0.0f, 1.0f);
        } else if (ctx->type == 1) {
            const _spritepolyvert* v = (const _spritepolyvert*)(ctx + 1);
            NativeCorner* corner = NativeFlatShape(ctx->numVerts, ctx->prim == POLY_TRIANGLES);
            for (int i = 0; i < ctx->numVerts; i++, v++) {
                NativeCornerSet(corner++, (s16)v->x, (s16)v->y, 10.0f,
                                VtxColors(v->color[0], v->color[1], v->color[2], v->color[3]), v->u, v->v);
            }
        }
    }
    NativeFlatEnd();
}

void CSprite::Unload() {
    if (m_file != NULL) {
        TLT_CloseFile(m_file);
        m_file = NULL;
    }
}
