// The video output on screen: what the TV would show.
//
// The displayed frame buffer (VI) is either a frame GX copied, kept as a
// texture, or one the CPU wrote (the movie player): YUV 4:2:2 in the frame
// buffer's memory, two pixels a word (Y0 U Y1 V), decoded here.

#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>

#include <mach/mach_time.h>
#include <pthread.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "editor/editor.h"
#include "frontline/display.h"
#include "frontline/platform.h"
#include "gx_metal.h"
#undef BOOL

namespace {

const char kDisplayShaders[] = R"msl(
#include <metal_stdlib>
using namespace metal;

struct Out {
    float4 pos [[position]];
    float2 uv;
};

// One triangle that covers the viewport.
vertex Out display_vertex(uint id [[vertex_id]]) {
    float2 p = float2((id << 1) & 2, id & 2);
    Out o;
    o.pos = float4(p * 2.0 - 1.0, 0.0, 1.0);
    o.uv = float2(p.x, 1.0 - p.y);
    return o;
}

// Frames rendered above the original resolution have mipmaps, for windows
// smaller than the render; the original's have one level.
fragment float4 display_rgb(Out in [[stage_in]], texture2d<float> frame [[texture(0)]]) {
    constexpr sampler s(filter::linear, mip_filter::linear, address::clamp_to_edge);
    return float4(frame.sample(s, in.uv).rgb, 1.0);
}

// The YUV frame as a texture of words: r = V, g = Y1, b = U, a = Y0.
static float3 yuv_pixel(texture2d<float> frame, int x, int y, uint width, uint height) {
    x = clamp(x, 0, int(width) - 1);
    y = clamp(y, 0, int(height) - 1);
    float4 w = frame.read(uint2(x / 2, y)) * 255.0;
    float c = 1.164 * (((x & 1) != 0 ? w.g : w.a) - 16.0);
    float u = w.b - 128.0, v = w.r - 128.0;
    return saturate(float3(c + 1.596 * v, c - 0.392 * u - 0.813 * v, c + 2.017 * u) / 255.0);
}

// Filtered between the four nearest pixels, as the RGB frame is.
fragment float4 display_yuv(Out in [[stage_in]], texture2d<float> frame [[texture(0)]]) {
    uint width = frame.get_width() * 2, height = frame.get_height();
    float2 p = in.uv * float2(width, height) - 0.5;
    int2 i = int2(floor(p));
    float2 f = p - floor(p);
    float3 top = mix(yuv_pixel(frame, i.x, i.y, width, height), yuv_pixel(frame, i.x + 1, i.y, width, height), f.x);
    float3 bottom =
        mix(yuv_pixel(frame, i.x, i.y + 1, width, height), yuv_pixel(frame, i.x + 1, i.y + 1, width, height), f.x);
    return float4(mix(top, bottom, f.y), 1.0);
}
)msl";

id<MTLRenderPipelineState> g_rgb, g_yuv;
// SetPictureSize's share of the drawable the picture fits in.
std::atomic<float> g_pictureSize{1};
MTLPixelFormat g_format = MTLPixelFormatInvalid;
id<MTLTexture> g_yuvFrames[3];  // a ring, so the CPU never writes one the GPU is reading
uint32_t g_yuvNext;

bool MakePipelines(MTLPixelFormat format) {
    if (format == g_format) {
        return true;
    }
    id<MTLDevice> device = frontline::gx::Device();
    NSError* error = nil;
    id<MTLLibrary> library = [device newLibraryWithSource:@(kDisplayShaders) options:nil error:&error];
    if (library == nil) {
        std::fprintf(stderr, "frontline: display shaders: %s\n", error.localizedDescription.UTF8String);
        std::abort();
    }
    MTLRenderPipelineDescriptor* desc = [MTLRenderPipelineDescriptor new];
    desc.vertexFunction = [library newFunctionWithName:@"display_vertex"];
    desc.colorAttachments[0].pixelFormat = format;
    desc.fragmentFunction = [library newFunctionWithName:@"display_rgb"];
    g_rgb = [device newRenderPipelineStateWithDescriptor:desc error:&error];
    desc.fragmentFunction = [library newFunctionWithName:@"display_yuv"];
    g_yuv = [device newRenderPipelineStateWithDescriptor:desc error:&error];
    if (g_rgb == nil || g_yuv == nil) {
        std::fprintf(stderr, "frontline: display pipelines: %s\n", error.localizedDescription.UTF8String);
        std::abort();
    }
    g_format = format;
    return true;
}

// The CPU-written frame buffer as a texture of words.
id<MTLTexture> YuvTexture(const frontline::DisplayedFrame& frame) {
    uint32_t words = frame.width / 2;
    id<MTLTexture> texture = g_yuvFrames[g_yuvNext];
    if (texture == nil || texture.width != words || texture.height != frame.height) {
        MTLTextureDescriptor* desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                        width:words
                                                                                       height:frame.height
                                                                                    mipmapped:NO];
        desc.storageMode = MTLStorageModeShared;
        desc.usage = MTLTextureUsageShaderRead;
        texture = [frontline::gx::Device() newTextureWithDescriptor:desc];
        g_yuvFrames[g_yuvNext] = texture;
    }
    g_yuvNext = (g_yuvNext + 1) % 3;
    [texture replaceRegion:MTLRegionMake2D(0, 0, words, frame.height)
               mipmapLevel:0
                 withBytes:ADDR_TO_PTR(const void, frame.xfb)
               bytesPerRow:words * 4];
    return texture;
}

void Encode(id<MTLCommandBuffer> commands, id<MTLTexture> target, const frontline::DisplayedFrame& frame) {
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = target;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1);
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> encoder = [commands renderCommandEncoderWithDescriptor:pass];

    frontline::editor::SetPicture(0, 0, 0, 0);
    if (frame.xfb != 0 && !frame.black && frame.width != 0 && frame.height != 0) {
        id<MTLTexture> texture = frontline::gx::XfbTexture(frame.xfb);
        bool yuv = texture == nil;
        if (yuv) {
            texture = YuvTexture(frame);
        }
        // The screen: 4:3, with the frame's lines on its 480 (the console's
        // overscan bands above and below the 448 it draws). A widescreen
        // level's frame is wider than 640 of the console's pixels and is the
        // whole screen: its lines fill the height, no bands. It fits in the
        // picture size's share of the target, centered.
        double size = g_pictureSize.load(std::memory_order_relaxed);
        double w = target.width * size, h = target.height * size;
        double screenW = std::min(w, h * 4 / 3), screenH = screenW * 3 / 4;
        double frameH = screenH * std::min(1.0, frame.height / 480.0);
        uint64_t wide = yuv ? 0 : (uint64_t)texture.width * frame.height, tall = (uint64_t)texture.height * 640;
        if (wide > tall) {
            double aspect = (double)texture.width / texture.height;
            screenW = std::min(w, h * aspect);
            screenH = frameH = screenW / aspect;
        }
        if (!yuv) {
            frontline::gx::SetDisplayShrinks(screenW < texture.width || frameH < texture.height);
        }
        [encoder setViewport:(MTLViewport){(target.width - screenW) / 2, (target.height - frameH) / 2, screenW, frameH,
                                           0, 1}];
        frontline::editor::SetPicture((target.width - screenW) / 2, (target.height - frameH) / 2, screenW, frameH);
        [encoder setRenderPipelineState:yuv ? g_yuv : g_rgb];
        [encoder setFragmentTexture:texture atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    }
    [encoder endEncoding];
}

// The display's picture of `frame`, at `width` x `height`, written to `path`
// as a PPM image.
void WritePicture(const frontline::DisplayedFrame& frame, MTLPixelFormat format,
                  uint32_t width, uint32_t height, id<MTLCommandBuffer> commands, const char* path) {
    MTLTextureDescriptor* desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                                                    width:width
                                                                                   height:height
                                                                                mipmapped:NO];
    desc.storageMode = MTLStorageModeShared;
    desc.usage = MTLTextureUsageRenderTarget;
    id<MTLTexture> target = [frontline::gx::Device() newTextureWithDescriptor:desc];
    Encode(commands, target, frame);
    frontline::editor::EncodeAgain(commands, target);
    [commands commit];
    [commands waitUntilCompleted];
    uint32_t w = (uint32_t)target.width, h = (uint32_t)target.height;
    uint8_t* bgra = static_cast<uint8_t*>(std::malloc((size_t)w * h * 4));
    [target getBytes:bgra bytesPerRow:w * 4 fromRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:0];
    if (FILE* f = std::fopen(path, "wb")) {
        std::fprintf(f, "P6\n%u %u\n255\n", w, h);
        for (size_t i = 0; i < (size_t)w * h; i++) {
            uint8_t rgb[3] = {bgra[i * 4 + 2], bgra[i * 4 + 1], bgra[i * 4]};
            std::fwrite(rgb, 1, 3, f);
        }
        std::fclose(f);
    }
    std::free(bgra);
}

// FRONTLINE_DISPLAY_DUMP=<folder>: what the window shows, as a PPM image every
// second (for checking the display without a screen capture).
void DumpCheck(const frontline::DisplayedFrame& frame, id<MTLTexture> drawable, double time) {
    static const char* folder = std::getenv("FRONTLINE_DISPLAY_DUMP");
    static uint32_t dumps;
    static double next;
    if (folder == nullptr || time < next) {
        return;
    }
    next = next == 0 ? time + 1 : next + 1;
    char path[1024];
    std::snprintf(path, sizeof(path), "%s/display%03u.ppm", folder, ++dumps);
    WritePicture(frame, drawable.pixelFormat, (uint32_t)drawable.width, (uint32_t)drawable.height,
                 [frontline::gx::Queue() commandBuffer], path);
}

// FRONTLINE_PERF=1: a line a second on how the display shows the game's
// frames: presents a second, and how many presents each frame got (2 at
// 120 Hz; 1 at 60 Hz, with a 2 now and then for the 59.94/60 beat).
struct DisplayPerf {
    bool on = std::getenv("FRONTLINE_PERF") != nullptr;
    double start, lastTime, maxGap;
    uint32_t presents, lastLatch, shownTimes;
    uint32_t shown[4];  // once, twice, three times, more
    std::atomic<uint64_t> gpu;  // nanoseconds, from completion handlers
} g_displayPerf;

void PerfPresent(const frontline::DisplayedFrame& frame, double time) {
    DisplayPerf& p = g_displayPerf;
    if (!p.on) {
        return;
    }
    if (p.start == 0) {
        p.start = time;
    }
    p.presents++;
    if (p.lastTime != 0) {
        p.maxGap = std::max(p.maxGap, time - p.lastTime);
    }
    p.lastTime = time;
    if (frame.latchRetrace != p.lastLatch) {
        if (p.shownTimes != 0) {
            p.shown[std::min(p.shownTimes, 4u) - 1]++;
        }
        p.lastLatch = frame.latchRetrace;
        p.shownTimes = 0;
    }
    p.shownTimes++;
    if (time - p.start >= 1.0) {
        const double n = std::max(p.presents, 1u);
        std::fprintf(stderr,
                     "[perf] display: %.1f presents/s (longest gap %.1f ms); frames shown once %u, twice %u, 3x %u, "
                     "more %u; gpu %.2f ms a present\n",
                     p.presents / (time - p.start), p.maxGap * 1e3, p.shown[0], p.shown[1], p.shown[2], p.shown[3],
                     p.gpu.exchange(0) / n * 1e-6);
        p.start = time;
        p.presents = 0;
        p.maxGap = 0;
        std::memset(p.shown, 0, sizeof(p.shown));
    }
}

// Draws the frame for `time` into `target`; presents `drawable` if there is one.
void Show(id<MTLTexture> target, id<CAMetalDrawable> drawable, double time) {
    MakePipelines(target.pixelFormat);
    frontline::DisplayedFrame frame = frontline::GetDisplayedFrame();
    id<MTLCommandBuffer> commands = [frontline::gx::Queue() commandBuffer];
    Encode(commands, target, frame);
    frontline::editor::Encode(commands, target, time);
    if (drawable != nil) {
        [commands presentDrawable:drawable];
    }
    if (g_displayPerf.on) {
        [commands addCompletedHandler:^(id<MTLCommandBuffer> done) {
            g_displayPerf.gpu.fetch_add((uint64_t)((done.GPUEndTime - done.GPUStartTime) * 1e9));
        }];
    }
    [commands commit];
    PerfPresent(frame, time);
    DumpCheck(frame, target, time);
    if (drawable == nil) {
        [commands waitUntilCompleted];  // offscreen: one frame at a time, as drawables would allow
    }
}

}  // namespace

id<MTLDevice> frontline::MetalDevice() { return gx::Device(); }

void frontline::SetPictureSize(float share) { g_pictureSize.store(std::clamp(share, 0.5f, 1.0f)); }

void frontline::Present(id<CAMetalDrawable> drawable, double time) {
    if (drawable != nil) {
        Show(drawable.texture, drawable, time);
    }
}

void frontline::StartOffscreenDisplay(double rate) {
    static double s_rate;
    s_rate = rate;
    pthread_t thread;
    pthread_create(
        &thread, nullptr,
        [](void*) -> void* {
            pthread_setname_np("frontline display");
            // FRONTLINE_OFFSCREEN_SIZE=<w>x<h>: the screen's size in pixels, to
            // measure what presenting to a big one costs (default 1280x960).
            unsigned width = 1280, height = 960;
            if (const char* size = std::getenv("FRONTLINE_OFFSCREEN_SIZE")) {
                std::sscanf(size, "%ux%u", &width, &height);
            }
            MTLTextureDescriptor* desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                            width:width
                                                                                           height:height
                                                                                        mipmapped:NO];
            desc.usage = MTLTextureUsageRenderTarget;
            desc.storageMode = MTLStorageModePrivate;
            id<MTLTexture> target = [gx::Device() newTextureWithDescriptor:desc];
            mach_timebase_info_data_t tb;
            mach_timebase_info(&tb);
            const uint64_t start = mach_absolute_time();
            for (uint64_t n = 1;; n++) {
                const uint64_t ns = (uint64_t)(n * 1e9 / s_rate);
                const uint64_t due = start + ns * tb.denom / tb.numer;
                mach_wait_until(due);
                @autoreleasepool {
                    Show(target, nil, (double)due * tb.numer / tb.denom * 1e-9);
                }
            }
            return nullptr;
        },
        nullptr);
    pthread_detach(thread);
}
