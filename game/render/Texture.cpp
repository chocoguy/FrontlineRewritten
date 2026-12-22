#include "render/Texture.h"

#include <stdio.h>
#include <string.h>
#include "core/Main.h"
#include "render/Shape.h"

// Shape formats: the console's texture formats (NATIVE_TEXTURE_*), and 0x10.
#define SHAPE_FMT_RGB565 0x14
#define SHAPE_FMT_RGBA8 0x16
#define SHAPE_FMT_C4 0x18
#define SHAPE_FMT_C8 0x19
#define SHAPE_FMT_CMPR 0x1E

// Note: a shape without a valid palette reads the palette type from address 0, as in
// the original.
void CTexture::Set(Shape* shape, bool) {
    m_width = shape->width;
    m_height = shape->height;
    m_numMips = shape->mipLevels + 1;

    const int format = shape->format - 0x10;
    const bool indexed = shape->format == SHAPE_FMT_C4 || shape->format == SHAPE_FMT_C8;
    NativeTextureInit(&m_native, shape->data, shape->width, shape->height, format, 0, 0);
    if (indexed) {
        Shape* pal;
        if (shape->palette == 0) {
            pal = NULL;
        } else {
            pal = (Shape*)((u8*)shape + shape->palette);
            u8 type = pal->format;
            if (!(type == 0x20 || type == 0x21 || (u8)(type - 0x30) <= 1 || type == 0x32)) {
                pal = NULL;
            }
        }
        NativeTexturePalette(&m_native, pal->data, pal->format - 0x30, shape->format == SHAPE_FMT_C4 ? 16 : 256);
    }
    if (m_numMips > 1) {
        NativeTextureLevels(&m_native, m_numMips);
    }
    NativeTextureMade(&m_native);
    if (m_numMips > 1) {
        printf("Mipmaps! - [%d]\n", (int)m_numMips);
    }
}

void CTexture::Set(ShapeFile* file, bool unused) {
    // "SHPN": already swapped to little-endian (see ShapeFileFromBigEndian).
    if (strncmp(file->magic, "SHP", 3) != 0 || (file->magic[3] != 'G' && file->magic[3] != 'N')) {
        DebugMsg("Non GAMECUBE shape format!\n");
        return;
    }
    ShapeFileFromBigEndian(file);
    Set((Shape*)((u8*)file + file->firstShape), unused);
}
