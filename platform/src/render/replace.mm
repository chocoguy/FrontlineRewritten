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
// Folders, first found wins:
// - FRONTLINE_TEXTURES: one or more, separated by ':'. 0 or off turns
//   replacements off.
// - the source tree's build/textures_up (editor builds: the upscaler's
//   output, used as it is written)
// - the app's textures/ resources
// Every folder at once: a texture is taken from the first folder that has
// its PNG, so a folder of hand-made ones can go before the upscaler's.
//
// Which hash a PNG's path stands for comes from the dump's index.json:
// FRONTLINE_TEXTURE_DUMP (the dump folder), else the source tree's
// build/textures (editor builds). Without one, the folders' own
// upscale.jsonl logs (from tools/upscale_textures.py) are used, which cover
// only what the upscaler wrote.
//
// FRONTLINE_TEXTURES_TRACE=1 prints each replacement as it loads.
#include "replace.h"

#import <CommonCrypto/CommonDigest.h>
#import <CoreGraphics/CoreGraphics.h>
#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>

#include <algorithm>
#include <atomic>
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
#undef BOOL
#include "texture_decode.h"

namespace frontline::render {
namespace {

std::once_flag s_loadOnce;
std::unordered_map<uint64_t, std::string> s_paths;  // content key -> PNG
// Shape format, width and height of every replaced texture (index.json
// only), so most textures are turned away without hashing them.
std::unordered_set<uint64_t> s_shapes;
bool s_shapeFilter;
std::atomic<bool> s_on{true};
bool s_trace;

uint64_t ShapeKey(uint32_t shapeFormat, uint32_t width, uint32_t height) {
    return (uint64_t)shapeFormat << 32 | (uint64_t)width << 16 | height;
}

// The shape file format of a texture's (0x10 more), for the ones the disc's
// textures use; 0 for the rest.
uint32_t ShapeFormat(uint32_t format) {
    switch (format) {
    case kTexRGB565:
    case kTexRGBA8:
    case kTexC4:
    case kTexC8:
    case kTexCMPR:
        return 0x10 + format;
    default:
        return 0;
    }
}

std::vector<std::string> Folders() {
    std::vector<std::string> folders;
    if (const char* env = std::getenv("FRONTLINE_TEXTURES"); env != nullptr && *env != 0) {
        if (std::strcmp(env, "0") == 0 || std::strcmp(env, "off") == 0) {
            return {};
        }
        std::string list = env;
        for (size_t start = 0; start <= list.size();) {
            size_t end = list.find(':', start);
            end = end == std::string::npos ? list.size() : end;
            if (end > start) {
                folders.push_back(list.substr(start, end - start));
            }
            start = end + 1;
        }
    }
#if defined(FRONTLINE_SOURCE_TEXTURES)
    folders.push_back(FRONTLINE_SOURCE_TEXTURES);
#endif
    @autoreleasepool {
        if (NSString* resources = NSBundle.mainBundle.resourcePath) {
            folders.push_back(std::string(resources.UTF8String) + "/textures");
        }
    }
    std::vector<std::string> found;
    for (const std::string& folder : folders) {
        std::error_code error;
        if (std::filesystem::is_directory(folder, error)) {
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

// For each texture the dump lists, the first folder with its PNG.
void LoadFromIndex(const std::string& indexPath, const std::vector<std::string>& folders) {
    std::vector<std::unordered_set<std::string>> pngs;
    for (const std::string& folder : folders) {
        pngs.push_back(Pngs(folder));
    }
    @autoreleasepool {
        NSData* data = [NSData dataWithContentsOfFile:@(indexPath.c_str())];
        NSDictionary* index = data != nil ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil;
        NSArray* textures = [index isKindOfClass:NSDictionary.class] ? index[@"textures"] : nil;
        if (![textures isKindOfClass:NSArray.class]) {
            std::fprintf(stderr, "frontline: textures: can't read %s\n", indexPath.c_str());
            return;
        }
        static NSDictionary* const kFormats = @{@"RGB565": @0x14, @"RGBA8": @0x16, @"C4": @0x18, @"C8": @0x19,
                                                @"CMPR": @0x1E};
        for (NSDictionary* t in textures) {
            NSString* png = t[@"png"];
            if (![png isKindOfClass:NSString.class]) {
                continue;
            }
            const std::string relative = png.UTF8String;
            for (size_t f = 0; f < folders.size(); f++) {
                if (pngs[f].count(relative) != 0) {
                    const uint64_t key = ParseKey(t[@"hash"]);
                    if (key != 0 && s_paths.emplace(key, folders[f] + "/" + relative).second) {
                        NSNumber* format = kFormats[t[@"format"]];
                        s_shapes.insert(ShapeKey(format.unsignedIntValue, [t[@"width"] unsignedIntValue],
                                                 [t[@"height"] unsignedIntValue]));
                    }
                    break;
                }
            }
        }
    }
    s_shapeFilter = true;
}

// Without the dump: the upscaler's logs, DATA/<n>/upscale.jsonl.
void LoadFromLogs(const std::vector<std::string>& folders) {
    for (const std::string& folder : folders) {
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
                    const std::string path = folder + "/" + [entry[@"png"] UTF8String];
                    const uint64_t key = ParseKey(entry[@"hash"]);
                    if (key != 0 && s_paths.count(key) == 0 && std::filesystem::is_regular_file(path, error)) {
                        s_paths.emplace(key, path);
                    }
                }
            }
        }
    }
}

void Load() {
    const char* trace = std::getenv("FRONTLINE_TEXTURES_TRACE");
    s_trace = trace != nullptr && std::atoi(trace) != 0;
    const std::vector<std::string> folders = Folders();
    if (folders.empty()) {
        return;
    }
    const std::string index = IndexPath();
    if (!index.empty()) {
        LoadFromIndex(index, folders);
    } else {
        LoadFromLogs(folders);
    }
    std::string list;
    for (const std::string& folder : folders) {
        list += (list.empty() ? "" : ", ") + folder;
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
    return !s_paths.empty() && s_on.load(std::memory_order_relaxed);
}

uint64_t ContentKey(uint32_t format, uint32_t width, uint32_t height, const uint8_t* texels, const uint8_t* palette,
                    uint32_t tlutFormat) {
    const uint32_t shapeFormat = ShapeFormat(format);
    if (shapeFormat == 0 || texels == nullptr) {
        return 0;
    }
    const bool indexed = format == kTexC4 || format == kTexC8;
    if (indexed && palette == nullptr) {
        return 0;
    }
    // The bytes tools/extract_textures.py's content_hash reads from the shape
    // file: they're the same in memory (texels and palettes stay big-endian).
    const uint8_t head[5] = {(uint8_t)shapeFormat, (uint8_t)(width >> 8), (uint8_t)width, (uint8_t)(height >> 8),
                             (uint8_t)height};
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"  // SHA-1 names content here; nothing is secured
    CC_SHA1_CTX sha;
    CC_SHA1_Init(&sha);
    CC_SHA1_Update(&sha, head, sizeof(head));
    CC_SHA1_Update(&sha, texels, TextureLevelSize(format, width, height));
    if (indexed) {
        const uint8_t type = (uint8_t)(0x30 + tlutFormat);
        CC_SHA1_Update(&sha, &type, 1);
        CC_SHA1_Update(&sha, palette, format == kTexC4 ? 32 : 512);
    }
    uint8_t digest[CC_SHA1_DIGEST_LENGTH];
    CC_SHA1_Final(digest, &sha);
#pragma clang diagnostic pop
    uint64_t key = 0;
    for (int i = 0; i < 8; i++) {
        key = key << 8 | digest[i];
    }
    return key;
}

uint64_t ReplacementFor(uint32_t format, uint32_t width, uint32_t height, const uint8_t* texels,
                        const uint8_t* palette, uint32_t tlutFormat) {
    if (s_shapeFilter && s_shapes.count(ShapeKey(ShapeFormat(format), width, height)) == 0) {
        return 0;
    }
    const uint64_t key = ContentKey(format, width, height, texels, palette, tlutFormat);
    return s_paths.count(key) != 0 ? key : 0;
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

bool LoadReplacement(uint64_t key, uint32_t* width, uint32_t* height, std::vector<uint8_t>& rgba) {
    const auto it = s_paths.find(key);
    if (it == s_paths.end() || !ReadPicture(it->second, width, height, rgba)) {
        return false;
    }
    if (s_trace) {
        std::fprintf(stderr, "frontline: texture %016llx -> %s (%ux%u)\n", (unsigned long long)key, it->second.c_str(),
                     *width, *height);
    }
    return true;
}

}  // namespace frontline::render

bool frontline::TextureReplacementsAvailable() {
    // (Asked by the app's main thread, which doesn't wait for them.)
    return render::s_loaded.load(std::memory_order_acquire) && !render::s_paths.empty();
}

bool frontline::TextureReplacementsOn() { return render::ReplacementsOn(); }

void frontline::SetTextureReplacementsOn(bool on) {
    render::s_on.store(on, std::memory_order_relaxed);
    std::fprintf(stderr, "frontline: texture replacements %s\n", on ? "on" : "off");
}
