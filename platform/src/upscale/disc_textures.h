// The textures the upscaler works on: every distinct one of the levels (DATA/1 to DATA/7),
// read from the player's extracted disc. The menus, the mission logs and the loading screens
// aren't among them: words are painted into those.
//
// What tools/extract_textures.py and tools/upscale_textures.py do for development, natively.
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <vector>

namespace frontline::upscale {

// What lies past a texture's edges, for whoever looks there.
enum class Edges : uint8_t {
    kMirror,  // models and sprites
    kWrap,    // level geometry, which tiles: no seam where it repeats
    kRepeat,  // the sky's faces: the edge's own color
};

struct DiscTexture {
    uint64_t key;            // render::ContentKey: what the game looks it up by
    uint32_t format;         // NATIVE_TEXTURE_*
    uint32_t width, height;
    uint32_t paletteFormat;  // the color-index formats', with `palette`
    int scale;               // times larger it's made: 4, or 2 for level geometry
    Edges edges;
    std::vector<uint8_t> texels, palette;  // big-endian, as the disc has them (the palette filled up with 0)
};

// All of them, in an order that's the same every time. `disc` is the folder with sys/ and
// files/. False if there are none, or `stop` was set.
bool ReadDiscTextures(const std::filesystem::path& disc, std::vector<DiscTexture>* textures,
                      const std::atomic<bool>* stop = nullptr);

}  // namespace frontline::upscale
