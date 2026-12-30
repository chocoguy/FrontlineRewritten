// The real disc's textures (upscaletest.h).
#include "upscaletest.h"

#import <CoreGraphics/CoreGraphics.h>
#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <string>
#include <unordered_map>

#include "render/texture_decode.h"
#include "upscale/disc_textures.h"
#include "upscale/prepare.h"

namespace {

using namespace frontline::upscale;

double Now() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// The dump's PNG against our own decoding: the same bytes.
bool SamePicture(NSString* path, const DiscTexture& t) {
    CGImageSourceRef source = CGImageSourceCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:path], nullptr);
    CGImageRef image = source != nullptr ? CGImageSourceCreateImageAtIndex(source, 0, nullptr) : nullptr;
    bool same = image != nullptr && CGImageGetWidth(image) == t.width && CGImageGetHeight(image) == t.height &&
                CGImageGetBitsPerPixel(image) == 32 && CGImageGetAlphaInfo(image) == kCGImageAlphaLast;
    if (same) {
        std::vector<uint8_t> rgba((size_t)t.width * t.height * 4);
        frontline::render::DecodeTexture(t.texels.data(), t.format, t.width, t.height, t.palette.data(), t.paletteFormat,
                                         rgba.data());
        CFDataRef data = CGDataProviderCopyData(CGImageGetDataProvider(image));
        const size_t stride = CGImageGetBytesPerRow(image);
        for (uint32_t y = 0; y < t.height && same; y++) {
            same = std::memcmp(CFDataGetBytePtr(data) + y * stride, &rgba[(size_t)y * t.width * 4], t.width * 4) == 0;
        }
        CFRelease(data);
    }
    if (image != nullptr) {
        CGImageRelease(image);
    }
    if (source != nullptr) {
        CFRelease(source);
    }
    return same;
}

}  // namespace

void TestDisc(const char* disc, const char* dump, const char* upscaled) {
    std::printf("the disc's textures\n");
    std::vector<DiscTexture> found;
    double start = Now();
    EXPECT(ReadDiscTextures(disc, &found), "none in %s", disc);
    std::printf("  %zu textures read in %.2f s\n", found.size(), Now() - start);
    std::atomic<bool> stop{true};
    std::vector<DiscTexture> stopped;
    EXPECT(!ReadDiscTextures(disc, &stopped, &stop), "it doesn't stop");

    // Each through all but the model (its picture just enlarged): the time that takes, and
    // that cutouts keep as much solid as they had.
    start = Now();
    static std::atomic<size_t> cutouts, soft, strayed, thinned;  // (static: a block copies the rest)
    const DiscTexture* textures = found.data();
    dispatch_apply(found.size(), DISPATCH_APPLY_AUTO, ^(size_t i) {
        const Prepared t = Prepare(textures[i]);
        std::vector<float> in((size_t)t.InputWidth() * t.InputHeight() * 3);
        ColorInput(t, in.data());
        const uint32_t w = t.InputWidth() * kModelScale;
        std::vector<float> made(in.size() * kModelScale * kModelScale);
        for (size_t p = 0; p < made.size() / 3; p++) {
            std::memcpy(&made[p * 3], &in[(p / w / kModelScale * t.InputWidth() + p % w / kModelScale) * 3], 3 * sizeof(float));
        }
        const float* color = t.NeedsModel() ? made.data() : nullptr;
        const std::vector<uint8_t> out = Finish(t, color, t.AlphaNeedsModel() ? made.data() : nullptr);
        strayed += out.size() != (size_t)t.width * t.height * t.scale * t.scale * 4;
        soft += t.alpha == Alpha::kSoft;
        if (t.alpha == Alpha::kCutout) {
            cutouts++;
            double before = 0, after = 0;
            for (float a : t.solid) {
                before += a;
            }
            for (size_t p = 3; p < out.size(); p += 4) {
                after += out[p] != 0;
            }
            thinned += std::fabs(after / (t.scale * t.scale) - before) > 0.03 * (double)t.solid.size();
        }
    });
    std::printf("  prepared and finished in %.2f s; %zu cutouts, %zu with soft alpha\n", Now() - start, cutouts.load(),
                soft.load());
    EXPECT(strayed == 0, "%zu came out the wrong size", strayed.load());
    EXPECT(thinned == 0, "%zu cutouts have more or less of them solid", thinned.load());
    if (dump == nullptr) {
        return;
    }

    @autoreleasepool {
        std::unordered_map<uint64_t, const DiscTexture*> byKey;
        for (const DiscTexture& t : found) {
            byKey[t.key] = &t;
        }
        NSString* folder = @(dump);
        NSData* json = [NSData dataWithContentsOfFile:[folder stringByAppendingPathComponent:@"index.json"]];
        NSDictionary* index = json != nil ? [NSJSONSerialization JSONObjectWithData:json options:0 error:nil] : nil;
        EXPECT(index != nil, "can't read %s/index.json", dump);
        std::vector<std::pair<NSString*, const DiscTexture*>> pictures;
        size_t missing = 0;
        for (NSDictionary* t in index[@"textures"]) {
            NSArray<NSString*>* parts = [t[@"png"] pathComponents];
            if (parts.count < 2 || parts[1].length != 1 || parts[1].intValue < 1 || parts[1].intValue > 7) {
                continue;
            }
            const auto at = byKey.find(std::strtoull([t[@"hash"] UTF8String], nullptr, 16));
            if (at == byKey.end()) {
                missing++;
                continue;
            }
            pictures.emplace_back([folder stringByAppendingPathComponent:t[@"png"]], at->second);
        }
        EXPECT(missing == 0, "%zu of the dump's weren't found", missing);
        EXPECT(pictures.size() == found.size(), "%zu found, the dump has %zu", found.size(), pictures.size());
        static std::atomic<size_t> differ;
        const auto* all = &pictures;
        dispatch_apply(pictures.size(), DISPATCH_APPLY_AUTO, ^(size_t i) {
            @autoreleasepool {
                differ += !SamePicture((*all)[i].first, *(*all)[i].second);
            }
        });
        EXPECT(differ == 0, "%zu look different from the dump's", differ.load());
        std::printf("  %zu compared with the dump\n", pictures.size());

        size_t logged = 0;
        for (int level = 1; upscaled != nullptr && level <= 7; level++) {
            NSString* path = [NSString stringWithFormat:@"%s/DATA/%d/upscale.jsonl", upscaled, level];
            NSString* text = [NSString stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:nil];
            for (NSString* line in [text componentsSeparatedByString:@"\n"]) {
                NSDictionary* t = line.length == 0 ? nil
                    : [NSJSONSerialization JSONObjectWithData:[line dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
                const auto at = byKey.find(std::strtoull([t[@"hash"] UTF8String] ?: "0", nullptr, 16));
                if (at == byKey.end()) {
                    EXPECT(t == nil, "%s was upscaled, not found", [t[@"png"] UTF8String]);
                    continue;
                }
                static NSString* const kEdges[] = {@"reflect", @"wrap", @"edge"};
                static NSString* const kAlphas[] = {@"opaque", @"cutout", @"soft"};
                const Prepared p = Prepare(*at->second);
                EXPECT([t[@"scale"] intValue] == p.scale && [t[@"pad"] isEqual:kEdges[(int)p.edges]] &&
                           [t[@"alpha"] isEqual:kAlphas[(int)p.alpha]] && (t[@"model"] != NSNull.null) == p.NeedsModel(),
                       "%s: %dx, %s, %s here", [t[@"png"] UTF8String], p.scale, kEdges[(int)p.edges].UTF8String,
                       kAlphas[(int)p.alpha].UTF8String);
                logged++;
            }
        }
        std::printf("  %zu planned as the Python tool did\n", logged);
    }
}
