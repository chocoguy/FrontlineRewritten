// The game's textures (textures.h).

#include "textures.h"

#include <os/lock.h>

#include <algorithm>
#include <atomic>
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
#include "shine.h"
#include "stickers_file.h"
#include "texture_decode.h"
#include "types.h"
#undef BOOL
#include "upscale/encode.h"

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
    bool holes;         // some of it doesn't pass the alpha test
    id<MTLTexture> texture;
    bool keyed;             // `key` is what's in it (ContentKey), and `shine` how it mirrors by
    uint32_t shineVersion;  // this version of the file
    uint64_t key;
    TextureShine shine;
};
std::unordered_map<uint64_t, Decoded> g_decoded;
// The masks of what shines, by content key.
std::unordered_map<uint64_t, id<MTLTexture>> g_masks;
std::vector<std::pair<uint32_t, id<MTLTexture>>> g_oldMasks;  // since which frame: those before it may still draw with them
uint32_t g_shineVersion = 1;
std::atomic<bool> g_shineHidden, g_watching;

// For the editor (shine.h), under g_surfaceLock: what was drawn, by content key, with the
// frame it was in for `ago`; and what the pointer is at.
os_unfair_lock g_surfaceLock = OS_UNFAIR_LOCK_INIT;
std::unordered_map<uint64_t, Surface> g_surfaces;
Surface g_pointed;
float g_pointedSt[2], g_pointAt[2];
bool g_pointAsked;

void NoteDrawn(uint64_t key, const NativeTexture& t, id<MTLTexture> texture, bool inHand) {
    if (!g_watching.load(std::memory_order_relaxed)) {
        return;
    }
    os_unfair_lock_lock(&g_surfaceLock);
    Surface& s = g_surfaces[key];
    // (The weapon says so first, and then draws it as anything else.)
    const bool hand = inHand || (s.inHand && s.ago == FrameNumber());
    s = {key, t.width, t.height, texture, FrameNumber(), hand};
    os_unfair_lock_unlock(&g_surfaceLock);
}

// What the rays' textures are, by their ids on the GPU: for those who ask what a ray met.
bool KeepsRayTextures() {
#if FRONTLINE_EDITOR
    return true;
#else
    static const bool on = std::getenv("FRONTLINE_SHINE_SEEN") != nullptr;
    return on;
#endif
}
std::unordered_map<uint64_t, std::pair<NativeTexture, id<MTLTexture>>> g_rayTextures;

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
    EachSmallerLevel(rgba, w, h, levels, tested, [&](uint32_t l, uint32_t width, uint32_t height, const uint8_t* texels) {
        [texture replaceRegion:MTLRegionMake2D(0, 0, width, height) mipmapLevel:l withBytes:texels bytesPerRow:width * 4];
    });
}

id<MTLTexture> NewTexture(uint32_t width, uint32_t height, uint32_t levels,
                          MTLPixelFormat format = MTLPixelFormatRGBA8Unorm) {
    MTLTextureDescriptor* desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                                                    width:width
                                                                                   height:height
                                                                                mipmapped:levels > 1];
    desc.mipmapLevelCount = levels;
    desc.usage = MTLTextureUsageShaderRead;
    return [Device() newTextureWithDescriptor:desc];
}

// An HD texture's blocks, as they are in the pack.
id<MTLTexture> Compressed(const PackedPicture& picture, bool mipmapped) {
    const uint32_t levels = mipmapped ? picture.levels : 1;
    id<MTLTexture> texture = NewTexture(picture.width, picture.height, levels, MTLPixelFormatASTC_4x4_LDR);
    const uint8_t* blocks = picture.blocks;
    for (uint32_t l = 0, w = picture.width, h = picture.height; l < levels; l++) {
        [texture replaceRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:l withBytes:blocks bytesPerRow:(w + 3) / 4 * 16];
        blocks += upscale::LevelBytes(w, h);
        w = w > 1 ? w / 2 : 1;
        h = h > 1 ? h / 2 : 1;
    }
    return texture;
}

// The texture for replacement `key`, made at its picture's size, with a full
// chain of mipmaps if the texture it stands for gets any; nil if it can't
// be read. `ours`: one of our own pictures, not a replacement.
id<MTLTexture> Replacement(uint64_t key, bool mipmapped, bool ours) {
    const uint64_t slot = key ^ (mipmapped ? 0x9E3779B97F4A7C15ull : 0) ^ (ours ? 0xC2B2AE3D27D4EB4Full : 0);
    if (const auto at = g_replaced.find(slot); at != g_replaced.end()) {
        return at->second;
    }
    if (PackedPicture packed; !ours && PackedReplacement(key, &packed)) {
        id<MTLTexture> texture = Compressed(packed, mipmapped);
        g_replaced[slot] = texture;
        g_perf.replacements++;
        return texture;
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

id<MTLTexture> Decode(const NativeTexture& t, const uint8_t* src, const uint8_t* palette, uint32_t levels, bool* holes) {
    const uint32_t stored = t.levels + 1u;
    id<MTLTexture> texture = NewTexture(t.width, t.height, levels);
    std::vector<uint8_t> rgba((size_t)t.width * t.height * 4 * (levels > stored ? 2 : 1));
    static const uint8_t kNone[512] = {};
    uint32_t w = t.width, h = t.height;
    for (uint32_t l = 0; l < stored; l++) {
        DecodeTexture(src, t.format, w, h, palette != nullptr ? palette : kNone, t.paletteFormat, rgba.data());
        for (size_t i = 3; l == 0 && i < (size_t)w * h * 4 && !*holes; i += 4) {
            *holes = rgba[i] <= 160;
        }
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

bool Tracing() {
    static const bool on = std::getenv("FRONTLINE_SHINE_TRACE") != nullptr;
    return on;
}

// How a texture mirrors, by what's in it (shine_file.h).
TextureShine ShineOf(uint64_t key, const NativeTexture& t, const uint8_t* src, const uint8_t* palette) {
    const auto& textures = shine::Current().textures;
    const auto at = textures.find(key);
    if (at == textures.end()) {
        return {};
    }
    id<MTLTexture> __strong& mask = g_masks[key];
    if (mask == nil) {
        std::vector<uint8_t> rgba((size_t)t.width * t.height * 4);
        static const uint8_t kNone[512] = {};
        DecodeTexture(src, t.format, t.width, t.height, palette != nullptr ? palette : kNone, t.paletteFormat, rgba.data());
        std::vector<uint8_t> much = shine::MaskOf(at->second, rgba.data(), t.width, t.height);
        MTLTextureDescriptor* desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR8Unorm
                                                                                        width:t.width
                                                                                       height:t.height
                                                                                    mipmapped:YES];
        desc.usage = MTLTextureUsageShaderRead;
        mask = [Device() newTextureWithDescriptor:desc];
        uint32_t w = t.width, h = t.height;
        for (uint32_t l = 0; l < desc.mipmapLevelCount; l++) {
            [mask replaceRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:l withBytes:much.data() bytesPerRow:w];
            const uint32_t w2 = std::max(w / 2, 1u), h2 = std::max(h / 2, 1u);
            for (uint32_t y = 0; y < h2; y++) {
                for (uint32_t x = 0; x < w2; x++) {
                    const uint32_t x1 = std::min(x * 2 + 1, w - 1), y1 = std::min(y * 2 + 1, h - 1);
                    much[(size_t)y * w2 + x] = (uint8_t)((much[(size_t)y * 2 * w + x * 2] + much[(size_t)y * 2 * w + x1] +
                                                          much[(size_t)y1 * w + x * 2] + much[(size_t)y1 * w + x1] + 2) / 4);
                }
            }
            w = w2, h = h2;
        }
    }
    return {&at->second.look, mask};
}

// The same for one that's decoded. Its key is made once, and what it does looked up again
// when that changes (UpdateShine).
TextureShine ShineOf(Decoded& entry, const NativeTexture& t, const uint8_t* src, const uint8_t* palette) {
    if (!entry.keyed) {
        entry.keyed = true;
        entry.key = ContentKey(t.format, t.width, t.height, src, palette, t.paletteFormat, t.paletteCount);
        entry.shineVersion = 0;
        if (Tracing()) {
            std::fprintf(stderr, "[shine] %016llx %ux%u%s\n", entry.key, t.width, t.height,
                         shine::Current().textures.contains(entry.key) ? " shines" : "");
        }
    }
    if (entry.shineVersion != g_shineVersion) {
        entry.shine = ShineOf(entry.key, t, src, palette);
        entry.shineVersion = g_shineVersion;
    }
    if (entry.shine.look == nullptr) {
        return {};
    }
    NoteDrawn(entry.key, t, entry.texture, false);
    return g_shineHidden.load(std::memory_order_relaxed) ? TextureShine{} : entry.shine;
}

// The decoded texture, by address, format, size and palette. The game says when
// a texture's texels are there to stay (NativeTextureMade), so they're hashed
// once, at its first draw. Memory used again comes with a texture made later
// than that, which has it hashed again. Others are hashed once a frame, and a
// changed one is decoded again into a new one (an in-flight frame may still
// read the old one).
// Mipmaps are made for textures the game gave none (the levels' textures and
// models have none, so they would shimmer in the distance).
// `plain`: without a replacement, whatever's set. `holes`: Decoded's, if asked for.
id<MTLTexture> Texture(const NativeTexture& t, bool* mipmapped, bool plain = false, bool* holes = nullptr,
                       TextureShine* shine = nullptr) {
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
    const bool replacing = !plain && ReplacementsOn();
    key ^= replacing ? 0x5851F42D4C957F2Dull : 0;
    Decoded& entry = g_decoded[key];
    if (holes != nullptr) {
        *holes = entry.holes;
    }
    const uint32_t frame = FrameNumber() + 1;
    const bool settled = entry.texture != nil && t.made != 0 && t.made <= entry.made;
    const bool known = entry.texture != nil && (settled || entry.checked == frame);
    const bool shines = shine != nullptr && RayTracing();
    if (known && !CheckAlways()) {
        if (shines && (entry.keyed || settled)) {  // (not what changes all the time: a movie)
            *shine = ShineOf(entry, t, src, palette);
        }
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
        if (shines && entry.keyed) {
            *shine = ShineOf(entry, t, src, palette);
        }
        return entry.texture;
    }
    entry.keyed = false;
    entry.shine = {};
    id<MTLTexture> texture = nil;
    // (Only textures the size of one of ours are hashed for it, so however often
    // they change.)
    if (const uint64_t ours =
            PictureFor(t.format, t.width, t.height, src, palette, t.paletteFormat, t.paletteCount);
        ours != 0) {
        texture = Replacement(ours, levels > 1, true);
    }
    if (texture == nil && replacing && (entry.texture == nil || frame - entry.decoded > kSettledFrames)) {
        const uint64_t replaced =
            ReplacementFor(t.format, t.width, t.height, src, palette, t.paletteFormat, t.paletteCount);
        texture = replaced != 0 ? Replacement(replaced, levels > 1, false) : nil;
    }
    entry.holes = texture != nil;  // (it may have: ours have clear edges)
    if (texture == nil) {
        texture = Decode(t, src, palette, levels, &entry.holes);
        g_perf.decodes++;
    }
    if (holes != nullptr) {
        *holes = entry.holes;
    }
    const bool settling = entry.texture == nil || frame - entry.decoded > kSettledFrames;
    entry.decoded = frame;
    entry.texture = texture;
    entry.contents = contents;
    if (shines && settling) {
        *shine = ShineOf(entry, t, src, palette);
    }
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
                bool* bicubic, TextureShine* shine) {
    os::SafePoint();  // (a level's first frame reads hundreds)
    bool mipmapped = false;
    *texture = Texture(from, &mipmapped, false, nullptr, shine);
    *sampler = Sampler(from, mipmapped);
    *bicubic = from.mask == 0 && BicubicTextures();
    return *texture != nil;
}

void NoteInHand(const NativeTexture& t) {
    static std::vector<uint64_t> said;
    const bool watching = g_watching.load(std::memory_order_relaxed);
    if ((!Tracing() && !watching) || t.texels == 0 || !RayTracing()) {
        return;
    }
    bool mipmapped;
    TextureShine shine;
    id<MTLTexture> texture = Texture(t, &mipmapped, false, nullptr, &shine);
    const uint8_t* palette = t.palette != 0 ? ADDR_TO_PTR(const uint8_t, t.palette) : nullptr;
    const uint64_t key = ContentKey(t.format, t.width, t.height, ADDR_TO_PTR(const uint8_t, t.texels), palette,
                                    t.paletteFormat, t.paletteCount);
    NoteDrawn(key, t, texture, true);
    if (Tracing() && std::find(said.begin(), said.end(), key) == said.end()) {
        said.push_back(key);
        std::fprintf(stderr, "[shine] in hand %016llx %ux%u\n", key, t.width, t.height);
    }
}

bool RayTextureFor(const NativeTexture& from, id<MTLTexture> __strong* texture, id<MTLSamplerState> __strong* sampler,
                   bool* holes) {
    os::SafePoint();
    bool mipmapped = false;
    *texture = Texture(from, &mipmapped, true, holes);
    *sampler = Sampler(from, mipmapped);
    if (*texture != nil && KeepsRayTextures()) {
        g_rayTextures.insert_or_assign((*texture).gpuResourceID._impl, std::pair{from, *texture});
    }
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

void UpdateShine() {
    constexpr uint32_t kInFlight = 4;
    while (!g_oldMasks.empty() && FrameNumber() - g_oldMasks.front().first > kInFlight) {
        ForgetMaterialTexture(g_oldMasks.front().second);
        g_oldMasks.erase(g_oldMasks.begin());
    }
    shine::File before;
    if (!shine::TakePreview(&before)) {
        return;
    }
    // (Those that are in only one of them come to a mask of their own, or need none.)
    for (const auto& [key, now] : shine::Current().textures) {
        const auto old = before.textures.find(key);
        if (old == before.textures.end() || !shine::SameMask(old->second, now)) {
            if (const auto mask = g_masks.find(key); mask != g_masks.end()) {
                g_oldMasks.push_back({FrameNumber(), mask->second});
                g_masks.erase(mask);
            }
        }
    }
    g_shineVersion++;
}

void WatchSurfaces(bool on) { g_watching = on; }

std::vector<Surface> SurfacesDrawn() {
    std::vector<Surface> all;
    const uint32_t frame = FrameNumber();
    os_unfair_lock_lock(&g_surfaceLock);
    for (const auto& [key, s] : g_surfaces) {
        all.push_back(s);
        all.back().ago = frame - s.ago;
    }
    os_unfair_lock_unlock(&g_surfaceLock);
    return all;
}

void PointAt(float x, float y) {
    os_unfair_lock_lock(&g_surfaceLock);
    g_pointAt[0] = x;
    g_pointAt[1] = y;
    g_pointAsked = true;
    os_unfair_lock_unlock(&g_surfaceLock);
}

bool PointAsked(float at[2]) {
    os_unfair_lock_lock(&g_surfaceLock);
    const bool asked = g_pointAsked;
    g_pointAsked = false;
    std::memcpy(at, g_pointAt, sizeof(g_pointAt));
    os_unfair_lock_unlock(&g_surfaceLock);
    return asked;
}

bool PointedAt(Surface* surface, float st[2]) {
    os_unfair_lock_lock(&g_surfaceLock);
    *surface = g_pointed;
    std::memcpy(st, g_pointedSt, sizeof(g_pointedSt));
    os_unfair_lock_unlock(&g_surfaceLock);
    return surface->picture != nil;
}

void NotePointed(const Surface* surface, const float st[2]) {
    os_unfair_lock_lock(&g_surfaceLock);
    g_pointed = surface != nullptr ? *surface : Surface{};
    std::memcpy(g_pointedSt, st, sizeof(g_pointedSt));
    os_unfair_lock_unlock(&g_surfaceLock);
}

bool SurfaceOf(uint64_t id, Surface* surface) {
    const auto at = g_rayTextures.find(id);
    if (at == g_rayTextures.end()) {
        return false;
    }
    const auto& [t, texture] = at->second;
    *surface = {ContentKey(t.format, t.width, t.height, ADDR_TO_PTR(const uint8_t, t.texels),
                           t.palette != 0 ? ADDR_TO_PTR(const uint8_t, t.palette) : nullptr, t.paletteFormat,
                           t.paletteCount),
                t.width, t.height, texture, 0, false};
    return true;
}

std::vector<uint8_t> PixelsOf(uint64_t id) {
    static const uint8_t kNone[512] = {};
    const NativeTexture& t = g_rayTextures.at(id).first;
    std::vector<uint8_t> rgba((size_t)t.width * t.height * 4);
    DecodeTexture(ADDR_TO_PTR(const uint8_t, t.texels), t.format, t.width, t.height,
                  t.palette != 0 ? ADDR_TO_PTR(const uint8_t, t.palette) : kNone, t.paletteFormat, rgba.data());
    return rgba;
}

void SetShineHidden(bool hidden) { g_shineHidden = hidden; }
bool ShineHidden() { return g_shineHidden; }

void ResetTextures() {
    g_stickers.clear();
    g_rayTextures.clear();
    os_unfair_lock_lock(&g_surfaceLock);
    g_surfaces.clear();
    g_pointed = {};
    os_unfair_lock_unlock(&g_surfaceLock);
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
                                            palette, t->paletteFormat, t->paletteCount);
            PictureSeen(key, &seen.across, &seen.down);
        }
        at = known.emplace(made, seen).first;
    }
    *across = at->second.across;
    *down = at->second.down;
}
