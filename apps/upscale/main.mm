// Upscales a disc's level textures into a folder, as the launcher does:
//   frontline_upscale <disc folder> <folder> [--stop-after SECONDS]
//   frontline_upscale --export <folder> <where to> [content key ...]
// The first goes on from where it stopped (Ctrl-C, or --stop-after, for tests). The second
// writes what's in the folder as PNGs named by content key, all of them or those named.
#import <CoreGraphics/CoreGraphics.h>
#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/resource.h>
#include <thread>
#include <unordered_set>
#include <vector>

#include "upscale/encode.h"
#include "upscale/job.h"
#include "upscale/pack.h"

using namespace frontline::upscale;

static volatile std::sig_atomic_t s_interrupted;

static bool WritePng(NSString* path, const std::vector<uint8_t>& rgba, uint32_t width, uint32_t height) {
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGDataProviderRef data = CGDataProviderCreateWithData(nullptr, rgba.data(), rgba.size(), nullptr);
    CGImageRef image = CGImageCreate(width, height, 8, 32, (size_t)width * 4, space, (CGBitmapInfo)kCGImageAlphaLast, data,
                                     nullptr, false, kCGRenderingIntentDefault);
    CGImageDestinationRef file =
        CGImageDestinationCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:path], CFSTR("public.png"), 1, nullptr);
    bool ok = image != nullptr && file != nullptr;
    if (ok) {
        CGImageDestinationAddImage(file, image, nullptr);
        ok = CGImageDestinationFinalize(file);
    }
    if (file != nullptr) {
        CFRelease(file);
    }
    CGImageRelease(image);
    CGDataProviderRelease(data);
    CGColorSpaceRelease(space);
    return ok;
}

static int Export(int argc, char** argv) {
    PackReader pack;
    if (!pack.Open(argv[2], kRecipe)) {
        std::fprintf(stderr, "frontline_upscale: no textures in %s\n", argv[2]);
        return 1;
    }
    std::unordered_set<uint64_t> wanted;
    for (int i = 4; i < argc; i++) {
        wanted.insert(std::strtoull(argv[i], nullptr, 16));
    }
    [NSFileManager.defaultManager createDirectoryAtPath:@(argv[3]) withIntermediateDirectories:YES attributes:nil error:nil];
    std::vector<const PackedTexture*> textures;
    for (const auto& [key, t] : pack.Index()) {
        if (wanted.empty() || wanted.contains(key)) {
            textures.push_back(&t);
        }
    }
    static std::atomic<int> failed;
    const PackedTexture* const* all = textures.data();
    const PackReader* from = &pack;
    dispatch_apply(textures.size(), DISPATCH_APPLY_AUTO, ^(size_t i) {
        @autoreleasepool {
            const PackedTexture& t = *all[i];
            const std::vector<uint8_t> rgba = Decode(from->Data(t), t.width, t.height);
            NSString* path = [NSString stringWithFormat:@"%s/%016llx.png", argv[3], t.key];
            failed += rgba.empty() || !WritePng(path, rgba, t.width, t.height);
        }
    });
    std::printf("%zu textures written to %s, %d failed\n", textures.size(), argv[3], failed.load());
    return failed != 0 || textures.empty();
}

int main(int argc, char** argv) {
    if (argc >= 4 && std::strcmp(argv[1], "--export") == 0) {
        return Export(argc, argv);
    }
    double stopAfter = 0;
    if (argc == 5 && std::strcmp(argv[3], "--stop-after") == 0) {
        stopAfter = std::atof(argv[4]);
    } else if (argc != 3) {
        std::fprintf(stderr, "usage: frontline_upscale <disc folder> <folder> [--stop-after SECONDS]\n"
                             "       frontline_upscale --export <folder> <where to> [content key ...]\n");
        return 2;
    }
    std::signal(SIGINT, [](int) { s_interrupted = 1; });
    const auto start = std::chrono::steady_clock::now();
    auto seconds = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(); };
    StartUpscaling(argv[1], argv[2]);
    Status now;
    double said = 0;
    bool reading = true;
    do {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        now = UpscalingStatus();
        if (reading && now.stage != Stage::kReading) {
            reading = false;
            std::printf("%zu of %zu done before, %.0f MB to make; %.1f s to find out\n", now.before, now.total,
                        (double)now.bytesNeeded / 1e6, seconds());
        }
        if (now.stage == Stage::kWorking && seconds() - said >= 2) {
            said = seconds();
            std::printf("  %zu of %zu, %.0f s left\n", now.done, now.total, now.secondsLeft);
            std::fflush(stdout);
        }
        if (s_interrupted || (stopAfter > 0 && seconds() >= stopAfter)) {
            const double asked = seconds();
            StopUpscaling();
            std::printf("stopped in %.2f s\n", seconds() - asked);
            now = UpscalingStatus();
        }
    } while (now.stage == Stage::kReading || now.stage == Stage::kWorking);
    rusage used;
    getrusage(RUSAGE_SELF, &used);
    static const char* const kStages[] = {"idle", "reading", "working", "paused", "done", "failed"};
    std::printf("%s: %zu of %zu (%zu now) in %.1f s; problem %d; at most %.0f MB of memory\n", kStages[(int)now.stage],
                now.done, now.total, now.done - now.before, seconds(), (int)now.problem, (double)used.ru_maxrss / 1e6);
    return now.stage == Stage::kFailed;
}
