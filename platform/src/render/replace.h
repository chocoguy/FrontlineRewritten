// Rewritten's texture replacements (replace.mm): PNGs that stand in for
// the disc's textures, matched by what a texture is, not where it sits.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace frontline::render {

// Whether replacements are on: a folder of them was found (loaded at the
// first call) and they haven't been turned off (SetTextureReplacementsOn).
bool ReplacementsOn();
// Starts finding them, in the background: macOS may first ask whether the app
// can read the folder, and holds up whoever opens it until that's answered.
void FindReplacements();

// The content key of a texture in memory, as tools/extract_textures.py writes
// it to index.json (the first 8 bytes of a SHA-1 of the shape format, size, top
// level's texels and, for the color-index formats, the palette's type and 16 or
// 256 entries); 0 if it has none.
//   format: NATIVE_TEXTURE_*; texels: the top level, big-endian as loaded;
//   palette, tlutFormat: the color-index formats' palette (else null, 0)
uint64_t ContentKey(uint32_t format, uint32_t width, uint32_t height, const uint8_t* texels, const uint8_t* palette,
                    uint32_t tlutFormat);
// The same if there's a replacement for it, or 0.
uint64_t ReplacementFor(uint32_t format, uint32_t width, uint32_t height, const uint8_t* texels,
                        const uint8_t* palette, uint32_t tlutFormat);
// The same if one of our own pictures (content/hud) stands for it, or 0. Those are
// always on, and go before a replacement.
uint64_t PictureFor(uint32_t format, uint32_t width, uint32_t height, const uint8_t* texels, const uint8_t* palette,
                    uint32_t tlutFormat);

// Decodes the PNG at `path`, or replacement `key`'s, to RGBA8 (straight alpha, no color
// conversion): width x height x 4 bytes at the front of `rgba`, which is
// sized twice that so mipmaps can be made in it. False if it can't be read.
bool ReadPicture(const std::string& path, uint32_t* width, uint32_t* height, std::vector<uint8_t>& rgba);
// The same for a picture in memory (PNG or JPEG); `name` is for the log.
bool ReadPicture(const std::vector<uint8_t>& file, const char* name, uint32_t* width, uint32_t* height,
                 std::vector<uint8_t>& rgba);
bool LoadReplacement(uint64_t key, uint32_t* width, uint32_t* height, std::vector<uint8_t>& rgba);
// The texels (4 x 4, RGBA8) of a texture that our picture named `name` in overrides.json
// stands for, for places the disc has no texture. False if there's no such picture.
enum { kNamedTexels = 64 };
bool NamedPicture(const char* name, uint8_t* texels);
// How much of the texture with this key our own picture fills, across and down, in
// its middle.
bool PictureSeen(uint64_t key, float* across, float* down);
// Our own picture for the texture with this key, in the texture's shape: whole,
// unstretched, and clear around it.
bool LoadPicture(uint64_t key, uint32_t* width, uint32_t* height, std::vector<uint8_t>& rgba);

}  // namespace frontline::render
