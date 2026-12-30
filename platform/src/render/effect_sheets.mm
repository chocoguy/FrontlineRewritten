// Making the animated sheets (effect_sheets.h).

#include "effect_sheets.h"

#import <Foundation/Foundation.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

#include "commit.h"
#include "flashes.h"

namespace frontline::render {
namespace {

id<MTLTexture> g_fire, g_smoke, g_thrown;  // (good once g_ready is set)
std::atomic<bool> g_ready;

constexpr uint32_t kAtOnce = 1;  // frames in a command buffer, so that what else the GPU does gets its turns

id<MTLTexture> SheetTexture(id<MTLDevice> device, const SheetKind& kind, NSString* label) {
    MTLTextureDescriptor* desc = [MTLTextureDescriptor new];
    desc.textureType = MTLTextureType2DArray;
    desc.pixelFormat = MTLPixelFormatRGBA8Unorm;
    desc.width = desc.height = kind.side;
    desc.arrayLength = (NSUInteger)kind.lives * kind.frames;
    desc.mipmapLevelCount = 5;
    desc.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
    desc.storageMode = MTLStorageModePrivate;
    id<MTLTexture> texture = [device newTextureWithDescriptor:desc];
    texture.label = label;
    return texture;
}

// Draws them all, with two command buffers on the GPU at a time. False if it can't.
bool Draw(id<MTLDevice> device) {
    const uint64_t start = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    NSError* error = nil;
    id<MTLLibrary> library = [device newLibraryWithSource:[NSString stringWithFormat:@"%s%s", kNoiseShaderSource, kSheetShaderSource]
                                                  options:nil
                                                    error:&error];
    auto kernelOf = [&](NSString* name) -> id<MTLComputePipelineState> {
        id<MTLFunction> function = [library newFunctionWithName:name];
        return function != nil ? [device newComputePipelineStateWithFunction:function error:&error] : nil;
    };
    id<MTLComputePipelineState> ball = kernelOf(@"sheet_frame"), thrown = kernelOf(@"thrown_frame");
    id<MTLCommandQueue> queue = [device newCommandQueue];
    queue.label = @"effect sheets";
    g_fire = SheetTexture(device, kFireSheets, @"fire sheets");
    g_smoke = SheetTexture(device, kSmokeSheets, @"smoke sheets");
    g_thrown = SheetTexture(device, kThrownSheets, @"thrown sheets");
    if (ball == nil || thrown == nil || queue == nil || g_fire == nil || g_smoke == nil || g_thrown == nil) {
        std::fprintf(stderr, "frontline: effect sheets: %s\n", error != nil ? error.localizedDescription.UTF8String : "no memory");
        return false;
    }
    struct {
        std::atomic<bool> failed{false};
        std::atomic<uint64_t> busy{0};
    } result;
    auto* const counts = &result;  // (its handlers are done before this returns)
    id<MTLCommandBuffer> before = nil, last = nil;
    auto commit = [&](id<MTLCommandBuffer> commands) {
        [commands addCompletedHandler:^(id<MTLCommandBuffer> c) {
            counts->busy += (uint64_t)((c.GPUEndTime - c.GPUStartTime) * 1e9);
            if (c.status == MTLCommandBufferStatusError) {
                counts->failed = true;
            }
        }];
        CommitWork(commands);
        [before waitUntilCompleted];
        before = last;
        last = commands;
    };
    enum { kSmoke, kFire, kThrown };
    for (const int which : {kSmoke, kThrown, kFire}) {
        const SheetKind& kind = which == kFire ? kFireSheets : which == kSmoke ? kSmokeSheets : kThrownSheets;
        id<MTLTexture> to = which == kFire ? g_fire : which == kSmoke ? g_smoke : g_thrown;
        const uint32_t slices = kind.lives * kind.frames;
        for (uint32_t from = 0; from < slices && !result.failed; from += kAtOnce) {
            @autoreleasepool {
                id<MTLCommandBuffer> commands = [queue commandBuffer];
                id<MTLComputeCommandEncoder> e = [commands computeCommandEncoder];
                [e setComputePipelineState:which == kThrown ? thrown : ball];
                [e setTexture:to atIndex:0];
                for (uint32_t slice = from; slice < slices && slice < from + kAtOnce; slice++) {
                    const SheetFrame frame = {.t = ((float)(slice % kind.frames) + 0.5f) / (float)kind.frames,
                                              .seed = 0.13f + 0.44f * (float)(slice / kind.frames),
                                              .slice = slice,
                                              .kind = which == kFire || (which == kThrown && slice >= slices / 2) ? 1u : 0u};
                    [e setBytes:&frame length:sizeof(frame) atIndex:0];
                    [e dispatchThreads:MTLSizeMake(kind.side, kind.side, 1) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)];
                }
                [e endEncoding];
                commit(commands);
            }
        }
        id<MTLCommandBuffer> commands = [queue commandBuffer];
        id<MTLBlitCommandEncoder> blit = [commands blitCommandEncoder];
        [blit generateMipmapsForTexture:to];
        [blit endEncoding];
        commit(commands);
    }
    [before waitUntilCompleted];
    [last waitUntilCompleted];
    if (result.failed) {
        std::fprintf(stderr, "frontline: effect sheets: the GPU couldn't draw them\n");
        return false;
    }
    std::fprintf(stderr, "frontline: effect sheets: %.0f MB in %.0f ms, %.0f of them the GPU's\n",
                 (double)(g_fire.allocatedSize + g_smoke.allocatedSize + g_thrown.allocatedSize) / 1048576.0,
                 (double)(clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - start) * 1e-6, (double)result.busy.load() * 1e-6);
    return true;
}

}  // namespace

void MakeSheets(id<MTLDevice> device) {
    static bool started;
    const char* wanted = std::getenv("FRONTLINE_SHEETS");
    if (started || (wanted != nullptr && std::strcmp(wanted, "off") == 0)) {
        return;
    }
    started = true;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        if (Draw(device)) {
            g_ready.store(true, std::memory_order_release);
        }
    });
}

bool SheetsReady() { return g_ready.load(std::memory_order_acquire); }
id<MTLTexture> FireSheets() { return g_fire; }
id<MTLTexture> SmokeSheets() { return g_smoke; }
id<MTLTexture> ThrownSheets() { return g_thrown; }

}  // namespace frontline::render
