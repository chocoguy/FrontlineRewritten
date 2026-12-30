// The frame (frame.h).
//
// The picture is drawn into a texture of its own in one pass, as the game makes
// it, on the game thread. NativeShowFrame copies it into a texture kept for the
// frame buffer the game shows it as, which the video output (VI) displays.
// The pass only stops midway for an effect that reads what's drawn so far
// (effects.mm).
//
// The GPU never reads the game's memory: each draw's data is copied into the
// frame's own, and textures and meshes into Metal's. So the GPU can draw a
// frame while the game makes the next one (NativeFrameDone).

#include "frame.h"

#include <os/lock.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "frontline/hooks.h"
#include "frontline/platform.h"
#include "frontline/scene.h"
#include "ahead.h"
#include "commit.h"
#include "hdr.h"
#include "letters.h"
#include "mode.h"
#include "objects.h"
#include "os/os_internal.h"
#include "outputs.h"
#include "perf.h"
#include "picture.h"
#include "rays.h"
#include "replace.h"
#include "scene_gpu.h"
#include "shine.h"
#include "effect_sheets.h"
#include "sky.h"
#include "textures.h"
#include "types.h"
#include "water.h"
#include "world.h"

// What @autoreleasepool compiles to: the game's threads have no run loop to
// drain a pool, so FrameDone drains one a frame.
extern "C" void* objc_autoreleasePoolPush(void);
extern "C" void objc_autoreleasePoolPop(void* pool);
#undef BOOL

namespace frontline::render {

View g_view = {.viewport = {0, 0, 640, 448}, .scissor = {0, 0, 640, 448}};
Picture g_picture = {.scale = 1.0f, .samples = 1};

namespace {

constexpr NSUInteger kBufferSize = 32u << 20;
constexpr uint32_t kLines = 448;  // the console's, of which the picture has `scale` times as many

id<MTLDevice> g_device;
id<MTLCommandQueue> g_queue;
id<MTLDepthStencilState> g_depthStates[4];

// The run's settings the picture and pipelines were made for. A game that
// Exit Game stopped may start again with others (ForgetRenderSettings).
struct RunSettings {
    int width;
    float scale;
    int samples;
    bool fastSmoke, bicubic, ao, hdr;

    bool operator==(const RunSettings&) const = default;
};
RunSettings g_madeFor;

RunSettings CurrentRunSettings() {
    return {NativeRenderWidth(), RenderScale(), MsaaSamples(), FastSmoke(), BicubicTextures(), AmbientOcclusion(), Hdr()};
}

// The frames shown, by the addresses of the game's frame buffers (it uses two;
// a reboot may put them elsewhere).
struct Shown {
    uint32_t address;
    uint32_t frame;  // when
    id<MTLTexture> texture;
};
Shown g_shown[4];
os_unfair_lock g_shownLock = OS_UNFAIR_LOCK_INIT;
std::atomic<bool> g_displayShrinks;

// The frame's memory: buffers filled one after another, used again once the GPU
// is done with them.
NSMutableArray<id<MTLBuffer>>* g_freeBuffers;
os_unfair_lock g_bufferLock = OS_UNFAIR_LOCK_INIT;
NSMutableArray<id<MTLBuffer>>* g_frameBuffers;
id<MTLBuffer> g_buffer;
NSUInteger g_bufferUsed;

id<MTLCommandBuffer> g_lastCommitted;
id<MTLCommandBuffer> g_previousFrame;  // committed by the last FrameDone
uint32_t g_frames;
uint32_t g_frameSize[2] = {640, kLines};  // NativeSetFrameSize
bool g_shownSinceDraw;                    // so FrameDone ends the frame
Target g_target;                          // OpenTarget

// What the next pass does with the last one's color and depth.
bool g_clearColor = true, g_clearDepth = true;
uint8_t g_clearTo[3];

bool g_withoutHdr;  // FRONTLINE_HDR=alternate: this second is

// FRONTLINE_SYNC=1: FrameDone waits for the GPU to finish the frame, instead of
// letting it run while the game goes on.
bool g_sync;
// FRONTLINE_FRAME_HASH=1: a line per frame with a hash of it, "[framehash]
// <frame> <width>x<height> <hash>".
bool g_hash;

// Makes the device and starts compiling the shaders in the background: the app
// asks for it on the main thread when its window opens, so compiling overlaps
// the boot. (What's made of them waits for them: scene_gpu.mm.)
void InitDevice() {
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        g_device = MTLCreateSystemDefaultDevice();
#if TARGET_OS_OSX
        g_device.shouldMaximizeConcurrentCompilation = YES;
#endif
        g_queue = [g_device newCommandQueue];
        g_freeBuffers = [NSMutableArray array];
        PerfStart();
        g_sync = std::getenv("FRONTLINE_SYNC") != nullptr;
        g_hash = std::getenv("FRONTLINE_FRAME_HASH") != nullptr;
        CompileScene(g_device, g_queue);
        CompileSky(g_device);
        MakeSheets(g_device);
        CompileWaves(g_device);
        FindReplacements();
    });
}

// Made at the first draw: the app may want the device before it has set the
// run's settings.
void MakePicture() {
    Picture& p = g_picture;
    if (p.made) {
        return;
    }
    InitDevice();
    p.made = true;
    g_madeFor = CurrentRunSettings();
    p.scale = RenderScale();
    p.width = (uint32_t)std::lround(NativeRenderWidth() * p.scale);
    p.height = (uint32_t)std::lround(kLines * p.scale);
    p.samples = (uint32_t)MsaaSamples();
    if (p.samples > 1 && ![g_device supportsTextureSampleCount:p.samples]) {
        p.samples = 1;
    }
    MTLTextureDescriptor* desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:PictureFormat()
                                                                                    width:p.width
                                                                                   height:p.height
                                                                                mipmapped:NO];
    desc.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    desc.storageMode = MTLStorageModePrivate;
    p.color = [g_device newTextureWithDescriptor:desc];
    if (p.samples > 1) {
        desc.textureType = MTLTextureType2DMultisample;
        desc.sampleCount = p.samples;
        desc.usage = MTLTextureUsageRenderTarget;
        p.msaa = [g_device newTextureWithDescriptor:desc];
    }
    // (The effects read the depth.)
    desc.pixelFormat = MTLPixelFormatDepth32Float;
    desc.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    p.depth = [g_device newTextureWithDescriptor:desc];
    SetUpEffects();
    PlanScene();
}

// Ends the pass. `unused`: the next one clears the depth and, with
// `colorUnused`, the color, so this one needn't store them. (The color is
// always resolved, for the copy; only MSAA's samples can go.)
void End(bool depthUnused, bool colorUnused) {
    if (g_picture.encoder == nil) {
        return;
    }
    [g_picture.encoder setDepthStoreAction:depthUnused ? MTLStoreActionDontCare : MTLStoreActionStore];
    if (g_picture.msaa != nil) {
        [g_picture.encoder setColorStoreAction:colorUnused ? MTLStoreActionMultisampleResolve
                                                           : MTLStoreActionStoreAndMultisampleResolve
                                       atIndex:0];
    }
    [g_picture.encoder endEncoding];
    g_picture.encoder = nil;
}

void Commit() {
    ResolveParticles(false);
    if (ResultsWait()) {
        BeginPass();
    }
    EndPass();
    EndOutputPasses();
    if (g_picture.commands == nil) {
        return;
    }
    NSArray<id<MTLBuffer>>* used = g_frameBuffers;
    void (^counted)(void) = nil;
    if (g_perf.on) {
        counted = VisibilityDone();
    }
    [g_picture.commands addCompletedHandler:^(id<MTLCommandBuffer> done) {
        if (done.error != nil) {
            std::fprintf(stderr, "frontline: a frame: %s\n", done.error.localizedDescription.UTF8String);
        }
        os_unfair_lock_lock(&g_bufferLock);
        [g_freeBuffers addObjectsFromArray:used];
        os_unfair_lock_unlock(&g_bufferLock);
        if (counted != nil) {
            PerfGpu(done.GPUStartTime, done.GPUEndTime);
            counted();
        }
    }];
    EndShine();
    RayMemorySettled();
    CommitWork(g_picture.commands);
    g_lastCommitted = g_picture.commands;
    g_picture.commands = nil;
    g_frameBuffers = nil;
    g_buffer = nil;
}

// Waits for the GPU to finish `commands`, delivering the game's interrupts
// meanwhile. When the GPU is over its budget this wait is most of a frame,
// and the sound's frame interrupts come every 5 ms: each wakes the game's
// mixer thread (SNDDRV_audiocallback), which mixes the next 5 ms. Held back
// until the wait ended they came three or four at once, the mixer ran once
// for them all, and its last block played over and over: distorted sound
// whenever the frame rate dropped.
void WaitDelivering(id<MTLCommandBuffer> commands) {
    while (commands.status < MTLCommandBufferStatusCompleted) {
        usleep(500);
        os::SafePoint();
    }
}

// The texture for the frame buffer at `address`.
id<MTLTexture> TextureFor(uint32_t address, uint32_t width, uint32_t height) {
    os_unfair_lock_lock(&g_shownLock);
    Shown* at = &g_shown[0];
    for (Shown& s : g_shown) {
        if (s.address == address) {
            at = &s;
            break;
        }
        if (s.frame < at->frame) {
            at = &s;
        }
    }
    if (at->texture == nil || at->texture.width != width || at->texture.height != height) {
        // Above the original resolution it has mipmaps, made while the display
        // shows it smaller than it is, so it still looks smooth (display.mm).
        MTLTextureDescriptor* desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:PictureFormat()
                                                                                        width:width
                                                                                       height:height
                                                                                    mipmapped:g_picture.scale > 1.0f];
        desc.usage = MTLTextureUsageShaderRead | (NeedsFinish() ? MTLTextureUsageRenderTarget : 0);
        desc.storageMode = MTLStorageModePrivate;
        at->texture = [g_device newTextureWithDescriptor:desc];
    }
    at->address = address;
    at->frame = g_frames + 1;
    id<MTLTexture> texture = at->texture;
    os_unfair_lock_unlock(&g_shownLock);
    return texture;
}

void HashFrame(id<MTLBlitCommandEncoder> blit, id<MTLTexture> texture) {
    const NSUInteger w = texture.width, h = texture.height, bytes = FloatPicture() ? 8 : 4;
    id<MTLBuffer> pixels = [g_device newBufferWithLength:w * h * bytes options:MTLResourceStorageModeShared];
    [blit copyFromTexture:texture
                     sourceSlice:0
                     sourceLevel:0
                    sourceOrigin:MTLOriginMake(0, 0, 0)
                      sourceSize:MTLSizeMake(w, h, 1)
                        toBuffer:pixels
               destinationOffset:0
          destinationBytesPerRow:w * bytes
        destinationBytesPerImage:w * h * bytes];
    const uint32_t frame = g_frames;
    [g_picture.commands addCompletedHandler:^(id<MTLCommandBuffer>) {
        const uint64_t* words = static_cast<const uint64_t*>(pixels.contents);
        uint64_t hash = 0xcbf29ce484222325ull;
        for (NSUInteger i = 0; i < w * h * bytes / 8; i++) {
            hash = (hash ^ words[i]) * 0x100000001b3ull;
        }
        std::fprintf(stderr, "[framehash] %u %lux%lu %016llx\n", frame, (unsigned long)w, (unsigned long)h, hash);
    }];
}

void ShowFrame(uint32_t address, const uint8_t* clearColor) {
    MakePicture();
    ResolveParticles(false);
    StartCommands();  // (a movie, or split screen, has handed over all it drew by now)
    if (g_clearDepth || !Wants().layer || GradePending() || ResultsWait()) {
        BeginPass();  // so a frame with nothing drawn still clears
        GradePicture();
    }
    End(!Wants().motion, clearColor != nullptr);
    MakeOutputs(clearColor != nullptr);
    g_shownSinceDraw = true;
    const uint32_t width = std::min((uint32_t)std::lround(g_frameSize[0] * g_picture.scale), g_picture.width);
    const uint32_t height = std::min((uint32_t)std::lround(g_frameSize[1] * g_picture.scale), g_picture.height);
    id<MTLTexture> target = TextureFor(address, width, height);
    if (NeedsFinish()) {
        FinishFrame(target);
    }
    id<MTLBlitCommandEncoder> blit = [g_picture.commands blitCommandEncoder];
    if (!NeedsFinish()) {
        [blit copyFromTexture:g_picture.color
                  sourceSlice:0
                  sourceLevel:0
                 sourceOrigin:MTLOriginMake(0, 0, 0)
                   sourceSize:MTLSizeMake(width, height, 1)
                    toTexture:target
             destinationSlice:0
             destinationLevel:0
            destinationOrigin:MTLOriginMake(0, 0, 0)];
    }
    if (target.mipmapLevelCount > 1 && g_displayShrinks.load(std::memory_order_relaxed)) {
        [blit generateMipmapsForTexture:target];
    }
    if (g_hash) {
        HashFrame(blit, target);
    }
    [blit endEncoding];
    g_clearDepth = true;
    g_clearColor = clearColor != nullptr;
    if (clearColor != nullptr) {
        std::memcpy(g_clearTo, clearColor, 3);
    }
    Commit();
}

// The picture is made anew at the next draw, with what's made for its size and format.
// (The GPU must be done with it.)
void ForgetPicture() {
    g_picture = {.scale = 1.0f, .samples = 1};
    g_clearColor = g_clearDepth = true;
    ForgetEffects();
    ForgetOutputs();
    os_unfair_lock_lock(&g_shownLock);
    for (Shown& s : g_shown) {
        s = {};
    }
    os_unfair_lock_unlock(&g_shownLock);
}

// Only submits the frame's work: the GPU doesn't read the game's memory, so the
// game can go on to the next frame while it draws. Waiting for the frame before
// keeps at most two in flight.
void FrameDone() {
    const uint64_t start = g_perf.on ? NowNanos() : 0;
    // Metal hands back command buffers, encoders and pass descriptors
    // autoreleased. Without a pool, a game thread would keep every one (and
    // the buffers they reference) until it ended, which with the game
    // rebooting in place is never.
    static thread_local void* pool;
    if (pool != nullptr) {
        objc_autoreleasePoolPop(pool);
    }
    pool = objc_autoreleasePoolPush();
    g_frames++;
    Commit();
    if (g_shownSinceDraw) {
        FrameEnded();
    }
    TakeWaterPreview();
    UpdateShine();
    if (g_sync && g_lastCommitted != nil) {
        WaitDelivering(g_lastCommitted);
    } else if (g_previousFrame != nil) {
        WaitDelivering(g_previousFrame);
    }
    g_previousFrame = g_lastCommitted;
    if (g_perf.on &&
        PerfFrame(start, NowNanos() - start, (double)g_picture.width * g_picture.height, g_picture.samples)) {
        SecondPassed();
        RaysSecond();
        if (HdrShown() == kHdrAlternate) {
            if (g_lastCommitted != nil) {
                WaitDelivering(g_lastCommitted);
            }
            g_withoutHdr = !g_withoutHdr;
            ForgetPicture();
            std::fprintf(stderr, "[hdr] frame %u: %s\n", g_frames, g_withoutHdr ? "without" : "with");
        }
    }
}

}  // namespace

void StartCommands() {
    MakePicture();
    if (g_picture.commands == nil) {
        g_picture.commands = [g_queue commandBuffer];
        g_frameBuffers = [NSMutableArray array];
        g_buffer = nil;
    }
}

void BeginPass() {
    Picture& p = g_picture;
    g_target = Target::kPicture;
    if (p.encoder != nil) {
        return;
    }
    StartCommands();
    EndOutputPasses();
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    auto* color = pass.colorAttachments[0];
    if (p.msaa != nil) {
        color.texture = p.msaa;
        color.resolveTexture = p.color;
        color.storeAction = MTLStoreActionUnknown;  // End decides
    } else {
        color.texture = p.color;
        color.storeAction = MTLStoreActionStore;
    }
    color.loadAction = g_clearColor ? MTLLoadActionClear : MTLLoadActionLoad;
    color.clearColor = MTLClearColorMake(g_clearTo[0] / 255.0, g_clearTo[1] / 255.0, g_clearTo[2] / 255.0, 1.0);
    pass.depthAttachment.texture = p.depth;
    pass.depthAttachment.storeAction = MTLStoreActionUnknown;
    pass.depthAttachment.loadAction = g_clearDepth ? MTLLoadActionClear : MTLLoadActionLoad;
    pass.depthAttachment.clearDepth = 1.0;
    const bool fresh = g_clearDepth, kept = !g_clearColor;  // the frame's first pass, over the last's picture
    g_clearColor = g_clearDepth = false;
    if (g_perf.on) {
        pass.visibilityResultBuffer = VisibilityBuffer();
    }
    p.encoder = [p.commands renderCommandEncoderWithDescriptor:pass];
    [p.encoder setFrontFacingWinding:MTLWindingClockwise];
    if (fresh && kept) {
        PutLastLayer(p.encoder);
    }
    PassBegan();
}

void EndPass() { End(false, false); }

id<MTLDevice> Device() {
    InitDevice();
    return g_device;
}

id<MTLCommandQueue> Queue() {
    InitDevice();
    return g_queue;
}

id<MTLRenderCommandEncoder> OpenPicture(For for_) {
    MakePicture();
    if (InOtherView()) {
        g_target = Target::kSun;
        return OpenOtherView();
    }
    ResolveParticles(for_ == For::kWeapon);
    g_shownSinceDraw = false;
    if (for_ == For::kScreen && Wants().layer) {
        if (g_target != Target::kLayer || !OutputPassOpen()) {
            BeginPass();  // (a frame of nothing else has one too, for its clears)
            GradePicture();
        }
        g_target = Target::kLayer;
        return OpenLayer();
    }
    BeginPass();
    if (for_ == For::kScreen) {
        GradePicture();
    } else {
        Drew3D();
    }
    return g_picture.encoder;
}

Target OpenTarget() { return g_target; }

// (The views and checks of outputs.h are for the picture as it's shown without.)
bool FloatPicture() { return Hdr() && !g_withoutHdr && Wants().show == Show::kPicture && Wants().check == 0 && !Wants().layerCheck; }
MTLPixelFormat PictureFormat() { return FloatPicture() ? MTLPixelFormatRGBA16Float : MTLPixelFormatRGBA8Unorm; }

id<MTLBuffer> Upload(const void* data, uint32_t bytes, uint32_t* offset) {
    const NSUInteger size = (bytes + 255) & ~NSUInteger(255);
    if (g_buffer == nil || g_bufferUsed + size > kBufferSize) {
        if (size > kBufferSize) {
            return nil;
        }
        os_unfair_lock_lock(&g_bufferLock);
        g_buffer = g_freeBuffers.lastObject;
        if (g_buffer != nil) {
            [g_freeBuffers removeLastObject];
        }
        os_unfair_lock_unlock(&g_bufferLock);
        if (g_buffer == nil) {
            g_buffer = [g_device newBufferWithLength:kBufferSize options:MTLResourceStorageModeShared];
            RayMemory(g_buffer);  // (never let go: it's used again)
        }
        [g_frameBuffers addObject:g_buffer];
        g_bufferUsed = 0;
    }
    *offset = (uint32_t)g_bufferUsed;
    if (data != nullptr) {
        std::memcpy(static_cast<uint8_t*>(g_buffer.contents) + g_bufferUsed, data, bytes);
    }
    g_bufferUsed += size;
    return g_buffer;
}

uint32_t Samples() { return g_picture.samples; }
uint32_t FrameNumber() { return g_frames; }

bool ViewRect(MTLViewport* viewport, MTLScissorRect* scissor) {
    MakePicture();
    if (InOtherView()) {
        *viewport = {0, 0, (double)kSunSize, (double)kSunSize, 0, 1};
        *scissor = {0, 0, kSunSize, kSunSize};
        return true;
    }
    const Picture& p = g_picture;
    const float* v = g_view.viewport;
    const uint32_t* s = g_view.scissor;
    const double k = p.scale;
    *viewport = {v[0] * k, v[1] * k, v[2] * k, v[3] * k, 0.0, 1.0};
    // Every pixel the console's rectangle touches.
    const uint32_t x0 = (uint32_t)std::floor(s[0] * k), y0 = (uint32_t)std::floor(s[1] * k);
    const uint32_t x1 = std::min((uint32_t)std::ceil((s[0] + s[2]) * k), p.width);
    const uint32_t y1 = std::min((uint32_t)std::ceil((s[1] + s[3]) * k), p.height);
    if (x1 <= x0 || y1 <= y0) {
        return false;
    }
    *scissor = {x0, y0, x1 - x0, y1 - y0};
    return true;
}

id<MTLDepthStencilState> DepthState(bool test, bool write) {
    id<MTLDepthStencilState> __strong& state = g_depthStates[(test ? 1 : 0) | (write ? 2 : 0)];
    if (state == nil) {
        MTLDepthStencilDescriptor* desc = [MTLDepthStencilDescriptor new];
        desc.depthCompareFunction = test ? MTLCompareFunctionLessEqual : MTLCompareFunctionAlways;
        desc.depthWriteEnabled = write;
        state = [g_device newDepthStencilStateWithDescriptor:desc];
    }
    return state;
}

MTLRenderPipelineDescriptor* PipelineFor(Blend blend, Target target) {
    MTLRenderPipelineDescriptor* desc = [MTLRenderPipelineDescriptor new];
    auto* att = desc.colorAttachments[0];
    desc.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
    att.blendingEnabled = blend != Blend::kReplace && blend != Blend::kTested;
    switch (blend) {
    case Blend::kSubtract:  // what's there, less its color
        att.sourceRGBBlendFactor = att.destinationRGBBlendFactor = MTLBlendFactorOne;
        att.rgbBlendOperation = MTLBlendOperationReverseSubtract;
        break;
    case Blend::kGlow:
        att.sourceRGBBlendFactor = MTLBlendFactorOne;
        att.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        break;
    case Blend::kDarken:
        att.sourceRGBBlendFactor = MTLBlendFactorZero;
        att.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        break;
    default:
        att.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
        att.destinationRGBBlendFactor = blend == Blend::kAdd ? MTLBlendFactorOne : MTLBlendFactorOneMinusSourceAlpha;
        break;
    }
    switch (target) {
    case Target::kSun:
        att.blendingEnabled = NO;
        return desc;  // (it has no color)
    case Target::kMotion:
        att.blendingEnabled = NO;
        att.pixelFormat = MTLPixelFormatRG16Float;
        if (Wants().ids) {
            desc.colorAttachments[1].pixelFormat = MTLPixelFormatR32Uint;
        }
        return desc;
    case Target::kWater:
    case Target::kShine:
        att.blendingEnabled = NO;
        att.pixelFormat = MTLPixelFormatRGBA16Float;
        desc.colorAttachments[1].pixelFormat = target == Target::kWater ? MTLPixelFormatR32Float : MTLPixelFormatRG32Float;
        return desc;
    case Target::kLayer:
        // Its colors are times what they cover, which its alpha adds up.
        att.pixelFormat = MTLPixelFormatRGBA8Unorm;
        att.sourceAlphaBlendFactor = MTLBlendFactorOne;
        att.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        desc.depthAttachmentPixelFormat = MTLPixelFormatInvalid;
        desc.rasterSampleCount = g_picture.samples;
        return desc;
    case Target::kParticles:
        // The buffer's color is what the particles add to what's behind them
        // and its alpha how much of that still shows. So blending colors as
        // into the picture, while scaling the alpha by what a draw lets
        // through, gives what laid over the picture is the same.
        att.pixelFormat = MTLPixelFormatRGBA16Float;
        att.sourceAlphaBlendFactor = MTLBlendFactorZero;
        att.destinationAlphaBlendFactor =
            blend == Blend::kAlpha || blend == Blend::kGlow ? MTLBlendFactorOneMinusSourceAlpha : MTLBlendFactorOne;
        if (blend == Blend::kAdd && FloatPicture()) {
            att.blendingEnabled = NO;
        }
        return desc;
    case Target::kPicture: break;
    }
    if ((blend == Blend::kSubtract || blend == Blend::kAdd) && FloatPicture()) {
        att.blendingEnabled = NO;
    }
    att.pixelFormat = PictureFormat();
    att.writeMask = MTLColorWriteMaskRed | MTLColorWriteMaskGreen | MTLColorWriteMaskBlue;  // (it has no alpha)
    desc.rasterSampleCount = g_picture.samples;
    desc.alphaToCoverageEnabled = blend == Blend::kTested && g_picture.samples > 1;
    return desc;
}

void SetDisplayShrinks(bool shrinks) { g_displayShrinks.store(shrinks, std::memory_order_relaxed); }

id<MTLTexture> FrameTexture(uint32_t address) {
    id<MTLTexture> texture = nil;
    os_unfair_lock_lock(&g_shownLock);
    for (const Shown& s : g_shown) {
        if (s.address == address && address != 0) {
            texture = s.texture;
        }
    }
    os_unfair_lock_unlock(&g_shownLock);
    return texture;
}

}  // namespace frontline::render

using namespace frontline::render;

void frontline::os::RendererRewinds() { KeepReplacedMeshes(); }

void frontline::os::RendererRewound() {
    CheckTextures();
    ForgetLastFrame();
    RaysRewound();
}

// Rebooting (os/reboot.cpp): the textures and meshes go, since the next run's
// are elsewhere and would only add to them. The pipelines, which take longest
// to make, stay; so do the frames shown.
void frontline::os::ResetRenderer() {
    if (g_device == nil) {
        return;
    }
    Commit();
    if (g_lastCommitted != nil) {
        [g_lastCommitted waitUntilCompleted];
    }
    g_previousFrame = nil;
    ResetEffects();
    ResetOutputs();
    ResetSky();
    ResetWater();
    ResetTextures();
    ResetLetters();
    ResetWorld();
    ResetObjects();
    ResetRays();
    g_view = {.viewport = {0, 0, 640, 448}, .scissor = {0, 0, 640, 448}};
}

void frontline::render::PlanForLevel() {
    MakePicture();
    PlanScene();
}

// Exit Game, before the stopped game starts again (no game thread runs, and
// ResetRenderer waited for the GPU): if the run's settings changed, everything
// made for the old ones goes, to be made again at the next draw.
void frontline::os::ForgetRenderSettings() {
    if (!g_picture.made || CurrentRunSettings() == g_madeFor) {
        return;
    }
    ForgetPicture();
}

extern "C" void NativeSetViewport(float left, float top, float width, float height) {
    float* v = g_view.viewport;
    v[0] = left, v[1] = top, v[2] = width, v[3] = height;
}

extern "C" void NativeSetScissor(unsigned left, unsigned top, unsigned width, unsigned height) {
    uint32_t* s = g_view.scissor;
    s[0] = left, s[1] = top, s[2] = width, s[3] = height;
}

extern "C" void NativeSetProjection(const float m[4][4], int orthographic) {
    const int shift = orthographic != 0 ? 3 : 2;  // (the column of x's and y's second terms)
    const float terms[7] = {orthographic != 0 ? 1.0f : 0.0f, m[0][0],  m[0][shift], m[1][1], m[1][shift],
                            m[2][2],                         m[2][3]};
    std::memcpy(g_view.projection, terms, sizeof(terms));
}

extern "C" void NativeGetProjection(float terms[7]) {
    std::memcpy(terms, g_view.projection, sizeof(g_view.projection));
}

extern "C" void NativeRestoreProjection(const float terms[7]) {
    std::memcpy(g_view.projection, terms, sizeof(g_view.projection));
}

// The console fogs by a pixel's depth on the screen, not its distance: the fog
// is A / (B - z) - C, whose terms go into registers (A and C with 11 mantissa
// bits, B as a 24-bit mantissa and a shift). That is the distance only for
// draws made with the projection the near and far planes describe; 2D drawn
// near the front stays clear, or nearly, although the game leaves fog on.
extern "C" void NativeSetFog(int type, float start, float end, float nearZ, float farZ, const unsigned char color[3]) {
    if (frontline::Mode1999()) {  // it's a little nearer
        start *= 0.9f;
        end *= 0.9f;
    }
    float a = 0.0f, b = 0.5f, c = 0.0f;
    if (farZ != nearZ && end != start) {
        a = (farZ * nearZ) / ((farZ - nearZ) * (end - start));
        b = farZ / (farZ - nearZ);
        c = start / (end - start);
    }
    int exponent = 0;
    while (b > 1.0f) {
        b /= 2;
        exponent++;
    }
    while (b > 0 && b < 0.5f) {
        b *= 2;
        exponent--;
    }
    auto truncate = [](float v) {
        uint32_t bits;
        std::memcpy(&bits, &v, 4);
        bits &= 0xFFFFF000u;
        std::memcpy(&v, &bits, 4);
        return v;
    };
    View& v = g_view;
    v.fogType = (uint32_t)type;
    v.far = farZ;
    v.fog[0] = truncate(std::ldexp(a, -(exponent + 1)));
    v.fog[1] = (float)(uint32_t)(8.388638e6f * b);
    v.fog[2] = truncate(c);
    v.fog[3] = (float)((exponent + 1) & 0x1F);
    for (int i = 0; i < 3; i++) {
        v.fogColor[i] = color[i] / 255.0f;
    }
}

extern "C" void NativeSetFrameSize(unsigned width, unsigned height) {
    g_frameSize[0] = width;
    g_frameSize[1] = height;
}

extern "C" void NativeShowFrame(void* address, const unsigned char* clearColor) {
    frontline::os::SafePoint();
    ShowFrame(PTR_TO_ADDR(address), clearColor);
}

extern "C" void NativeFrameDone(void) {
    frontline::os::SafePoint();
    FrameDone();
}

static bool ReadDisplayedFrameInPool(uint8_t* rgba, uint32_t* width, uint32_t* height) {
    id<MTLTexture> texture = FrameTexture(frontline::GetDisplayedFrame().xfb);
    if (texture == nil) {
        return false;
    }
    const NSUInteger w = texture.width, h = texture.height;
    *width = (uint32_t)w;
    *height = (uint32_t)h;
    if (rgba != nullptr) {
        // The frame's texture is the GPU's alone: copy it out. On the same
        // queue, this runs after the frame was drawn.
        id<MTLBuffer> pixels = [Device() newBufferWithLength:w * h * 4 options:MTLResourceStorageModeShared];
        id<MTLCommandBuffer> commands = [Queue() commandBuffer];
        if (texture.pixelFormat != MTLPixelFormatRGBA8Unorm) {
            MTLTextureDescriptor* desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                            width:w
                                                                                           height:h
                                                                                        mipmapped:NO];
            desc.usage = MTLTextureUsageRenderTarget;
            desc.storageMode = MTLStorageModePrivate;
            id<MTLTexture> plain = [Device() newTextureWithDescriptor:desc];
            DrawWithoutHdr(commands, texture, plain);
            texture = plain;
        }
        id<MTLBlitCommandEncoder> blit = [commands blitCommandEncoder];
        [blit copyFromTexture:texture
                         sourceSlice:0
                         sourceLevel:0
                        sourceOrigin:MTLOriginMake(0, 0, 0)
                          sourceSize:MTLSizeMake(w, h, 1)
                            toBuffer:pixels
                   destinationOffset:0
              destinationBytesPerRow:w * 4
            destinationBytesPerImage:w * h * 4];
        [blit endEncoding];
        CommitWork(commands);
        [commands waitUntilCompleted];
        std::memcpy(rgba, pixels.contents, w * h * 4);
    }
    return true;
}

bool frontline::ReadDisplayedFrame(uint8_t* rgba, uint32_t* width, uint32_t* height) {
    // The callers' threads have no pool of their own: each command buffer
    // would keep its pixel buffer.
    @autoreleasepool {
        return ReadDisplayedFrameInPool(rgba, width, height);
    }
}

extern "C" int NativeReadFrame(unsigned char* rgba, int* width, int* height) {
    frontline::os::SafePoint();
    uint32_t w = 0, h = 0;
    const bool read = frontline::ReadDisplayedFrame(rgba, &w, &h);
    *width = (int)w;
    *height = (int)h;
    return read;
}
