// Rewritten's texture replacements: PNGs in the texture dump's layout
// (tools/extract_textures.py, tools/upscale_textures.py) stand in for the
// disc's textures wherever they're used.
//
// A replacement is found by the texture's content key (see ReplacementFor),
// the hash index.json gives each distinct texture, so one PNG covers every
// copy: US5 in tpk6_1, tpk6_2, the tpk7s and the Higgins boat's mesh alike.
// The PNG sits at the dump path of the texture it replaces, any size with
// the same shape (4x is 512 for a 128), e.g.
//
//     <folder>/DATA/6/6_1/level.viv/tpk6_1.tpk/US5.png
//
// Where they come from, first found wins:
// - FRONTLINE_TEXTURES: one or more folders, separated by ':'. 0 or off turns
//   replacements off.
// - the source tree's build/textures_made (editor builds: those made by hand)
// - the HD textures the launcher made on this Mac (upscale/job.h): the pack in
//   the folder the app gives (SetHdTexturesFolder), or FRONTLINE_HD_TEXTURES, where
//   0 or off means none. Its textures are ready for the GPU as they are.
// - the source tree's build/textures_up (editor builds: the upscaler tool's
//   output, used as it is written)
// - the app's textures/ resources
// All at once: a texture is taken from the first that has it.
//
// Which hash a PNG's path stands for comes from the dump's index.json:
// FRONTLINE_TEXTURE_DUMP (the dump folder), else the source tree's
// build/textures (editor builds). Without one, the folders' own
// upscale.jsonl logs (from tools/upscale_textures.py) are used, which cover
// only what the upscaler wrote.
//
// The loading screens, the victory and return screens and the briefings' slides
// are never replaced (StaysAsItIs).
//
// Our own pictures (content/hud: the logo and the ammo's) come before all of
// those and are always on: the game's look, not a replacement to compare.
// content/hud/overrides.json says which texture each stands for, so they need
// neither the dump nor its paths. They have shapes of their own, and are fitted
// into the texture's (Fit).
//
// FRONTLINE_TEXTURES_TRACE=1 prints each replacement as it loads.
#include "replace.h"

#import <CoreGraphics/CoreGraphics.h>
#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>

// (the game's BOOL is an int, Objective-C's a bool)
#define BOOL FRONTLINE_GAME_BOOL
#include "frontline/platform.h"
#include "os/os_internal.h"
#include "overlay.h"
#undef BOOL
#include "upscale/encode.h"
#include "upscale/job.h"
#include "upscale/pack.h"
#include "texture_decode.h"

namespace frontline::render {
namespace {

std::once_flag s_loadOnce;
struct Png {
    std::string path;
    bool overPack;  // it comes before the pack's
};
std::unordered_map<uint64_t, Png> s_paths;  // by content key
std::string s_packFolder;  // SetHdTexturesFolder
upscale::PackReader s_pack;
// The sizes (ShapeKey, of no format) of the textures its could stand for, half and a
// quarter of their own.
std::unordered_set<uint64_t> s_packShapes;
// Shape format, width and height of every replaced texture (index.json
// only), so most textures are turned away without hashing them.
std::unordered_set<uint64_t> s_shapes;
bool s_shapeFilter;
std::atomic<bool> s_on{true};

// Our own pictures, by the content key of the texture each stands for, and
// those textures' shapes.
struct Picture {
    std::string path;
    uint32_t width, height;          // the texture's
    uint32_t shownWidth, shownHeight;  // the picture's own
};
std::unordered_map<uint64_t, Picture> s_pictures;
std::unordered_set<uint64_t> s_pictureShapes;
bool s_trace;

uint64_t ShapeKey(uint32_t shapeFormat, uint32_t width, uint32_t height) {
    return (uint64_t)shapeFormat << 32 | (uint64_t)width << 16 | height;
}

struct Folder {
    std::string path;
    bool overPack;
};

bool TurnedOff(const char* setting) {
    return setting != nullptr && (std::strcmp(setting, "0") == 0 || std::strcmp(setting, "off") == 0);
}

std::vector<Folder> Folders() {
    std::vector<Folder> folders;
    if (const char* env = std::getenv("FRONTLINE_TEXTURES"); env != nullptr && *env != 0) {
        if (TurnedOff(env)) {
            return {};
        }
        std::string list = env;
        for (size_t start = 0; start <= list.size();) {
            size_t end = list.find(':', start);
            end = end == std::string::npos ? list.size() : end;
            if (end > start) {
                folders.push_back({list.substr(start, end - start), true});
            }
            start = end + 1;
        }
    }
#if defined(FRONTLINE_SOURCE_TEXTURES)
    folders.push_back({FRONTLINE_SOURCE_TEXTURES_MADE, true});
    folders.push_back({FRONTLINE_SOURCE_TEXTURES, false});
#endif
    @autoreleasepool {
        if (NSString* resources = NSBundle.mainBundle.resourcePath) {
            folders.push_back({std::string(resources.UTF8String) + "/textures", false});
        }
    }
    std::vector<Folder> found;
    for (const Folder& folder : folders) {
        std::error_code error;
        if (std::filesystem::is_directory(folder.path, error)) {
            found.push_back(folder);
        }
    }
    return found;
}

std::string IndexPath() {
    std::vector<std::string> candidates;
    if (const char* env = std::getenv("FRONTLINE_TEXTURE_DUMP"); env != nullptr && *env != 0) {
        candidates.push_back(std::string(env) + "/index.json");
    }
#if defined(FRONTLINE_SOURCE_TEXTURE_DUMP)
    candidates.push_back(std::string(FRONTLINE_SOURCE_TEXTURE_DUMP) + "/index.json");
#endif
    for (const std::string& path : candidates) {
        std::error_code error;
        if (std::filesystem::is_regular_file(path, error)) {
            return path;
        }
    }
    return "";
}

// The PNGs under `folder`, by their path from it.
std::unordered_set<std::string> Pngs(const std::string& folder) {
    std::unordered_set<std::string> pngs;
    std::error_code error;
    const std::filesystem::path root(folder);
    for (auto it = std::filesystem::recursive_directory_iterator(root, error);
         !error && it != std::filesystem::recursive_directory_iterator(); it.increment(error)) {
        if (it->is_regular_file(error) && it->path().extension() == ".png") {
            pngs.insert(it->path().lexically_relative(root).generic_string());
        }
    }
    return pngs;
}

uint64_t ParseKey(NSString* hex) {
    return hex != nil ? std::strtoull(hex.UTF8String, nullptr, 16) : 0;
}

// The shape file format a texture's name in index.json stands for; 0 for others.
uint32_t FormatNamed(NSString* name) {
    static NSDictionary* const kFormats = @{@"RGB565": @0x14, @"RGBA8": @0x16, @"C4": @0x18, @"C8": @0x19,
                                            @"CMPR": @0x1E};
    return [name isKindOfClass:NSString.class] ? [kFormats[name] unsignedIntValue] : 0;
}

// Whether the texture at this path of the dump is left as the disc has it: the
// full-screen pictures with text painted in them, which nothing makes sharper.
bool StaysAsItIs(const std::string& path) {
    auto starts = [&](const char* with) { return path.rfind(with, 0) == 0; };
    return starts("DATA/LOADING/") || starts("DATA/SHELL/slides.viv/slide") || starts("DATA/vict") ||
           starts("DATA/Victory.") || starts("DATA/return.") || starts("DATA/defeat.") || starts("DATA/final.");
}

// For each texture the dump lists, the first folder with its PNG.
void LoadFromIndex(const std::string& indexPath, const std::vector<Folder>& folders) {
    std::vector<std::unordered_set<std::string>> pngs;
    for (const Folder& folder : folders) {
        pngs.push_back(Pngs(folder.path));
    }
    @autoreleasepool {
        NSData* data = [NSData dataWithContentsOfFile:@(indexPath.c_str())];
        NSDictionary* index = data != nil ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil;
        NSArray* textures = [index isKindOfClass:NSDictionary.class] ? index[@"textures"] : nil;
        if (![textures isKindOfClass:NSArray.class]) {
            std::fprintf(stderr, "frontline: textures: can't read %s\n", indexPath.c_str());
            return;
        }
        for (NSDictionary* t in textures) {
            NSString* png = t[@"png"];
            if (![png isKindOfClass:NSString.class]) {
                continue;
            }
            const std::string relative = png.UTF8String;
            if (StaysAsItIs(relative)) {
                continue;
            }
            for (size_t f = 0; f < folders.size(); f++) {
                if (pngs[f].count(relative) != 0) {
                    const uint64_t key = ParseKey(t[@"hash"]);
                    if (key != 0 && s_paths.emplace(key, Png{folders[f].path + "/" + relative, folders[f].overPack}).second) {
                        s_shapes.insert(ShapeKey(FormatNamed(t[@"format"]), [t[@"width"] unsignedIntValue],
                                                 [t[@"height"] unsignedIntValue]));
                    }
                    break;
                }
            }
        }
    }
}

// Without the dump: the upscaler's logs, DATA/<n>/upscale.jsonl.
void LoadFromLogs(const std::vector<Folder>& folders) {
    for (const auto& [folder, overPack] : folders) {
        std::error_code error;
        const std::filesystem::path data = std::filesystem::path(folder) / "DATA";
        for (auto it = std::filesystem::directory_iterator(data, error);
             !error && it != std::filesystem::directory_iterator(); it.increment(error)) {
            const std::filesystem::path log = it->path() / "upscale.jsonl";
            @autoreleasepool {
                NSString* text = [NSString stringWithContentsOfFile:@(log.c_str()) encoding:NSUTF8StringEncoding
                                                              error:nil];
                for (NSString* line in [text componentsSeparatedByString:@"\n"]) {
                    NSData* bytes = [line dataUsingEncoding:NSUTF8StringEncoding];
                    NSDictionary* entry =
                        line.length != 0 ? [NSJSONSerialization JSONObjectWithData:bytes options:0 error:nil] : nil;
                    if (![entry isKindOfClass:NSDictionary.class] || ![entry[@"png"] isKindOfClass:NSString.class]) {
                        continue;
                    }
                    if (StaysAsItIs([entry[@"png"] UTF8String])) {
                        continue;
                    }
                    const std::string path = folder + "/" + [entry[@"png"] UTF8String];
                    const uint64_t key = ParseKey(entry[@"hash"]);
                    if (key != 0 && s_paths.count(key) == 0 && std::filesystem::is_regular_file(path, error)) {
                        s_paths.emplace(key, Png{path, overPack});
                    }
                }
            }
        }
    }
}

// A picture's size, without decoding it.
bool PictureSize(const std::string& path, uint32_t* width, uint32_t* height) {
    CGImageSourceRef source =
        CGImageSourceCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:@(path.c_str())], nullptr);
    NSDictionary* properties =
        source != nullptr ? CFBridgingRelease(CGImageSourceCopyPropertiesAtIndex(source, 0, nullptr)) : nil;
    if (source != nullptr) {
        CFRelease(source);
    }
    *width = [properties[(id)kCGImagePropertyPixelWidth] unsignedIntValue];
    *height = [properties[(id)kCGImagePropertyPixelHeight] unsignedIntValue];
    return *width != 0 && *height != 0;
}

// The texture that stands for a picture asked for by name: 4 x 4 RGBA8, the name its
// texels.
void NameTexels(const char* name, uint8_t* texels) {
    std::memset(texels, 0, kNamedTexels);
    std::snprintf(reinterpret_cast<char*>(texels), kNamedTexels, "picture %s", name);
}

// Our own pictures: overrides.json, and the PNGs beside it.
void LoadPictures() {
    const std::string path = overlay::ContentReadPath("../hud/overrides.json");
    if (path.empty()) {
        return;
    }
    @autoreleasepool {
        NSData* data = [NSData dataWithContentsOfFile:@(path.c_str())];
        NSDictionary* file = data != nil ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil;
        NSArray* pictures = [file isKindOfClass:NSDictionary.class] ? file[@"pictures"] : nil;
        if (![pictures isKindOfClass:NSArray.class]) {
            std::fprintf(stderr, "frontline: textures: can't read %s\n", path.c_str());
            return;
        }
        for (NSDictionary* p in pictures) {
            // (One that's only asked for by name stands for no texture of the disc's.)
            const bool named = [p isKindOfClass:NSDictionary.class] && p[@"hash"] == nil;
            if (![p isKindOfClass:NSDictionary.class] || ![p[@"png"] isKindOfClass:NSString.class] ||
                (named ? ![p[@"texture"] isKindOfClass:NSString.class]
                       : ![p[@"hash"] isKindOfClass:NSString.class] || ![p[@"width"] isKindOfClass:NSNumber.class] ||
                             ![p[@"height"] isKindOfClass:NSNumber.class])) {
                std::fprintf(stderr, "frontline: textures: an entry of %s has something missing\n", path.c_str());
                continue;
            }
            const uint32_t format = named ? 0 : FormatNamed(p[@"format"]);
            const uint32_t width = [p[@"width"] unsignedIntValue], height = [p[@"height"] unsignedIntValue];
            const uint64_t key = named ? 0 : ParseKey(p[@"hash"]);
            const std::string png =
                std::filesystem::path(path).replace_filename([p[@"png"] UTF8String]).string();
            std::error_code error;
            if ((!named && (key == 0 || format == 0 || width == 0 || height == 0)) ||
                !std::filesystem::is_regular_file(png, error)) {
                std::fprintf(stderr, "frontline: textures: no picture %s\n", png.c_str());
                continue;
            }
            uint32_t shownWidth = 0, shownHeight = 0;
            if (!PictureSize(png, &shownWidth, &shownHeight)) {
                std::fprintf(stderr, "frontline: textures: can't read %s\n", png.c_str());
                continue;
            }
            if (!named) {
                s_pictures[key] = {png, width, height, shownWidth, shownHeight};
                s_pictureShapes.insert(ShapeKey(format, width, height));
            }
            // ... and for who asks for it by name (NamedPicture).
            if ([p[@"texture"] isKindOfClass:NSString.class]) {
                uint8_t texels[kNamedTexels];
                NameTexels([p[@"texture"] UTF8String], texels);
                s_pictures[ContentKey(kTexRGBA8, 4, 4, texels, nullptr, 0, 0)] = {png, 4, 4, shownWidth, shownHeight};
                s_pictureShapes.insert(ShapeKey(ShapeFormat(kTexRGBA8), 4, 4));
            }
        }
    }
}

// The size of the clear picture ours is put in the middle of: its texture's shape,
// so it's drawn whole and unstretched. (The console's pixels are square: its 448
// lines are the middle of 480.) The clear edge all round (a fiftieth) keeps the
// filter from smearing what's at the picture's own.
void FittedSize(const Picture& picture, uint32_t* width, uint32_t* height) {
    const float shape = (float)picture.width / picture.height;
    const uint32_t w = picture.shownWidth, h = picture.shownHeight, edge = std::max(2u, std::max(w, h) / 50);
    *width = w + 2 * edge;
    *height = h + 2 * edge;
    if (*width < *height * shape) {
        *width = (uint32_t)std::lround(*height * shape);
    } else {
        *height = (uint32_t)std::lround(*width / shape);
    }
}

void Fit(const Picture& picture, uint32_t* width, uint32_t* height, std::vector<uint8_t>& rgba) {
    const uint32_t w = *width, h = *height;
    uint32_t outW, outH;
    FittedSize(picture, &outW, &outH);
    std::vector<uint8_t> out((size_t)outW * outH * 4 * 2, 0);
    const uint32_t left = (outW - w) / 2, top = (outH - h) / 2;
    for (uint32_t y = 0; y < outH; y++) {
        // (The clear part takes the colors beside it, which the filter mixes in.)
        const uint8_t* from = rgba.data() + (size_t)std::clamp((int)y - (int)top, 0, (int)h - 1) * w * 4;
        uint8_t* to = out.data() + (size_t)y * outW * 4;
        for (uint32_t x = 0; x < outW; x++, to += 4) {
            const int at = (int)x - (int)left;
            std::memcpy(to, from + (size_t)std::clamp(at, 0, (int)w - 1) * 4, 4);
            if (y < top || y >= top + h || at < 0 || at >= (int)w) {
                to[3] = 0;
            }
        }
    }
    rgba = std::move(out);
    *width = outW;
    *height = outH;
}

// The launcher's HD textures.
void LoadPack() {
    const char* env = std::getenv("FRONTLINE_HD_TEXTURES");
    if (TurnedOff(env) || TurnedOff(std::getenv("FRONTLINE_TEXTURES"))) {
        return;
    }
    const std::string folder = env != nullptr && *env != 0 ? env : s_packFolder;
    if (folder.empty() || !s_pack.Open(folder, upscale::kRecipe)) {
        return;
    }
    for (const auto& [key, t] : s_pack.Index()) {
        s_packShapes.insert(ShapeKey(0, t.width / 2u, t.height / 2u));
        s_packShapes.insert(ShapeKey(0, t.width / 4u, t.height / 4u));
    }
    std::fprintf(stderr, "frontline: %zu HD textures in %s\n", s_pack.Index().size(), folder.c_str());
}

void Load() {
    const char* trace = std::getenv("FRONTLINE_TEXTURES_TRACE");
    s_trace = trace != nullptr && std::atoi(trace) != 0;
    LoadPictures();
    LoadPack();
    const std::vector<Folder> folders = Folders();
    if (folders.empty()) {
        s_shapeFilter = true;
        return;
    }
    const std::string index = IndexPath();
    s_shapeFilter = !index.empty();
    if (!index.empty()) {
        LoadFromIndex(index, folders);
    } else {
        LoadFromLogs(folders);
    }
    std::string list;
    for (const Folder& folder : folders) {
        list += (list.empty() ? "" : ", ") + folder.path;
    }
    std::fprintf(stderr, "frontline: %zu texture replacements in %s%s\n", s_paths.size(), list.c_str(),
                 index.empty() ? " (from their upscale.jsonl logs)" : "");
}

std::atomic<bool> s_loaded;

void EnsureLoaded() {
    if (!s_loaded.load(std::memory_order_acquire)) {
        os::RunAside(^{
            std::call_once(s_loadOnce, [] {
                Load();
                s_loaded.store(true, std::memory_order_release);
            });
        });
    }
}

// RGBA8 rows of a CGImage, straight alpha, if it's already in that layout
// (as PNGs decode: 8 bits a channel, RGB, alpha last or none).
bool CopyRows(CGImageRef image, uint8_t* out, uint32_t width, uint32_t height) {
    const CGBitmapInfo info = CGImageGetBitmapInfo(image);
    const CGImageAlphaInfo alpha = (CGImageAlphaInfo)(info & kCGBitmapAlphaInfoMask);
    const uint32_t order = info & kCGBitmapByteOrderMask;
    const size_t bpp = CGImageGetBitsPerPixel(image);
    CGColorSpaceRef space = CGImageGetColorSpace(image);
    if (CGImageGetBitsPerComponent(image) != 8 || (info & kCGBitmapFloatComponents) ||
        (order != kCGBitmapByteOrderDefault && order != kCGBitmapByteOrder32Big) || space == nullptr ||
        CGColorSpaceGetModel(space) != kCGColorSpaceModelRGB) {
        return false;
    }
    const bool hasAlpha = alpha == kCGImageAlphaLast || alpha == kCGImageAlphaPremultipliedLast;
    const bool skip = alpha == kCGImageAlphaNoneSkipLast;
    if (!((bpp == 32 && (hasAlpha || skip)) || (bpp == 24 && alpha == kCGImageAlphaNone))) {
        return false;
    }
    CFDataRef data = CGDataProviderCopyData(CGImageGetDataProvider(image));
    if (data == nullptr) {
        return false;
    }
    const uint8_t* bytes = CFDataGetBytePtr(data);
    const size_t stride = CGImageGetBytesPerRow(image), step = bpp / 8;
    for (uint32_t y = 0; y < height; y++) {
        const uint8_t* row = bytes + y * stride;
        uint8_t* dst = out + (size_t)y * width * 4;
        for (uint32_t x = 0; x < width; x++, row += step, dst += 4) {
            dst[0] = row[0], dst[1] = row[1], dst[2] = row[2];
            dst[3] = hasAlpha ? row[3] : 255;
            if (alpha == kCGImageAlphaPremultipliedLast && dst[3] != 0 && dst[3] != 255) {
                for (int c = 0; c < 3; c++) {
                    dst[c] = (uint8_t)std::min(255, (dst[c] * 255 + dst[3] / 2) / dst[3]);
                }
            }
        }
    }
    CFRelease(data);
    return true;
}

// Anything else (16-bit, gray, indexed PNGs): drawn into an RGBA8 context,
// which premultiplies, then divided back out.
bool DrawRows(CGImageRef image, uint8_t* out, uint32_t width, uint32_t height) {
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef context = CGBitmapContextCreate(out, width, height, 8, (size_t)width * 4, space,
                                                 kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big);
    CGColorSpaceRelease(space);
    if (context == nullptr) {
        return false;
    }
    CGContextSetBlendMode(context, kCGBlendModeCopy);
    CGContextDrawImage(context, CGRectMake(0, 0, width, height), image);
    CGContextRelease(context);
    for (size_t i = 0; i < (size_t)width * height; i++) {
        uint8_t* p = out + i * 4;
        if (p[3] != 0 && p[3] != 255) {
            for (int c = 0; c < 3; c++) {
                p[c] = (uint8_t)std::min(255, (p[c] * 255 + p[3] / 2) / p[3]);
            }
        }
    }
    return true;
}

}  // namespace

void FindReplacements() {
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        EnsureLoaded();
    });
}

bool ReplacementsOn() {
    EnsureLoaded();
    return (!s_paths.empty() || !s_pack.Index().empty()) && !Mode1999() && s_on.load(std::memory_order_relaxed);
}

uint64_t ReplacementFor(uint32_t format, uint32_t width, uint32_t height, const uint8_t* texels,
                        const uint8_t* palette, uint32_t tlutFormat, uint32_t paletteCount) {
    const uint32_t shape = ShapeFormat(format);
    if (s_shapeFilter && s_shapes.count(ShapeKey(shape, width, height)) == 0 &&
        (shape == 0 || s_packShapes.count(ShapeKey(0, width, height)) == 0)) {
        return 0;
    }
    const uint64_t key = ContentKey(format, width, height, texels, palette, tlutFormat, paletteCount);
    return s_paths.count(key) != 0 || s_pack.Find(key) != nullptr ? key : 0;
}

uint64_t PictureFor(uint32_t format, uint32_t width, uint32_t height, const uint8_t* texels, const uint8_t* palette,
                    uint32_t tlutFormat, uint32_t paletteCount) {
    EnsureLoaded();
    // (1999 mode has the disc's. What's asked for by name stays: the disc may have none.)
    if (Mode1999() && !(format == kTexRGBA8 && width == 4 && height == 4)) {
        return 0;
    }
    if (s_pictureShapes.count(ShapeKey(ShapeFormat(format), width, height)) == 0) {
        return 0;
    }
    const uint64_t key = ContentKey(format, width, height, texels, palette, tlutFormat, paletteCount);
    return s_pictures.count(key) != 0 ? key : 0;
}

// (`source` is let go.)
static bool Decoded(CGImageSourceRef source, const char* name, uint32_t* width, uint32_t* height,
                    std::vector<uint8_t>& rgba) {
    bool ok = false;
    CGImageRef image = source != nullptr ? CGImageSourceCreateImageAtIndex(source, 0, nullptr) : nullptr;
    if (source != nullptr) {
        CFRelease(source);
    }
    if (image != nullptr) {
        const uint32_t w = (uint32_t)CGImageGetWidth(image), h = (uint32_t)CGImageGetHeight(image);
        if (w != 0 && h != 0 && w <= 16384 && h <= 16384) {
            rgba.assign((size_t)w * h * 4 * 2, 0);
            ok = CopyRows(image, rgba.data(), w, h) || DrawRows(image, rgba.data(), w, h);
            *width = w;
            *height = h;
        }
        CGImageRelease(image);
    }
    if (!ok) {
        std::fprintf(stderr, "frontline: textures: can't read %s\n", name);
    }
    return ok;
}

bool ReadPicture(const std::string& path, uint32_t* width, uint32_t* height, std::vector<uint8_t>& rgba) {
    @autoreleasepool {
        NSURL* url = [NSURL fileURLWithPath:@(path.c_str())];
        return Decoded(CGImageSourceCreateWithURL((__bridge CFURLRef)url, nullptr), path.c_str(), width, height, rgba);
    }
}

bool ReadPicture(const std::vector<uint8_t>& file, const char* name, uint32_t* width, uint32_t* height,
                 std::vector<uint8_t>& rgba) {
    @autoreleasepool {
        NSData* data = [NSData dataWithBytes:file.data() length:file.size()];
        return Decoded(CGImageSourceCreateWithData((__bridge CFDataRef)data, nullptr), name, width, height, rgba);
    }
}

bool NamedPicture(const char* name, uint8_t* texels) {
    NameTexels(name, texels);
    return PictureFor(kTexRGBA8, 4, 4, texels, nullptr, 0, 0) != 0;
}

bool PictureSeen(uint64_t key, float* across, float* down) {
    const auto it = s_pictures.find(key);
    if (it == s_pictures.end()) {
        return false;
    }
    uint32_t width, height;
    FittedSize(it->second, &width, &height);
    *across = (float)it->second.shownWidth / width;
    *down = (float)it->second.shownHeight / height;
    return true;
}

bool LoadPicture(uint64_t key, uint32_t* width, uint32_t* height, std::vector<uint8_t>& rgba) {
    const auto it = s_pictures.find(key);
    if (it == s_pictures.end() || !ReadPicture(it->second.path, width, height, rgba) ||
        *width != it->second.shownWidth || *height != it->second.shownHeight) {
        return false;
    }
    Fit(it->second, width, height, rgba);
    if (s_trace) {
        std::fprintf(stderr, "frontline: texture %016llx -> %s (%ux%u)\n", (unsigned long long)key,
                     it->second.path.c_str(), *width, *height);
    }
    return true;
}

bool PackedReplacement(uint64_t key, PackedPicture* picture) {
    const auto it = s_paths.find(key);
    const upscale::PackedTexture* t = it != s_paths.end() && it->second.overPack ? nullptr : s_pack.Find(key);
    if (t == nullptr || t->format != upscale::kAstc4x4 || t->size != upscale::TextureBytes(t->width, t->height)) {
        return false;
    }
    *picture = {s_pack.Data(*t), t->width, t->height, t->levels};
    if (s_trace) {
        std::fprintf(stderr, "frontline: texture %016llx -> HD (%ux%u)\n", (unsigned long long)key, t->width, t->height);
    }
    return true;
}

bool LoadReplacement(uint64_t key, uint32_t* width, uint32_t* height, std::vector<uint8_t>& rgba) {
    const auto it = s_paths.find(key);
    if (it == s_paths.end() || !ReadPicture(it->second.path, width, height, rgba)) {
        return false;
    }
    if (s_trace) {
        std::fprintf(stderr, "frontline: texture %016llx -> %s (%ux%u)\n", (unsigned long long)key,
                     it->second.path.c_str(),
                     *width, *height);
    }
    return true;
}

}  // namespace frontline::render

bool frontline::TextureReplacementsAvailable() {
    // (Asked by the app's main thread, which doesn't wait for them.)
    return render::s_loaded.load(std::memory_order_acquire) &&
           (!render::s_paths.empty() || !render::s_pack.Index().empty());
}

bool frontline::TextureReplacementsOn() { return render::ReplacementsOn(); }

void frontline::SetTextureReplacementsOn(bool on) {
    render::s_on.store(on, std::memory_order_relaxed);
    std::fprintf(stderr, "frontline: texture replacements %s\n", on ? "on" : "off");
}

void frontline::SetHdTexturesFolder(const char* folder) { render::s_packFolder = folder != nullptr ? folder : ""; }
