// IStudio polygon control.
#include "ui/studio/PolygonControl.h"
#include "ui/ShellMenu.h"
#include "render/Screen.h"
#include "ui/studio/UISUtils.h"
#include "ui/studio/ExportDefs.h"
#include "math/MatrixStack.h"
#include "render/Font.h"
#include "render/Sprite.h"
#include "world/LevelFile.h"
#include "ui/studio/UISTypes.h"
#include "string.h"

// Vertex color channel: half of the tinted value, at most 0x7F.
static inline u8 TintChannel(u8 value, float mul, float add) {
    u8 c = 0.5f * (mul * (value + add));
    if (c > 0x7F) {
        c = 0x7F;
    }
    return c;
}

void TibPolyProcessFnc(void* p, unsigned long event, unsigned long numParams,
                       UISParam_t* params, UISParam_t* results) {
    TibPolyData_t* data = (TibPolyData_t*)p;

    switch (event) {
    case (unsigned long)-1:
        TibPolyInit(data);
        break;
    case (unsigned long)-2:
        TibPolyDraw(data);
        break;
    case (unsigned long)-3:
        if (data->library >= 0) {
            CSprite* sprite = LibraryInfo[data->library].images[data->imageIndex];
            if (sprite != NULL) {
                NativeHintIconUnloaded(sprite);
                delete sprite;
                LibraryInfo[data->library].images[data->imageIndex] = NULL;
            }
        }
        break;
    case 0: {
        TibPolyVert_t* v = &data->verts[(s32)params[0].value];
        v->x = *(f32*)&params[1].value;
        v->y = *(f32*)&params[2].value;
        break;
    }
    case 1: {
        TibPolyVert_t* v = &data->verts[(s32)params[0].value];
        v->u = *(f32*)&params[1].value;
        v->v = *(f32*)&params[2].value;
        break;
    }
    case 2: {
        // params: vertex (-1 = all), r, g, b
        s32 which = params[0].value;
        u32 r = params[1].value;
        u32 g = params[2].value;
        u32 b = params[3].value;
        if (which == -1) {
            for (int i = 3; i >= 0; i--) {
                data->verts[i].color[0] = r;
                data->verts[i].color[2] = b;
                data->verts[i].color[1] = g;
            }
            break;
        }
        data->verts[which].color[0] = r;
        data->verts[which].color[2] = b;
        data->verts[which].color[1] = g;
        break;
    }
    case 3: {
        // params: vertex (-1 = all), alpha
        s32 which = params[0].value;
        u32 a = params[1].value;
        if (which == -1) {
            for (int i = 3; i >= 0; i--) {
                data->verts[i].color[3] = a;
            }
            break;
        }
        data->verts[which].color[3] = a;
        break;
    }
    case 4:
        data->field_0x6 = params[0].value;
        break;
    case 5:
        // params: image (low 16 bits) and library (high 16 bits), or library, image
        if (numParams == 1) {
            data->imageIndex = params[0].value;
            data->library = params[0].value >> 16;
        } else {
            data->imageIndex = params[1].value;
            data->library = params[0].value;
        }
        TibPolyInit(data);
        break;
    }
}

// D-Day's opening poem is pictures of its lines on the disc. Here they are as
// text, in the font its script came with.
static CFont* s_poemFont;

// The line picture `name` shows: "" for the two empty ones, NULL if it's none.
static const char* PoemLine(const char* name) {
    static const char* const lines[] = {
        "And when he gets to Heaven,", "To Saint Peter he will tell:", "One more soldier reporting sir -",
        "I've served my time in Hell.", "June 6, 1944", "", "",
    };
    const char* number = strstr(name, "DDayIntro_Line");
    if (number == NULL || !NativeLettersReady()) {
        return NULL;
    }
    const int line = number[strlen("DDayIntro_Line")] - '1';
    return line >= 0 && line < 7 ? lines[line] : NULL;
}

// Loads the image with a render priority chosen by library and name.
void TibPolyInit(TibPolyData_t* data) {
    if (!(data->flags & TIBPOLY_TEXTURED) || data->library < 0) {
        return;
    }
    IStudioLibrary* lib = &LibraryInfo[data->library];
    if (lib->images[data->imageIndex] != NULL) {
        return;
    }

    if (s_poemFont == NULL && PoemLine(lib->imageNames[data->imageIndex]) != NULL) {
        const char* file = (const char*)TLT_LoadFileFromShellBigFile("data\\pausescreen\\DDayIntro.gfn", NULL);
        s_poemFont = file != NULL ? new CFont(file, (ERenderPriority)0x6F) : NULL;
    }

    CSprite* sprite;
#define NAME LibraryInfo[data->library].imageNames[data->imageIndex]
#define LOAD(type, prio) new CSprite(NAME, (CSprite::ESpriteLoadType)(type), (ERenderPriority)(prio))
    if (data->library == 0xB) {
        sprite = LOAD(3, 0xB);
    } else if (strstr(lib->imageNames[data->imageIndex], "master") != NULL ||
               strstr(NAME, "master") != NULL) {
        sprite = LOAD(2, 0xB);
    } else if (data->library == 0xC) {
        sprite = LOAD(2, 0x5C);
    } else if (data->library == 0xD) {
        if (strstr(NAME, "Logo") != NULL) {
            sprite = LOAD(2, 0x52);
        } else if (strstr(NAME, "HL") != NULL) {
            sprite = LOAD(2, 0x48);
        } else if (strstr(NAME, "pistol") != NULL) {
            sprite = LOAD(2, 0x48);
        } else if (strstr(NAME, "TXT") != NULL) {
            sprite = LOAD(2, 0x3E);
        } else if (strstr(NAME, "can") != NULL) {
            sprite = LOAD(2, 0x34);
        } else if (strstr(NAME, "case") != NULL) {
            sprite = LOAD(2, 0x2A);
        } else if (strstr(NAME, "folder") != NULL) {
            sprite = LOAD(2, 0x20);
        } else if (strstr(NAME, "smoke_") != NULL) {
            sprite = LOAD(2, 0x25);
        } else {
            sprite = LOAD(2, 0xC);
        }
    } else {
        sprite = LOAD(2, 0xC);
    }
#undef LOAD
#undef NAME
    LibraryInfo[data->library].images[data->imageIndex] = sprite;
    NativeHintIconLoaded(lib->imageNames[data->imageIndex], sprite);
}

void TibPolyDraw(TibPolyData_t* data) {
    if (g_Shell.field_0x19A7 && !g_Shell.field_0x199B && data->library == 0xC) {
        return;
    }
    float* add = UISGetColorAdditive();
    float* mul = UISGetColorMultipler();

    _spritepolyvert verts[4];
    TibPolyVert_t* src = data->verts;
    _spritepolyvert* dst = verts;
    for (int i = 0; i < 4; i++, src++, dst++) {
        CVector3 pos;
        CVector3 in;
        in.x = src->x;
        in.y = src->y;
        in.z = src->z;
        g_matStack->Top()->TransformPoint(pos, in);
        dst->x = pos.x * g_screen.m_widthScale;
        dst->y = pos.y * g_screen.m_heightScale;
        dst->z = pos.z;
        if ((data->flags & TIBPOLY_TINTED) || !(data->flags & TIBPOLY_TEXTURED)) {
            dst->color[0] = TintChannel(src->color[0], mul[0], add[0]);
            dst->color[1] = TintChannel(src->color[1], mul[1], add[1]);
            dst->color[2] = TintChannel(src->color[2], mul[2], add[2]);
            dst->color[3] = TintChannel(src->color[3], mul[3], add[3]);
        } else {
            dst->color[0] = 0x7F;
            dst->color[1] = 0x7F;
            dst->color[2] = 0x7F;
            dst->color[3] = 0x7F;
        }
        dst->u = src->u;
        dst->v = src->v;
    }

    // One that covers the 4:3 screen covers a level's wider one too: the pause
    // menu's darkening, and the black that D-Day's poem fades out of. (The
    // shell's screens have no margin.)
    const float right = 640.0f * g_screen.m_widthScale, bottom = 448.0f * g_screen.m_heightScale;
    if (verts[0].x <= 0.0f && verts[0].y <= 0.0f && verts[2].x >= right && verts[2].y >= bottom) {
        const float margin = g_nativeWideMargin * g_screen.m_widthScale;
        verts[0].x -= margin;
        verts[1].x += margin;
        verts[2].x += margin;
        verts[3].x -= margin;
    }

    // The quad always maps the whole image (the vertex UVs are ignored).
    verts[0].u = 0.0f;
    verts[1].u = 1.0f;
    verts[2].u = 1.0f;
    verts[3].u = 0.0f;
    verts[0].v = 0.0f;
    verts[1].v = 0.0f;
    verts[2].v = 1.0f;
    verts[3].v = 1.0f;

    if (data->flags & TIBPOLY_TEXTURED) {
        if (data->library >= 0) {
            const char* line = PoemLine(LibraryInfo[data->library].imageNames[data->imageIndex]);
            if (line != NULL && s_poemFont != NULL) {
                // (In the middle, and standing where the picture's does.)
                s_poemFont->SetColor(CColor(verts[0].color[0], verts[0].color[1], verts[0].color[2], verts[0].color[3]));
                // (As large as in the pictures, which were bold.)
                const float larger = 1.2f;
                s_poemFont->SetScale(larger, larger);
                s_poemFont->DrawTextCentered(verts[0].y + 17.0f - 16.0f * larger, line);
                return;
            }
            NativeHintIcon(LibraryInfo[data->library].images[data->imageIndex])
                ->DrawPoly(verts, 4, (CSprite::EPolyPrimType)5);
        }
    } else {
        CSprite::DrawPolyNoTex(verts, 4, (CSprite::EPolyPrimType)5);
    }
}
