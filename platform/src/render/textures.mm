// The game's textures (textures.h).

#include "textures.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include <vector>

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "frame.h"
#include "frontline/platform.h"
#include "os/os_internal.h"
#include "perf.h"
#include "replace.h"
#include "scene_gpu.h"
#include "stickers_file.h"
#include "texture_decode.h"
#include "types.h"
#undef BOOL

namespace frontline::render {
namespace {

uint32_t g_made;  // NativeTextureMade calls so far

// FRONTLINE_TEXCHECK=1: hash textures at every draw, and say when one changed
// that was taken to be the same: after the game made it, or within a frame
// ("[texcheck]" lines).
bool CheckAlways() {
    static const bool on = std::getenv("FRONTLINE_TEXCHECK") != nullptr;
    return on;
}

// A hash of texture data: every word up to 32 KB, else 4096 words spread
// over it. Four words at a time into four hashes, so the multiplies overlap.
uint64_t Hash(const uint8_t* p, uint32_t size) {
    constexpr uint64_t kPrime = 0x100000001b3ull;
    uint64_t h[4] = {0xcbf29ce484222325ull ^ size, 0x84222325cbf29ce4ull, 0x9e3779b97f4a7c15ull,
                     0xc2b2ae3d27d4eb4full};
    const uint32_t words = size / 8, step = words > 4096 ? words / 4096 : 1;
    uint32_t i = 0;
    for (; i + 3 * step < words; i += 4 * step) {
        uint64_t w[4];
        for (int l = 0; l < 4; l++) {
            std::memcpy(&w[l], p + (size_t)(i + l * step) * 8, 8);
            h[l] = (h[l] ^ w[l]) * kPrime;
        }
    }
    for (; i < words; i += step) {
        uint64_t w;
        std::memcpy(&w, p + (size_t)i * 8, 8);
        h[0] = (h[0] ^ w) * kPrime;
    }
    for (uint32_t b = words * 8; b < size; b++) {
        h[0] = (h[0] ^ p[b]) * kPrime;
    }
    uint64_t out = h[0];
    for (int l = 1; l < 4; l++) {
        out = (out ^ h[l]) * kPrime;
        out ^= out >> 29;
    }
    return out;
}

// The decoded textures, by what they're made from.
struct Decoded {
    uint64_t contents;  // Hash of the texels and palette
    uint32_t checked;   // the frame that last hashed them
    uint32_t decoded;   // the frame that last decoded them
    uint32_t made;      // g_made when last hashed: they stand for every texture made by then
    id<MTLTexture> texture;
};
std::unordered_map<uint64_t, Decoded> g_decoded;

// The replacements, made into textures once a run for every texture they stand
// for, by content key (and mipmaps or not).
std::unordered_map<uint64_t, id<MTLTexture>> g_replaced;

// The stickers' pictures, by number; nil for one that can't be read.
std::unordered_map<int, id<MTLTexture>> g_stickers;

// A texture whose contents changed within this many frames of its last decode
// isn't looked up for a replacement again, which would hash all of it every
// change. A level's load fills its textures once, so they're always looked up.
constexpr uint32_t kSettledFrames = 120;

// Levels 1 on of `texture` from level 0 in `rgba` (width x height, with room
// for as much again after it).
void MakeMips(id<MTLTexture> texture, uint8_t* rgba, uint32_t w, uint32_t h, uint32_t levels, bool tested = true) {
    const float coverage = tested ? AlphaTestCoverage(rgba, w * h) : 0.0f;
    uint8_t *from = rgba, *to = rgba + (size_t)w * h * 4;
    for (uint32_t l = 1; l < levels; l++) {
        Downsample(from, w, h, to);
        w = w > 1 ? w / 2 : 1;
        h = h > 1 ? h / 2 : 1;
        if (coverage > 0.0f) {
            // (from the unscaled level above, so the scaling doesn't compound)
            std::memcpy(from, to, (size_t)w * h * 4);
            KeepCoverage(to, w * h, coverage);
            [texture replaceRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:l withBytes:to bytesPerRow:w * 4];
            continue;
        }
        [texture replaceRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:l withBytes:to bytesPerRow:w * 4];
        std::swap(from, to);
    }
}

uint32_t LevelsOf(uint32_t width, uint32_t height) {
    uint32_t levels = 1;
    for (uint32_t size = std::max(width, height); size > 1; size /= 2) {
        levels++;
    }
    return levels;
}

id<MTLTexture> NewTexture(uint32_t width, uint32_t height, uint32_t levels) {
    MTLTextureDescriptor* desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                    width:width
                                                                                   height:height
                                                                                mipmapped:levels > 1];
    desc.mipmapLevelCount = levels;
    desc.usage = MTLTextureUsageShaderRead;
    return [Device() newTextureWithDescriptor:desc];
}

// The texture for replacement `key`, made at its PNG's size, with a full
// chain of mipmaps if the texture it stands for gets any; nil if its PNG
// can't be read. `ours`: one of our own pictures, not a replacement.
id<MTLTexture> Replacement(uint64_t key, bool mipmapped, bool ours) {
    const uint64_t slot = key ^ (mipmapped ? 0x9E3779B97F4A7C15ull : 0) ^ (ours ? 0xC2B2AE3D27D4EB4Full : 0);
    if (const auto at = g_replaced.find(slot); at != g_replaced.end()) {
        return at->second;
    }
    __block uint32_t w = 0, h = 0;
    __block std::vector<uint8_t> rgba;
    __block bool read = false;
    os::RunAside(^{
        read = ours ? LoadPicture(key, &w, &h, rgba) : LoadReplacement(key, &w, &h, rgba);
    });
    if (!read) {
        return nil;
    }
    const uint32_t levels = mipmapped ? LevelsOf(w, h) : 1;
    id<MTLTexture> texture = NewTexture(w, h, levels);
    [texture replaceRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:0 withBytes:rgba.data() bytesPerRow:w * 4];
    if (levels > 1) {
        MakeMips(texture, rgba.data(), w, h, levels, !ours);  // (ours have soft edges, blended)
    }
    g_replaced[slot] = texture;
    g_perf.replacements++;
    return texture;
}

id<MTLTexture> Decode(const NativeTexture& t, const uint8_t* src, const uint8_t* palette, uint32_t levels) {
    const uint32_t stored = t.levels + 1u;
    id<MTLTexture> texture = NewTexture(t.width, t.height, levels);
    std::vector<uint8_t> rgba((size_t)t.width * t.height * 4 * (levels > stored ? 2 : 1));
    static const uint8_t kNone[512] = {};
    uint32_t w = t.width, h = t.height;
    for (uint32_t l = 0; l < stored; l++) {
        DecodeTexture(src, t.format, w, h, palette != nullptr ? palette : kNone, t.paletteFormat, rgba.data());
        [texture replaceRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:l withBytes:rgba.data() bytesPerRow:w * 4];
        if (l + 1 < stored) {
            src += TextureLevelSize(t.format, w, h);
            w = w > 1 ? w / 2 : 1;
            h = h > 1 ? h / 2 : 1;
        }
    }
    if (levels > stored) {  // (stored is 1: w and h are level 0's)
        MakeMips(texture, rgba.data(), w, h, levels);
    }
    return texture;
}

// The decoded texture, by address, format, size and palette. The game says when
// a texture's texels are there to stay (NativeTextureMade), so they're hashed
// once, at its first draw. Memory used again comes with a texture made later
// than that, which has it hashed again. Others are hashed once a frame, and a
// changed one is decoded again into a new one (an in-flight frame may still
// read the old one).
// Mipmaps are made for textures the game gave none (the levels' textures and
// models have none, so they would shimmer in the distance).
id<MTLTexture> Texture(const NativeTexture& t, bool* mipmapped) {
    if (t.texels == 0 || t.width == 0 || t.height == 0) {
        return nil;
    }
    const uint8_t* src = ADDR_TO_PTR(const uint8_t, t.texels);
    const uint8_t* palette = t.palette != 0 ? ADDR_TO_PTR(const uint8_t, t.palette) : nullptr;
    const uint32_t stored = t.levels + 1u;  // levels in memory
    const uint32_t levels = stored == 1 && t.mask == 0 ? LevelsOf(t.width, t.height) : stored;
    *mipmapped = levels > 1;
    uint64_t key = ((uint64_t)t.texels << 32) ^ ((uint64_t)t.format << 24) ^ ((uint64_t)t.width << 12) ^
                   ((uint64_t)t.height) ^ ((uint64_t)levels << 56);
    if (palette != nullptr) {
        key ^= ((uint64_t)t.palette << 8) * 31 + t.paletteFormat;
    }
    // Replacements on and off are cached apart, so they switch at once.
    const bool replacing = ReplacementsOn();
    key ^= replacing ? 0x5851F42D4C957F2Dull : 0;
    Decoded& entry = g_decoded[key];
    const uint32_t frame = FrameNumber() + 1;
    const bool settled = entry.texture != nil && t.made != 0 && t.made <= entry.made;
    const bool known = entry.texture != nil && (settled || entry.checked == frame);
    if (known && !CheckAlways()) {
        return entry.texture;
    }
    uint32_t total = 0;
    for (uint32_t l = 0, w = t.width, h = t.height; l < stored; l++, w = w > 1 ? w / 2 : 1, h = h > 1 ? h / 2 : 1) {
        total += TextureLevelSize(t.format, w, h);
    }
    uint64_t contents = Hash(src, total);
    if (palette != nullptr) {
        contents ^= Hash(palette, t.paletteCount * 2u) * 31;
    }
    g_perf.hashes++;
    if (known) {
        if (contents != entry.contents) {
            std::fprintf(stderr, "[texcheck] texture %#x (%ux%u, format %u) changed %s, at frame %u\n", t.texels,
                         t.width, t.height, t.format, settled ? "after it was made" : "within a frame", frame);
        }
        return entry.texture;
    }
    entry.checked = frame;
    entry.made = g_made;
    if (entry.texture != nil && entry.contents == contents) {
        return entry.texture;
    }
    id<MTLTexture> texture = nil;
    // (Only textures the size of one of ours are hashed for it, so however often
    // they change.)
    if (const uint64_t ours = PictureFor(t.format, t.width, t.height, src, palette, t.paletteFormat); ours != 0) {
        texture = Replacement(ours, levels > 1, true);
    }
    if (texture == nil && replacing && (entry.texture == nil || frame - entry.decoded > kSettledFrames)) {
        const uint64_t replaced = ReplacementFor(t.format, t.width, t.height, src, palette, t.paletteFormat);
        texture = replaced != 0 ? Replacement(replaced, levels > 1, false) : nil;
    }
    if (texture == nil) {
        texture = Decode(t, src, palette, levels);
        g_perf.decodes++;
    }
    entry.decoded = frame;
    entry.texture = texture;
    entry.contents = contents;
    return texture;
}

id<MTLSamplerState> Sampler(const NativeTexture& t, bool mipmapped) {
    static id<MTLSamplerState> samplers[16];
    id<MTLSamplerState> __strong& sampler =
        samplers[(t.repeatS ? 1 : 0) | (t.repeatT ? 2 : 0) | (t.mask ? 4 : 0) | (mipmapped ? 8 : 0)];
    if (sampler == nil) {
        MTLSamplerDescriptor* desc = [MTLSamplerDescriptor new];
        desc.sAddressMode = t.repeatS ? MTLSamplerAddressModeRepeat : MTLSamplerAddressModeClampToEdge;
        desc.tAddressMode = t.repeatT ? MTLSamplerAddressModeRepeat : MTLSamplerAddressModeClampToEdge;
        desc.magFilter = MTLSamplerMinMagFilterLinear;
        desc.minFilter = t.mask ? MTLSamplerMinMagFilterNearest : MTLSamplerMinMagFilterLinear;
        desc.supportArgumentBuffers = YES;  // the material tables
        if (mipmapped && !t.mask) {
            // (The console's goes to 4x anisotropic, and the game asks for 2x
            // at most.)
            desc.mipFilter = MTLSamplerMipFilterLinear;
            desc.maxAnisotropy = 16;
        }
        sampler = [Device() newSamplerStateWithDescriptor:desc];
    }
    return sampler;
}

}  // namespace

bool TextureFor(const NativeTexture& from, id<MTLTexture> __strong* texture, id<MTLSamplerState> __strong* sampler,
                bool* bicubic) {
    os::SafePoint();  // (a level's first frame reads hundreds)
    bool mipmapped = false;
    *texture = Texture(from, &mipmapped);
    *sampler = Sampler(from, mipmapped);
    *bicubic = from.mask == 0 && BicubicTextures();
    return *texture != nil;
}

id<MTLTexture> StickerPicture(int image) {
    if (const auto at = g_stickers.find(image); at != g_stickers.end()) {
        return at->second;
    }
    const std::string path = stickers::ImagePath(image);
    __block uint32_t w = 0, h = 0;
    __block std::vector<uint8_t> rgba;
    __block bool read = false;
    os::RunAside(^{
        read = !path.empty() && ReadPicture(path, &w, &h, rgba);
    });
    id<MTLTexture> texture = nil;
    if (read) {
        // (No level so small that its margin isn't a clear texel.)
        uint32_t levels = 1;
        while (levels < LevelsOf(w, h) && stickers::kStickerMargin >> levels != 0) {
            levels++;
        }
        texture = NewTexture(w, h, levels);
        [texture replaceRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:0 withBytes:rgba.data() bytesPerRow:w * 4];
        MakeMips(texture, rgba.data(), w, h, levels, false);
    }
    g_stickers[image] = texture;
    return texture;
}

id<MTLSamplerState> StickerSampler() { return Sampler(NativeTexture{}, true); }

id<MTLTexture> ModelPicture(const models::Model& model, const models::Material& material) {
    __block uint32_t w = 1, h = 1;
    __block std::vector<uint8_t> rgba;
    if (material.picture >= 0) {
        const std::vector<uint8_t>* file = &model.pictures[(size_t)material.picture];
        __block bool read = false;
        os::RunAside(^{
            read = ReadPicture(*file, "a model's picture", &w, &h, rgba);
        });
        if (!read) {
            w = h = 1;
            rgba.assign(8, 128);
        }
    } else {
        rgba.assign(8, 255);
    }
    // The file's colors are linear, and the game's as pictures have them.
    auto screen = [](float v) { return v <= 0.0031308f ? 12.92f * v : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f; };
    auto light = [](float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
    for (int c = 0; c < 4; c++) {
        const float by = std::clamp(material.color[c], 0.0f, 1.0f);
        if (by == 1.0f) {
            continue;
        }
        uint8_t table[256];
        for (int v = 0; v < 256; v++) {
            const float value = (float)v / 255.0f;
            table[v] = (uint8_t)std::lround(255.0f * (c == 3 ? value * by : screen(light(value) * by)));
        }
        for (size_t i = (size_t)c; i < (size_t)w * h * 4; i += 4) {
            rgba[i] = table[rgba[i]];
        }
    }
    const uint32_t levels = LevelsOf(w, h);
    id<MTLTexture> texture = NewTexture(w, h, levels);
    [texture replaceRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:0 withBytes:rgba.data() bytesPerRow:w * 4];
    MakeMips(texture, rgba.data(), w, h, levels, false);
    return texture;
}

id<MTLSamplerState> ModelSampler() {
    NativeTexture over = {};
    over.repeatS = over.repeatT = 1;
    return Sampler(over, true);
}

void ForgetStickerPictures() { g_stickers.clear(); }

void CheckTextures() {
    for (auto& [key, entry] : g_decoded) {
        entry.made = 0;
        entry.checked = 0;
    }
}

void ResetTextures() {
    g_stickers.clear();
    g_decoded.clear();
    g_replaced.clear();  // (so only one level's are held)
    ResetSceneGpu();
}

}  // namespace frontline::render

using namespace frontline::render;

extern "C" void NativeTextureInit(NativeTexture* t, const void* texels, int width, int height, int format, int repeatS,
                                  int repeatT) {
    std::memset(t, 0, sizeof(*t));
    t->texels = PTR_TO_ADDR(texels);
    t->width = (unsigned short)width;
    t->height = (unsigned short)height;
    t->format = (unsigned char)format;
    t->repeatS = repeatS != 0;
    t->repeatT = repeatT != 0;
}

extern "C" void NativeTexturePalette(NativeTexture* t, const void* entries, int format, int count) {
    t->palette = PTR_TO_ADDR(entries);
    t->paletteFormat = (unsigned char)format;
    t->paletteCount = (unsigned short)count;
}

extern "C" void NativeTextureLevels(NativeTexture* t, int levels) {
    t->levels = (unsigned char)std::min(levels, (int)LevelsOf(t->width, t->height) - 1);
}

extern "C" void NativeTextureMask(NativeTexture* t) {
    t->repeatS = t->repeatT = 0;
    t->levels = 0;
    t->mask = 1;
}

extern "C" void NativeTextureMade(NativeTexture* t) { t->made = ++g_made; }

extern "C" int NativePictureNamed(const char* name, void* texels) {
    return NamedPicture(name, static_cast<uint8_t*>(texels)) ? 1 : 0;
}

extern "C" void NativePictureSeen(const NativeTexture* t, float* across, float* down) {
    struct Seen {
        float across = 1.0f, down = 1.0f;
    };
    static std::unordered_map<uint64_t, Seen> known;  // (asked every frame: by the texture made there)
    const uint64_t made = (uint64_t)t->texels << 32 | t->made;
    auto at = known.find(made);
    if (at == known.end()) {
        if (known.size() > 256) {
            known.clear();
        }
        Seen seen;
        if (t->texels != 0) {
            const uint8_t* palette = t->palette != 0 ? ADDR_TO_PTR(const uint8_t, t->palette) : nullptr;
            const uint64_t key = PictureFor(t->format, t->width, t->height, ADDR_TO_PTR(const uint8_t, t->texels),
                                            palette, t->paletteFormat);
            PictureSeen(key, &seen.across, &seen.down);
        }
        at = known.emplace(made, seen).first;
    }
    *across = at->second.across;
    *down = at->second.down;
}
