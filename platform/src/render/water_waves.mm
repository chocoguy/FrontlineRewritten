// The waves on the GPU (water_waves.h).

#include "water_waves.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "commit.h"
#include "frame.h"
#include "os/os_internal.h"
#include "perf.h"
#undef BOOL

namespace frontline::render {
namespace {

constexpr NSUInteger kFoamSize = 1024, kSkySize = 128;

dispatch_group_t g_compile;
id<MTLComputePipelineState> g_move, g_add, g_surface, g_foamKernel, g_skyKernel;

Sea g_sea;
bool g_fresh;  // it's another sea than the last Advance's
double g_time;  // the last Advance's
id<MTLBuffer> g_waves, g_data, g_foams, g_turns;
id<MTLTexture> g_moved, g_slope, g_pattern;
id<MTLTexture> g_sky, g_skyFrom;

void Dispatch(id<MTLComputeCommandEncoder> e, NSUInteger x, NSUInteger y, NSUInteger z) {
    [e dispatchThreads:MTLSizeMake(x, y, z) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)];
}

void Commit(id<MTLCommandBuffer> commands) {
    if (g_perf.on) {
        [commands addCompletedHandler:^(id<MTLCommandBuffer> done) {
            PerfGpu(done.GPUStartTime, done.GPUEndTime);
        }];
    }
    CommitWork(commands);
}

id<MTLTexture> Square() {
    MTLTextureDescriptor* desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float
                                                                                    width:kWaveSize
                                                                                   height:kWaveSize
                                                                                mipmapped:YES];
    desc.textureType = MTLTextureType2DArray;
    desc.arrayLength = kWaveSquares;
    desc.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
    desc.storageMode = MTLStorageModePrivate;
    return [Device() newTextureWithDescriptor:desc];
}

}  // namespace

void CompileWaves(id<MTLDevice> device) {
    g_compile = dispatch_group_create();
    dispatch_group_async(g_compile, dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSError* error = nil;
        id<MTLLibrary> library = [device newLibraryWithSource:[NSString stringWithUTF8String:kWaveShaderSource]
                                                      options:nil
                                                        error:&error];
        auto kernel = [&](NSString* name) -> id<MTLComputePipelineState> {
            id<MTLFunction> function = [library newFunctionWithName:name];
            return function != nil ? [device newComputePipelineStateWithFunction:function error:&error] : nil;
        };
        g_move = kernel(@"wave_move");
        g_add = kernel(@"wave_add");
        g_surface = kernel(@"wave_surface");
        g_foamKernel = kernel(@"water_foam");
        g_skyKernel = kernel(@"water_sky");
        if (g_move == nil || g_add == nil || g_surface == nil || g_foamKernel == nil || g_skyKernel == nil) {
            std::fprintf(stderr, "frontline: water shaders: %s\n", error.localizedDescription.UTF8String);
        }
    });
}

bool WavesReady() {
    while (dispatch_group_wait(g_compile, dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_MSEC)) != 0) {
        os::SafePoint();
    }
    return g_move != nil && g_add != nil && g_surface != nil && g_foamKernel != nil && g_skyKernel != nil;
}

void SetSea(const Sea& sea, bool anew) {
    g_sea = sea;
    g_fresh = true;
    if (anew) {
        g_foams = nil;
    }
}

void AdvanceWaves(double time, float foam) {
    // (FRONTLINE_PERF times a stopped game as one that runs.)
    if (g_moved != nil && !g_fresh && time == g_time && !g_perf.on) {
        return;
    }
    if (g_moved == nil) {
        g_moved = Square();
        g_slope = Square();
        g_data = [Device() newBufferWithLength:2 * kWaveSquares * kWaveSize * kWaveSize * 16
                                       options:MTLResourceStorageModePrivate];
        const std::vector<float> turns = WaveTurns();
        g_turns = [Device() newBufferWithBytes:turns.data() length:turns.size() * 4 options:MTLResourceStorageModeShared];
    }
    if (g_fresh) {
        // (New buffers: the GPU may be at the old ones.)
        const std::vector<Wave> waves = WavesFor(g_sea);
        g_waves = [Device() newBufferWithBytes:waves.data()
                                        length:waves.size() * sizeof(Wave)
                                       options:MTLResourceStorageModeShared];
    }
    const bool foamless = g_foams == nil;
    if (foamless) {
        g_foams = [Device() newBufferWithLength:kWaveSquares * kWaveSize * kWaveSize * 4
                                        options:MTLResourceStorageModeShared];
        std::memset(g_foams.contents, 0, g_foams.length);
    }
    WaveUniforms u = {};
    for (uint32_t s = 0; s < kWaveSquares; s++) {
        u.side[s] = WaveSquare(g_sea, s);
    }
    u.time = (float)std::fmod(time, (double)kWavePeriod);
    u.step = foamless ? 0.0f : (float)std::clamp(time - g_time, 0.0, 1.0);
    u.chop = g_sea.chop;
    u.foam = foam;
    g_fresh = false;
    g_time = time;
    id<MTLCommandBuffer> commands = [Queue() commandBuffer];
    id<MTLComputeCommandEncoder> e = [commands computeCommandEncoder];
    [e setComputePipelineState:g_move];
    [e setBuffer:g_waves offset:0 atIndex:0];
    [e setBuffer:g_data offset:0 atIndex:1];
    [e setBytes:&u length:sizeof(u) atIndex:2];
    Dispatch(e, kWaveSize, kWaveSize, kWaveSquares);
    [e setComputePipelineState:g_add];
    [e setBuffer:g_data offset:0 atIndex:0];
    [e setBuffer:g_turns offset:0 atIndex:2];
    [e setThreadgroupMemoryLength:kWaveSize * 16 atIndex:0];
    [e setThreadgroupMemoryLength:kWaveSize * 16 atIndex:1];
    for (uint32_t stride : {1u, kWaveSize}) {
        [e setBytes:&stride length:sizeof(stride) atIndex:1];
        [e dispatchThreadgroups:MTLSizeMake(kWaveSize, 2 * kWaveSquares, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)];
    }
    [e setComputePipelineState:g_surface];
    [e setBuffer:g_foams offset:0 atIndex:1];
    [e setBytes:&u length:sizeof(u) atIndex:2];
    [e setTexture:g_moved atIndex:0];
    [e setTexture:g_slope atIndex:1];
    Dispatch(e, kWaveSize, kWaveSize, kWaveSquares);
    [e endEncoding];
    id<MTLBlitCommandEncoder> blit = [commands blitCommandEncoder];
    [blit generateMipmapsForTexture:g_moved];
    [blit generateMipmapsForTexture:g_slope];
    [blit endEncoding];
    Commit(commands);
}

void ResetWaves() {
    g_waves = g_data = g_foams = nil;
    g_moved = g_slope = g_sky = g_skyFrom = nil;
}

id<MTLTexture> WavesMoved() { return g_moved; }
id<MTLTexture> WavesSlope() { return g_slope; }

id<MTLTexture> FoamPattern() {
    if (g_pattern == nil) {
        MTLTextureDescriptor* desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR8Unorm
                                                                                        width:kFoamSize
                                                                                       height:kFoamSize
                                                                                    mipmapped:YES];
        desc.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
        desc.storageMode = MTLStorageModePrivate;
        g_pattern = [Device() newTextureWithDescriptor:desc];
        id<MTLCommandBuffer> commands = [Queue() commandBuffer];
        id<MTLComputeCommandEncoder> e = [commands computeCommandEncoder];
        [e setComputePipelineState:g_foamKernel];
        [e setTexture:g_pattern atIndex:0];
        Dispatch(e, kFoamSize, kFoamSize, 1);
        [e endEncoding];
        id<MTLBlitCommandEncoder> blit = [commands blitCommandEncoder];
        [blit generateMipmapsForTexture:g_pattern];
        [blit endEncoding];
        Commit(commands);
    }
    return g_pattern;
}

id<MTLTexture> SkyToReflect(id<MTLTexture> sky) {
    if (sky == g_skyFrom) {
        return g_sky;
    }
    g_skyFrom = sky;
    g_sky = nil;
    if (sky == nil) {
        return nil;
    }
    MTLTextureDescriptor* desc = [MTLTextureDescriptor textureCubeDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float
                                                                                       size:kSkySize
                                                                                  mipmapped:YES];
    desc.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
    desc.storageMode = MTLStorageModePrivate;
    g_sky = [Device() newTextureWithDescriptor:desc];
    id<MTLTexture> layers = [g_sky newTextureViewWithPixelFormat:desc.pixelFormat
                                                     textureType:MTLTextureType2DArray
                                                          levels:NSMakeRange(0, 1)
                                                          slices:NSMakeRange(0, 6)];
    id<MTLCommandBuffer> commands = [Queue() commandBuffer];
    id<MTLComputeCommandEncoder> e = [commands computeCommandEncoder];
    [e setComputePipelineState:g_skyKernel];
    [e setTexture:layers atIndex:0];
    [e setTexture:sky atIndex:1];
    Dispatch(e, kSkySize, kSkySize, 6);
    [e endEncoding];
    id<MTLBlitCommandEncoder> blit = [commands blitCommandEncoder];
    [blit generateMipmapsForTexture:g_sky];
    [blit endEncoding];
    Commit(commands);
    return g_sky;
}

}  // namespace frontline::render
