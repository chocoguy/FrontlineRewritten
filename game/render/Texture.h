// CTexture: a texture built from a shape. Hand-maintained.
#ifndef _GAME_TEXTURE_H_
#define _GAME_TEXTURE_H_

#include "types.h"
#include "core/GameTypes.h"
#include "frontline/scene.h"

struct Shape;
struct ShapeFile;

// size 0x40
class CTexture {
public:
    /* 0x00 */ PTR32(void) m_pData;  // ShapeFile* once loaded (offset in a texture pack file)
    /* 0x04 */ u8 unk_0x4[0x4];
    /* 0x08 */ NativeTexture m_native;
    /* 0x20 */ u8 unk_0x20[0x1C];
    /* 0x3C */ s32 m_width : 10;
    /* 0x3C */ s32 m_height : 10;
    /* 0x3E */ s32 m_numMips : 4;
    /* 0x3F */ s32 unk_bits : 8;

    CTexture() {}  // 0x800A9234
    void Set(ShapeFile* file, bool);  // 0x80082D6C
    void Set(Shape* shape, bool);  // 0x80082AB0
};
FILE_SIZE_ASSERT(CTexture, 0x40);  // also a record in texture pack files

#endif
