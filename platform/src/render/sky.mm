// The sky, drawn by the GPU: see sky.h.

#include "sky.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "commit.h"
#include "flat.h"
#include "frontline/address.h"
#include "frontline/platform.h"
#include "frontline/scene.h"
#include "os/os_internal.h"
#include "perf.h"
#include "outputs.h"
#include "replace.h"
#include "scene_gpu.h"
#include "texture_decode.h"
#include "textures.h"
#include "tint.h"
#undef BOOL

namespace frontline::render {
namespace {

constexpr uint32_t kTile = 256;            // pixels a side
constexpr uint32_t kSteps = 64;            // along a ray to the clouds and through (a third of the most)
constexpr NSUInteger kShapeSize = 128, kDetailSize = 32;  // the noise's

id<MTLCommandQueue> g_queue;  // its own, so frames don't wait behind it
id<MTLComputePipelineState> g_noise, g_tile, g_unroll, g_unrollDisc;
dispatch_group_t g_compile;

// A sky being drawn, or drawn.
struct Job {
    uint64_t key;  // what it's of
    std::string stage;
    SkyUniforms uniforms;
    NSArray<id<MTLTexture>>* faces;  // the disc's
    uint32_t size;
    bool draft;
    float over = 0.0f;  // (Sky::over; the game thread's)
    id<MTLTexture> cube;
    dispatch_group_t done;
    std::atomic<bool> dropped{false};  // not wanted any more
    std::atomic<bool> gpuFailed{false};
    std::atomic<uint64_t> busy{0};     // the GPU's time, in nanoseconds
    bool failed = false;               // (once done)
};
std::shared_ptr<Job> g_sky;  // the stage's, or null: the disc's
std::shared_ptr<Job> g_kept;  // the last one, in case the next stage has the same

std::shared_ptr<Job> g_next;  // the editor's, to take over when it's drawn

NativeTexture g_faces[6];
bool g_haveFaces;

// What the editor asked for last, till the game thread takes it.
std::mutex g_askedLock;
struct {
    bool any, drawn, draft;
    Sky sky;
    std::string stage;
} g_asked;
std::atomic<uint32_t> g_skiesSet;
std::atomic<bool> g_hidden;

uint64_t Mix(uint64_t h, const void* data, size_t size) {  // FNV-1a
    const uint8_t* p = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < size; i++) {
        h = (h ^ p[i]) * 0x100000001B3ull;
    }
    return h;
}

float OverOf(const Sky& s) { return s.over > 0.0f ? s.over : s.moon > 0.0f ? 1.3f : 4.0f; }

SkyUniforms UniformsFor(const Sky& s) {
    SkyUniforms u = {};
    const float length = std::sqrt(s.sun[0] * s.sun[0] + s.sun[1] * s.sun[1] + s.sun[2] * s.sun[2]);
    for (int c = 0; c < 3; c++) {
        u.sun[c] = length > 0.0f ? s.sun[c] / length : c == 2 ? 1.0f : 0.0f;
        u.sunColor[c] = s.sunColor[c];
        u.zenith[c] = s.zenith[c];
        u.horizon[c] = s.horizon[c];
        u.ambientTop[c] = s.ambientTop[c];
        u.ambientBottom[c] = s.ambientBottom[c];
        u.land[c] = std::max(s.land[c], 0.0f);
    }
    u.shape[0] = std::clamp(s.cover, 0.0f, 1.0f);
    u.shape[1] = std::max(s.density, 0.0f);
    u.shape[2] = std::max(s.base, 0.05f);
    u.shape[3] = std::max(s.top, u.shape[2] + 0.05f);
    u.misc[0] = std::max(s.scale, 0.1f);
    u.misc[1] = std::max(s.haze, 0.1f);
    u.misc[2] = s.exposure;
    u.misc[3] = s.glow;
    u.extra[0] = s.highCloud;
    u.extra[1] = s.stars;
    u.extra[2] = s.seed;
    const float degree = 3.14159265f / 180.0f;
    u.extra[3] = std::max(s.disk, 0.0f) * degree;
    u.blend[2] = std::max(s.moon, 0.0f);
    u.blend[3] = s.wear;
    u.blend[0] = std::sin(s.blend[0] * degree);
    u.blend[1] = std::sin(std::max(s.blend[1], s.blend[0] + 0.1f) * degree);
    return u;
}

void DispatchTiles(id<MTLComputeCommandEncoder> e, MTLSize size) {
    [e dispatchThreads:size threadsPerThreadgroup:MTLSizeMake(8, 8, size.depth > 1 ? 4 : 1)];
}

// FRONTLINE_SKY_DUMP: `kernel`'s picture as a PPM.
void Dump(const Job& job, id<MTLComputePipelineState> kernel, const char* what) {
    const uint32_t width = 2048, height = 1024;
    MTLTextureDescriptor* desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                    width:width
                                                                                   height:height
                                                                                mipmapped:NO];
    desc.usage = MTLTextureUsageShaderWrite;
    desc.storageMode = MTLStorageModeShared;
    id<MTLTexture> picture = [g_queue.device newTextureWithDescriptor:desc];
    id<MTLCommandBuffer> commands = [g_queue commandBuffer];
    id<MTLComputeCommandEncoder> e = [commands computeCommandEncoder];
    [e setComputePipelineState:kernel];
    [e setTexture:picture atIndex:0];
    [e setTexture:job.cube atIndex:1];
    for (NSUInteger i = 0; i < 6; i++) {
        [e setTexture:job.faces[i] atIndex:3 + i];
    }
    DispatchTiles(e, MTLSizeMake(width, height, 1));
    [e endEncoding];
    CommitWork(commands);
    [commands waitUntilCompleted];
    std::vector<uint8_t> pixels((size_t)width * height * 4);
    [picture getBytes:pixels.data()
          bytesPerRow:width * 4
           fromRegion:MTLRegionMake2D(0, 0, width, height)
          mipmapLevel:0];
    for (size_t i = 0; i < (size_t)width * height; i++) {
        std::memmove(&pixels[i * 3], &pixels[i * 4], 3);
    }
    const std::string path = std::string(std::getenv("FRONTLINE_SKY_DUMP")) + "/" + job.stage + "_" + what + ".ppm";
    if (FILE* f = std::fopen(path.c_str(), "wb")) {
        std::fprintf(f, "P6\n%u %u\n255\n", width, height);
        std::fwrite(pixels.data(), 3, (size_t)width * height, f);
        std::fclose(f);
    }
}

// The noise, kept while the editor has skies drawn one after another.
id<MTLTexture> g_shapeKept, g_detailKept;
std::mutex g_noiseLock;  // (one that's dropped may still be at it)

id<MTLTexture> NoiseVolume(NSUInteger size) {
    MTLTextureDescriptor* desc = [MTLTextureDescriptor new];
    desc.textureType = MTLTextureType3D;
    desc.pixelFormat = MTLPixelFormatRGBA8Unorm;
    desc.width = desc.height = desc.depth = size;
    desc.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
    desc.storageMode = MTLStorageModePrivate;
    return [g_queue.device newTextureWithDescriptor:desc];
}

// Draws it, a tile at a time with two on the GPU, so it can be dropped and
// what else the GPU does gets its turns. False if it can't.
bool DrawTiles(Job& job) {
    dispatch_group_wait(g_compile, DISPATCH_TIME_FOREVER);
    if (g_noise == nil || g_tile == nil) {
        return false;
    }
    const uint64_t start = NowNanos();
    id<MTLTexture> shape, detail;
    {
        std::lock_guard lock(g_noiseLock);
        shape = g_shapeKept, detail = g_detailKept;
    }
    const bool haveNoise = shape != nil && detail != nil;
    if (!haveNoise) {
        shape = NoiseVolume(kShapeSize), detail = NoiseVolume(kDetailSize);
    }
    MTLTextureDescriptor* desc = [MTLTextureDescriptor textureCubeDescriptorWithPixelFormat:MTLPixelFormatRGB10A2Unorm
                                                                                       size:job.size
                                                                                  mipmapped:NO];
    desc.mipmapLevelCount = 2;  // (it's seldom seen smaller than it is)
    desc.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
    desc.storageMode = MTLStorageModePrivate;
    id<MTLTexture> cube = [g_queue.device newTextureWithDescriptor:desc];
    id<MTLTexture> layers = [cube newTextureViewWithPixelFormat:MTLPixelFormatRGB10A2Unorm
                                                    textureType:MTLTextureType2DArray
                                                         levels:NSMakeRange(0, 1)
                                                         slices:NSMakeRange(0, 6)];
    if (shape == nil || detail == nil || layers == nil) {
        return false;
    }
    Job* const counts = &job;  // (its handlers are done before this returns)
    id<MTLCommandBuffer> before = nil, last = nil;
    auto commit = [&](id<MTLCommandBuffer> commands) {
        [commands addCompletedHandler:^(id<MTLCommandBuffer> c) {
            counts->busy += (uint64_t)((c.GPUEndTime - c.GPUStartTime) * 1e9);
            if (c.status == MTLCommandBufferStatusError) {
                std::fprintf(stderr, "frontline: sky: %s\n", c.error.localizedDescription.UTF8String);
                counts->gpuFailed = true;
            }
        }];
        CommitWork(commands);
        [before waitUntilCompleted];
        before = last;
        last = commands;
    };
    id<MTLCommandBuffer> commands = nil;
    id<MTLComputeCommandEncoder> e = nil;
    if (!haveNoise) {
        commands = [g_queue commandBuffer];
        e = [commands computeCommandEncoder];
        [e setComputePipelineState:g_noise];
        [e setTexture:shape atIndex:0];
        [e setTexture:detail atIndex:1];
        DispatchTiles(e, MTLSizeMake(kShapeSize, kShapeSize, kShapeSize));
        [e endEncoding];
        commit(commands);
    }
    for (uint32_t face = 0; face < 6; face++) {
        for (uint32_t at = 0; at < job.size * job.size && !job.dropped && !job.gpuFailed; at += kTile * kTile) {
            const uint32_t across = job.size / kTile, n = at / (kTile * kTile);
            const SkyTile tile = {.face = face,
                                  .x = n % across * kTile,
                                  .y = n / across * kTile,
                                  .size = job.size,
                                  .steps = kSteps,
                                  .samples = job.size > 1024 || job.draft ? 1u : 2u};
            @autoreleasepool {
                commands = [g_queue commandBuffer];
                e = [commands computeCommandEncoder];
                [e setComputePipelineState:g_tile];
                [e setTexture:layers atIndex:0];
                [e setTexture:shape atIndex:1];
                [e setTexture:detail atIndex:2];
                for (NSUInteger i = 0; i < 6; i++) {
                    [e setTexture:job.faces[i] atIndex:3 + i];
                }
                [e setBytes:&job.uniforms length:sizeof(job.uniforms) atIndex:0];
                [e setBytes:&tile length:sizeof(tile) atIndex:1];
                DispatchTiles(e, MTLSizeMake(kTile, kTile, 1));
                [e endEncoding];
                commit(commands);
            }
        }
    }
    commands = [g_queue commandBuffer];
    id<MTLBlitCommandEncoder> blit = [commands blitCommandEncoder];
    [blit generateMipmapsForTexture:cube];
    [blit endEncoding];
    commit(commands);
    [last waitUntilCompleted];
    if (job.dropped || job.gpuFailed) {
        return false;
    }
    job.cube = cube;
    {
        std::lock_guard lock(g_noiseLock);
        g_shapeKept = job.draft ? shape : nil;
        g_detailKept = job.draft ? detail : nil;
    }
    std::fprintf(stderr, "frontline: sky %s: %u a side in %.0f ms, %.0f of them the GPU's\n", job.stage.c_str(),
                 job.size, (NowNanos() - start) * 1e-6, job.busy.load() * 1e-6);
    if (!job.draft && std::getenv("FRONTLINE_SKY_DUMP") != nullptr && g_unroll != nil && g_unrollDisc != nil) {
        Dump(job, g_unroll, "new");
        Dump(job, g_unrollDisc, "original");
    }
    return true;
}

void Drop(std::shared_ptr<Job>& job) {
    if (job != nullptr) {
        job->dropped = true;  // (one that's finished stays good)
        job.reset();
    }
}

bool Finished(const Job& job) { return dispatch_group_wait(job.done, DISPATCH_TIME_NOW) == 0; }

// Waits for the stage's sky; false if there's none to be had.
bool Ready() {
    if (g_sky == nullptr) {
        return false;
    }
    if (!Finished(*g_sky)) {
        const uint64_t start = NowNanos();
        while (dispatch_group_wait(g_sky->done, dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_MSEC)) != 0) {
            os::SafePoint();
        }
        std::fprintf(stderr, "frontline: sky %s: the stage waited %.0f ms for it\n", g_sky->stage.c_str(),
                     (NowNanos() - start) * 1e-6);
    }
    if (g_sky->failed) {
        std::fprintf(stderr, "frontline: sky %s: can't be drawn; the original instead\n", g_sky->stage.c_str());
        g_sky.reset();
        return false;
    }
    return true;
}

// Starts drawing a sky from the faces there are; the one kept, if it's the same.
// Null if it can't.
std::shared_ptr<Job> Start(const Sky& sky, const char* stage, bool draft) {
    Device();
    const SkyUniforms uniforms = UniformsFor(sky);
    const uint32_t size = draft ? 512 : 448 * RenderScale() > 1100 ? 2048 : 1024;
    const bool replaced = ReplacementsOn();
    uint64_t key = Mix(0xCBF29CE484222325ull, &uniforms, sizeof(uniforms));
    key = Mix(key, &size, sizeof(size));
    key = Mix(key, &replaced, sizeof(replaced));
    for (const NativeTexture& t : g_faces) {
        key = Mix(key, ADDR_TO_PTR(const uint8_t, t.texels), TextureLevelSize(t.format, t.width, t.height));
    }
    if (g_kept != nullptr && g_kept->key == key && !g_kept->dropped && !(Finished(*g_kept) && g_kept->failed)) {
        g_kept->over = OverOf(sky);  // (which the cube has nothing of)
        return g_kept;  // a restart, or the stage before had the same
    }
    NSMutableArray<id<MTLTexture>>* faces = [NSMutableArray array];
    for (const NativeTexture& t : g_faces) {
        id<MTLTexture> texture = nil;
        id<MTLSamplerState> sampler = nil;
        bool bicubic = false;
        if (!TextureFor(t, &texture, &sampler, &bicubic)) {
            return nullptr;
        }
        [faces addObject:texture];
    }
    auto job = std::make_shared<Job>();
    job->over = OverOf(sky);
    job->key = key;
    job->stage = stage;
    job->uniforms = uniforms;
    job->faces = faces;
    job->size = size;
    job->draft = draft;
    job->done = dispatch_group_create();
    dispatch_group_async(job->done, dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        job->failed = !DrawTiles(*job);
        job->faces = nil;
    });
    return job;
}

// Takes what the editor asked for, and puts up what's been drawn for it.
void TakePreview() {
    if (g_next != nullptr && Finished(*g_next)) {
        if (!g_next->failed) {
            g_sky = g_kept = g_next;
        }
        g_next.reset();
    }
    std::lock_guard lock(g_askedLock);
    if (!g_asked.any || !g_haveFaces) {
        return;
    }
    if (g_next != nullptr) {
        if (g_next->draft) {
            return;  // it's quick, and has to be seen now and then
        }
        Drop(g_next);
    }
    g_asked.any = false;
    if (!g_asked.drawn) {
        g_sky.reset();
        return;
    }
    g_next = Start(g_asked.sky, g_asked.stage.c_str(), g_asked.draft);
}

}  // namespace

void CompileSky(id<MTLDevice> device) {
    g_compile = dispatch_group_create();
    g_queue = [device newCommandQueue];
    g_queue.label = @"sky";
    dispatch_group_async(g_compile, dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSError* error = nil;
        id<MTLLibrary> library = [device newLibraryWithSource:[NSString stringWithUTF8String:kSkyShaderSource]
                                                      options:nil
                                                        error:&error];
        auto kernel = [&](NSString* name) -> id<MTLComputePipelineState> {
            id<MTLFunction> function = [library newFunctionWithName:name];
            return function != nil ? [device newComputePipelineStateWithFunction:function error:&error] : nil;
        };
        g_noise = kernel(@"sky_noise");
        g_tile = kernel(@"sky_tile");
        if (std::getenv("FRONTLINE_SKY_DUMP") != nullptr) {
            g_unroll = kernel(@"sky_unroll");
            g_unrollDisc = kernel(@"sky_unroll_disc");
        }
        if (g_noise == nil || g_tile == nil) {
            std::fprintf(stderr, "frontline: sky shaders: %s\n", error.localizedDescription.UTF8String);
        }
    });
}

void SetSky(const Sky* sky, const char* stage) {
    g_skiesSet++;
    {
        std::lock_guard lock(g_askedLock);
        g_asked.any = false;
    }
    Drop(g_next);
    g_sky.reset();
    if (sky != nullptr && g_haveFaces) {
        std::shared_ptr<Job> job = Start(*sky, stage, false);
        if (job != g_kept) {
            Drop(g_kept);
            g_kept = job;
        }
        g_sky = job;
    }
}

void PreviewSky(const Sky* sky, const char* stage, bool draft) {
    std::lock_guard lock(g_askedLock);
    g_asked.any = true;
    g_asked.drawn = sky != nullptr;
    g_asked.draft = draft;
    g_asked.sky = sky != nullptr ? *sky : Sky();
    g_asked.stage = stage;
}

id<MTLTexture> SkyCube() { return g_sky != nullptr && !g_hidden && Finished(*g_sky) && !g_sky->failed ? g_sky->cube : nil; }

uint32_t SkyTint() { return SkyCube() != nil ? 0 : g_skyTint.load(std::memory_order_relaxed); }

uint32_t SkiesSet() { return g_skiesSet; }
void SetSkyHidden(bool hidden) { g_hidden = hidden; }
bool SkyHidden() { return g_hidden; }

void ResetSky() {
    if (g_kept != nullptr) {
        if (!Finished(*g_kept)) {
            g_kept->dropped = true;  // (a finished one may do for the next stage)
        }
        dispatch_group_wait(g_kept->done, DISPATCH_TIME_FOREVER);
    }
    Drop(g_next);
    g_sky.reset();
    g_haveFaces = false;
}

}  // namespace frontline::render

using namespace frontline;
using namespace frontline::render;

extern "C" void NativeSkyFaces(const NativeTexture* const faces[6]) {
    g_sky.reset();
    g_haveFaces = faces != nullptr;
    for (int i = 0; i < 6 && g_haveFaces; i++) {
        g_haveFaces = faces[i]->texels != 0;
        g_faces[i] = *faces[i];
    }
}

extern "C" int NativeSkyReady(void) {
    TakePreview();
    return !g_hidden && Ready() ? 1 : 0;
}

extern "C" void NativeSkyDraw(const float view[3][4]) {
    MTLViewport viewport = {};
    MTLScissorRect scissor = {};
    if (g_sky == nullptr || !Finished(*g_sky) || InOtherView() || !ViewRect(&viewport, &scissor)) {
        return;
    }
    const uint64_t start = PartStart();
    static id<MTLSamplerState> sampler;
    if (sampler == nil) {
        MTLSamplerDescriptor* desc = [MTLSamplerDescriptor new];
        desc.magFilter = desc.minFilter = MTLSamplerMinMagFilterLinear;
        desc.mipFilter = MTLSamplerMipFilterLinear;
        sampler = [Device() newSamplerStateWithDescriptor:desc];
    }
    PipelineKey key;
    key.blend = Blend::kAlpha;
    FlatUniforms uniforms = FlatUniformsFor(view, &key.fog);
    uniforms.tint = 0;  // (its colors are its own)
    id<MTLRenderCommandEncoder> e = OpenPicture(For::kScene);
    [e setRenderPipelineState:ScenePipeline(key, @"sky_vertex", @"sky_fragment")];
    [e setDepthStencilState:DepthState(false, false)];
    [e setCullMode:MTLCullModeNone];
    [e setViewport:viewport];
    [e setScissorRect:scissor];
    [e setVertexBytes:&uniforms length:sizeof(uniforms) atIndex:kFlatUniforms];
    [e setFragmentBytes:&uniforms length:sizeof(uniforms) atIndex:kFlatUniforms];
    const SkyUniforms& sky = g_sky->uniforms;
    SkyShine shine = {{sky.sun[0], sky.sun[1], sky.sun[2], sky.extra[3]}, FloatPicture() ? g_sky->over : 0.0f, sky.blend[2] > 0.0f ? 1u : 0u, {}};
    [e setFragmentBytes:&shine length:sizeof(shine) atIndex:kSkyShine];
    [e setFragmentTexture:g_sky->cube atIndex:0];
    [e setFragmentSamplerState:sampler atIndex:0];
    [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:36];
    PerfDrew(12);
    PartEnd(NATIVE_PART_SKY, start);
}
