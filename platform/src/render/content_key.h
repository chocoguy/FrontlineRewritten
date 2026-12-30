// What a texture is, not where it sits: how the replacements, the shine and the upscaler name
// the disc's textures.
#pragma once

#include <cstdint>

namespace frontline::render {

// The shape file's number for a texture format (0x10 more), for the formats the disc's
// textures have; 0 for the rest.
uint32_t ShapeFormat(uint32_t format);

// The content key of a texture in memory, as tools/extract_textures.py writes
// it to index.json (the first 8 bytes of a SHA-1 of the shape format, size, top
// level's texels and, for the color-index formats, the palette's type and
// entries, as many as the file has: whole blocks of 8, at most 16 or 256); 0 if
// it has none. (Past those is whatever comes next in memory.)
//   format: NATIVE_TEXTURE_*; texels: the top level, big-endian as loaded;
//   palette, tlutFormat, paletteCount: the color-index formats' palette (else null, 0, 0)
uint64_t ContentKey(uint32_t format, uint32_t width, uint32_t height, const uint8_t* texels, const uint8_t* palette,
                    uint32_t tlutFormat, uint32_t paletteCount);

}  // namespace frontline::render
