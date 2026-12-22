// Shape files made in memory, for sprites the game draws like
// any other (CSprite(ShapeFile*, priority)). Implemented in hint_icons.cpp.
#ifndef FRONTLINE_NATIVE_SHAPE_FILE_H
#define FRONTLINE_NATIVE_SHAPE_FILE_H

#include "render/Shape.h"

// A shape file holding `rgba` (width x height, both multiples of 4, rows of
// r, g, b, a bytes) as one of the console's RGBA8 textures, allocated as `name`.
ShapeFile* NativeMakeShapeFile(const u8* rgba, int width, int height, const char* name);

#endif
