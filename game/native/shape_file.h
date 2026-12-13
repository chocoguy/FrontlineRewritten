// Native-only: shape files made in memory, for sprites the game draws like
// any other (CSprite(ShapeFile*, priority)). Implemented in hint_icons.cpp.
#ifndef FRONTLINE_NATIVE_SHAPE_FILE_H
#define FRONTLINE_NATIVE_SHAPE_FILE_H

#include "game/shape.h"

// A shape file holding `rgba` (width x height, both multiples of 4, rows of
// r, g, b, a bytes) as a GX RGBA8 texture, allocated as `name`.
ShapeFile* NativeMakeShapeFile(const u8* rgba, int width, int height, const char* name);

#endif
