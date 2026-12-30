// The video output on screen: what the TV would show.
//
// The displayed frame buffer (VI) stands for a frame the renderer finished, kept
// as a texture (frame.h).

#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>

#include <mach/mach_time.h>
#include <os/lock.h>
#include <pthread.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "editor/editor.h"
#include "frontline/display.h"
#include "frontline/platform.h"
#include "render/commit.h"
#include "render/frame.h"
#include "render/hdr.h"
#undef BOOL

namespace {

const char kDisplayShaders[] = R"msl(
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

// 1999 mode's frame: its pixels as squares, all as large. Where one ends within one of the
// screen's pixels, that has some of both.
fragment float4 display_pixels(Out in [[stage_in]], texture2d<float> frame [[texture(0)]]) {
    constexpr sampler s(filter::linear, address::clamp_to_edge);
    const float2 size = float2(frame.get_width(), frame.get_height()), at = in.uv * size;
    const float2 step = min(fwidth(at), 1.0), off = fract(at) - 0.5, inside = 0.5 - 0.5 * step;
    const float2 across = (off - clamp(off, -inside, inside)) / step + 0.5;
    return float4(frame.sample(s, (floor(at) + across) / size).rgb, 1.0);
}

// The same for a frame in float color, fitted to what the screen can show (hdr.h).
fragment float4 display_hdr(Out in [[stage_in]], texture2d<float> frame [[texture(0)]],
                            constant HdrUniforms& u [[buffer(0)]]) {
    constexpr sampler s(filter::linear, mip_filter::linear, address::clamp_to_edge);
    return float4(HdrShown(frame.sample(s, in.uv).rgb, in.uv, u), 1.0);
}
)msl";

// SetPictureSize's share of the drawable the picture fits in.
std::atomic<float> g_pictureSize{1};
std::atomic<float> g_headroom{1};

// The pipeline that shows a frame in a target: plain, or in float color, into 8 bits
// or HDR, or 1999 mode's. (The game's threads show frames too: DrawWithoutHdr.)
id<MTLRenderPipelineState> PipelineFor(MTLPixelFormat target, bool hdr) {
    struct Made {
        MTLPixelFormat target;
        bool hdr, pixels;
        id<MTLRenderPipelineState> state;
    };
    static os_unfair_lock lock = OS_UNFAIR_LOCK_INIT;
    static id<MTLLibrary> library;
    static std::vector<Made> made;
    const bool pixels = frontline::Mode1999();
    os_unfair_lock_lock(&lock);
    for (const Made& m : made) {
        if (m.target == target && m.hdr == hdr && m.pixels == pixels) {
            id<MTLRenderPipelineState> state = m.state;
            os_unfair_lock_unlock(&lock);
            return state;
        }
    }
    id<MTLDevice> device = frontline::render::Device();
    NSError* error = nil;
    if (library == nil) {
        library = [device newLibraryWithSource:[NSString stringWithFormat:@"%s%s%s", frontline::render::kHdrShaderSource,
                                                                          frontline::render::kHdrDisplaySource, kDisplayShaders]
                                       options:nil
                                         error:&error];
    }
    if (library == nil) {
        std::fprintf(stderr, "frontline: display shaders: %s\n", error.localizedDescription.UTF8String);
        std::abort();
    }
    MTLRenderPipelineDescriptor* desc = [MTLRenderPipelineDescriptor new];
    desc.vertexFunction = [library newFunctionWithName:@"display_vertex"];
    desc.colorAttachments[0].pixelFormat = target;
    desc.fragmentFunction = [library newFunctionWithName:hdr ? @"display_hdr" : pixels ? @"display_pixels" : @"display_rgb"];
    id<MTLRenderPipelineState> state = [device newRenderPipelineStateWithDescriptor:desc error:&error];
    if (state == nil) {
        std::fprintf(stderr, "frontline: display pipelines: %s\n", error.localizedDescription.UTF8String);
        std::abort();
    }
    made.push_back({target, hdr, pixels, state});
    os_unfair_lock_unlock(&lock);
    return state;
}

// Draws a frame over the encoder's viewport. `headroom`: hdr.h.
void DrawFrame(id<MTLRenderCommandEncoder> encoder, id<MTLTexture> frame, MTLPixelFormat target, float headroom, bool plain) {
    const bool hdr = frame.pixelFormat == MTLPixelFormatRGBA16Float;
    [encoder setRenderPipelineState:PipelineFor(target, hdr)];
    [encoder setFragmentTexture:frame atIndex:0];
    if (hdr) {
        const frontline::render::HdrUniforms u = {headroom, plain ? frontline::render::kHdrAll : frontline::render::HdrShown(),
                                                  !plain && frontline::render::HdrCard() ? 1u : 0u,
                                                  (float)frame.width / (float)frame.height};
        [encoder setFragmentBytes:&u length:sizeof(u) atIndex:0];
    }
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
}

id<MTLRenderCommandEncoder> PassInto(id<MTLCommandBuffer> commands, id<MTLTexture> target) {
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = target;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1);
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    return [commands renderCommandEncoderWithDescriptor:pass];
}

// The screen's headroom, for a target that can go past white.
float HeadroomFor(MTLPixelFormat target) {
    static const float set = [] {
        const char* times = std::getenv("FRONTLINE_HDR_HEADROOM");
        return times != nullptr ? std::max((float)std::atof(times), 1.0f) : 0.0f;
    }();
    if (target != MTLPixelFormatRGBA16Float) {
        return 1.0f;
    }
    return set > 0.0f ? set : std::max(g_headroom.load(std::memory_order_relaxed), 1.0f);
}

void Encode(id<MTLCommandBuffer> commands, id<MTLTexture> target, const frontline::DisplayedFrame& frame, float headroom) {
    id<MTLRenderCommandEncoder> encoder = PassInto(commands, target);

    frontline::editor::SetPicture(0, 0, 0, 0);
    id<MTLTexture> texture = frontline::render::FrameTexture(frame.xfb);
    if (texture != nil && !frame.black && frame.width != 0 && frame.height != 0) {
        // The screen: 4:3, with the frame's lines on its 480 (the console's
        // overscan bands above and below the 448 it draws). A widescreen
        // level's frame is wider than 640 of the console's pixels and is the
        // whole screen: its lines fill the height, no bands. It fits in the
        // picture size's share of the target, centered.
        double size = g_pictureSize.load(std::memory_order_relaxed);
        double w = target.width * size, h = target.height * size;
        double screenW = std::min(w, h * 4 / 3), screenH = screenW * 3 / 4;
        double frameH = screenH * std::min(1.0, frame.height / 480.0);
        uint64_t wide = (uint64_t)texture.width * frame.height, tall = (uint64_t)texture.height * 640;
        if (wide > tall) {
            double aspect = (double)texture.width / texture.height;
            screenW = std::min(w, h * aspect);
            screenH = frameH = screenW / aspect;
        }
        frontline::render::SetDisplayShrinks(screenW < texture.width || frameH < texture.height);
        [encoder setViewport:(MTLViewport){(target.width - screenW) / 2, (target.height - frameH) / 2, screenW, frameH,
                                           0, 1}];
        frontline::editor::SetPicture((target.width - screenW) / 2, (target.height - frameH) / 2, screenW, frameH);
        DrawFrame(encoder, texture, target.pixelFormat, headroom, false);
    }
    [encoder endEncoding];
}

// The display's picture of `frame`: red, green and blue, 1 for white. In the drawables'
// `format`, which what's drawn over it (the editor) was made for.
std::vector<float> PictureOf(const frontline::DisplayedFrame& frame, MTLPixelFormat format, uint32_t width, uint32_t height,
                             float headroom) {
    MTLTextureDescriptor* desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                                                    width:width
                                                                                   height:height
                                                                                mipmapped:NO];
    desc.storageMode = MTLStorageModeShared;
    desc.usage = MTLTextureUsageRenderTarget;
    id<MTLTexture> target = [frontline::render::Device() newTextureWithDescriptor:desc];
    id<MTLCommandBuffer> commands = [frontline::render::Queue() commandBuffer];
    Encode(commands, target, frame, headroom);
    frontline::editor::EncodeAgain(commands, target);
    frontline::render::CommitWork(commands);
    [commands waitUntilCompleted];
    const bool halves = format == MTLPixelFormatRGBA16Float;
    const size_t each = halves ? 8 : 4, pixels = (size_t)width * height;
    std::vector<uint8_t> bytes(pixels * each);
    [target getBytes:bytes.data() bytesPerRow:width * each fromRegion:MTLRegionMake2D(0, 0, width, height) mipmapLevel:0];
    std::vector<float> out(pixels * 3);
    const __fp16* half = reinterpret_cast<const __fp16*>(bytes.data());
    for (size_t i = 0; i < pixels; i++) {
        for (size_t c = 0; c < 3; c++) {
            out[i * 3 + c] = halves ? (float)half[i * 4 + c] : bytes[i * 4 + 2 - c] / 255.0f;
        }
    }
    return out;
}

// The display's picture of `frame`, at `width` x `height`, written to `path` and
// ".ppm". With HDR that's as a screen without shows it, and beside it goes a ".pfm", in
// the picture's gamma space, with what's over white.
void WritePicture(const frontline::DisplayedFrame& frame, MTLPixelFormat format, uint32_t width, uint32_t height,
                  const std::string& path) {
    std::vector<float> colors = PictureOf(frame, format, width, height, 1.0f);
    if (FILE* f = std::fopen((path + ".ppm").c_str(), "wb")) {
        std::vector<uint8_t> rgb(colors.size());
        for (size_t i = 0; i < rgb.size(); i++) {
            rgb[i] = (uint8_t)std::lround(std::clamp(colors[i], 0.0f, 1.0f) * 255.0f);
        }
        std::fprintf(f, "P6\n%u %u\n255\n", width, height);
        std::fwrite(rgb.data(), 1, rgb.size(), f);
        std::fclose(f);
    }
    if (format != MTLPixelFormatRGBA16Float) {
        return;
    }
    colors = PictureOf(frame, format, width, height, HeadroomFor(format));
    if (FILE* f = std::fopen((path + ".pfm").c_str(), "wb")) {
        std::fprintf(f, "PF\n%u %u\n-1.0\n", width, height);
        for (uint32_t y = height; y-- > 0;) {  // (from the bottom up)
            std::fwrite(&colors[(size_t)y * width * 3], 4, (size_t)width * 3, f);
        }
        std::fclose(f);
    }
}

// FRONTLINE_DISPLAY_DUMP=<folder>: what the window shows, as a PPM image every
// second (for checking the display without a screen capture); with HDR a PFM too.
// FRONTLINE_DISPLAY_DUMP_RATE=<n>: n a second, and _FROM=<seconds>: from then on.
void DumpCheck(const frontline::DisplayedFrame& frame, id<MTLTexture> drawable, double time) {
    static const char* folder = std::getenv("FRONTLINE_DISPLAY_DUMP");
    static uint32_t dumps;
    static double next, start;
    static const double every = [] {
        const char* rate = std::getenv("FRONTLINE_DISPLAY_DUMP_RATE");
        return rate != nullptr && std::atof(rate) > 0 ? 1 / std::atof(rate) : 1.0;
    }();
    static const double from = [] {
        const char* seconds = std::getenv("FRONTLINE_DISPLAY_DUMP_FROM");
        return seconds != nullptr ? std::atof(seconds) : 0.0;
    }();
    if (folder == nullptr || time < next) {
        return;
    }
    start = start == 0 ? time : start;
    if (time < start + from) {
        return;
    }
    next = next == 0 ? time + every : next + every;
    char path[1024];
    std::snprintf(path, sizeof(path), "%s/display%03u", folder, ++dumps);
    static const bool trace = std::getenv("FRONTLINE_EFFECTS_TRACE") != nullptr;
    if (trace) {
        std::fprintf(stderr, "[dump] display%03u.ppm\n", dumps);  // (to find a flash's pictures)
    }
    WritePicture(frame, drawable.pixelFormat, (uint32_t)drawable.width, (uint32_t)drawable.height, path);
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
    frontline::DisplayedFrame frame = frontline::GetDisplayedFrame();
    id<MTLCommandBuffer> commands = [frontline::render::Queue() commandBuffer];
    Encode(commands, target, frame, HeadroomFor(target.pixelFormat));
    frontline::editor::Encode(commands, target, time);
    if (drawable != nil) {
        [commands presentDrawable:drawable];
    }
    if (g_displayPerf.on) {
        [commands addCompletedHandler:^(id<MTLCommandBuffer> done) {
            g_displayPerf.gpu.fetch_add((uint64_t)((done.GPUEndTime - done.GPUStartTime) * 1e9));
        }];
    }
    if (!frontline::render::TryCommitWork(commands)) {
        return;  // in the background: nobody sees it
    }
    PerfPresent(frame, time);
    DumpCheck(frame, target, time);
    if (drawable == nil) {
        [commands waitUntilCompleted];  // offscreen: one frame at a time, as drawables would allow
    }
}

}  // namespace

id<MTLDevice> frontline::MetalDevice() { return render::Device(); }

void frontline::SetHeadroom(float times) { g_headroom.store(times, std::memory_order_relaxed); }

void frontline::render::DrawWithoutHdr(id<MTLCommandBuffer> commands, id<MTLTexture> frame, id<MTLTexture> to) {
    id<MTLRenderCommandEncoder> encoder = PassInto(commands, to);
    DrawFrame(encoder, frame, to.pixelFormat, 1.0f, true);
    [encoder endEncoding];
}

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
            const MTLPixelFormat format = Hdr() ? MTLPixelFormatRGBA16Float : MTLPixelFormatBGRA8Unorm;
            MTLTextureDescriptor* desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                                                            width:width
                                                                                           height:height
                                                                                        mipmapped:NO];
            desc.usage = MTLTextureUsageRenderTarget;
            desc.storageMode = MTLStorageModePrivate;
            id<MTLTexture> target = [render::Device() newTextureWithDescriptor:desc];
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
