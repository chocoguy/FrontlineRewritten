// The scene renderer's shaders, pipelines and textures (scene_gpu.h).

#include "scene_gpu.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <vector>

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "os/os_internal.h"
#include "effect_looks.h"
#include "flashes.h"
#include "outputs.h"
#include "textures.h"
#include "water.h"
#undef BOOL

namespace frontline::render {
namespace {

id<MTLLibrary> g_vertexLibrary, g_fragmentLibrary;
dispatch_group_t g_compile;

struct Pipeline {
    uint64_t key;
    NSString *vertex, *fragment;
    id<MTLRenderPipelineState> state;
};
std::vector<Pipeline> g_pipelines;

// Holds every texture a material table names: the GPU finds them there, and
// they live as long as it does.
id<MTLResidencySet> g_residency;
std::vector<const void*> g_resident;  // sorted

}  // namespace

void CompileScene(id<MTLDevice> device, id<MTLCommandQueue> queue) {
    g_compile = dispatch_group_create();
    // Positions to the last bit, so a piece of the level drawn twice (the blob
    // shadows) lands on the same depths; the pixels needn't be.
    auto compile = [device](MTLMathMode math, id<MTLLibrary> __strong* to) {
        dispatch_group_async(g_compile, dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
            const uint64_t start = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
            MTLCompileOptions* options = [MTLCompileOptions new];
            options.mathMode = math;
            NSError* error = nil;
            *to = [device newLibraryWithSource:[NSString stringWithFormat:@"%s%s%s%s%s", kSceneShaderSource, kWaterShaderSource,
                                                                             kNoiseShaderSource, kFlashShaderSource, kLookShaderSource]
                                       options:options
                                         error:&error];
            if (*to == nil) {
                std::fprintf(stderr, "frontline: scene shaders: %s\n", error.localizedDescription.UTF8String);
            }
            if (std::getenv("FRONTLINE_PERF") != nullptr) {
                std::fprintf(stderr, "[perf] scene shader library compiled in %.0f ms\n",
                             (clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - start) * 1e-6);
            }
        });
    };
    compile(MTLMathModeSafe, &g_vertexLibrary);
    compile(MTLMathModeFast, &g_fragmentLibrary);
    NSError* error = nil;
    MTLResidencySetDescriptor* desc = [MTLResidencySetDescriptor new];
    desc.label = @"scene textures";
    g_residency = [device newResidencySetWithDescriptor:desc error:&error];
    if (g_residency == nil) {
        std::fprintf(stderr, "frontline: scene textures: %s\n", error.localizedDescription.UTF8String);
    } else {
        [queue addResidencySet:g_residency];
    }
}

// Waits for the shaders, before the first pipeline.
static void WaitForShaders() {
    static bool compiled;  // (the game thread's)
    if (!compiled) {
        while (dispatch_group_wait(g_compile, dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_MSEC)) != 0) {
            os::SafePoint();
        }
        compiled = true;
        if (g_vertexLibrary == nil || g_fragmentLibrary == nil || g_residency == nil) {
            std::abort();
        }
    }
}

id<MTLRenderPipelineState> ScenePipeline(const PipelineKey& key, NSString* vertex, NSString* fragment) {
    WaitForShaders();
    const Target target = key.target == Target::kPicture ? OpenTarget() : key.target;
    const uint64_t packed = (uint64_t)key.blend | (uint64_t)Samples() << 8 | (uint64_t)key.fog << 16 |
                            (uint64_t)target << 29 | (uint64_t)FloatPicture() << 32 | (uint64_t)key.lit << 25 |
                            (uint64_t)key.bicubic << 26 | (uint64_t)key.corrected << 27 | (uint64_t)key.skinned << 28;
    for (const Pipeline& p : g_pipelines) {
        if (p.key == packed && p.vertex == vertex && p.fragment == fragment) {
            return p.state;
        }
    }
    MTLRenderPipelineDescriptor* desc = PipelineFor(key.blend, target);
    const bool coverage = desc.alphaToCoverageEnabled, blended = key.blend != Blend::kTested;
    MTLFunctionConstantValues* values = [MTLFunctionConstantValues new];
    [values setConstantValue:&blended type:MTLDataTypeBool atIndex:kConstantBlended];
    [values setConstantValue:&coverage type:MTLDataTypeBool atIndex:kConstantCoverage];
    [values setConstantValue:&key.lit type:MTLDataTypeBool atIndex:kConstantLit];
    [values setConstantValue:&key.bicubic type:MTLDataTypeBool atIndex:kConstantBicubic];
    [values setConstantValue:&key.fog type:MTLDataTypeUInt atIndex:kConstantFog];
    [values setConstantValue:&key.corrected type:MTLDataTypeBool atIndex:kConstantCorrected];
    [values setConstantValue:&key.skinned type:MTLDataTypeBool atIndex:kConstantSkinned];
    [values setConstantValue:&Wants().ids type:MTLDataTypeBool atIndex:kConstantIds];
    __block NSError* error = nil;
    __block id<MTLRenderPipelineState> state = nil;
    os::RunAside(^{
        NSError* failure = nil;
        desc.vertexFunction = [g_vertexLibrary newFunctionWithName:vertex constantValues:values error:&failure];
        if (desc.vertexFunction != nil && fragment != nil) {
            desc.fragmentFunction = [g_fragmentLibrary newFunctionWithName:fragment constantValues:values error:&failure];
        }
        if (desc.vertexFunction != nil && (desc.fragmentFunction != nil || fragment == nil)) {
            state = [Device() newRenderPipelineStateWithDescriptor:desc error:&failure];
        }
        error = failure;
    });
    if (state == nil) {
        std::fprintf(stderr, "frontline: %s: %s\n", vertex.UTF8String, error.localizedDescription.UTF8String);
        std::abort();
    }
    g_pipelines.push_back({packed, vertex, fragment, state});
    return state;
}

SceneMaterial MaterialFor(const NativeTexture* from, bool* bicubic) {
    *bicubic = false;
    id<MTLTexture> texture = nil;
    id<MTLSamplerState> sampler = nil;
    if (from == nullptr || !TextureFor(*from, &texture, &sampler, bicubic)) {
        return {};
    }
    return MaterialOf(texture, sampler);
}

SceneMaterial MaterialOf(id<MTLTexture> texture, id<MTLSamplerState> sampler) {
    SceneMaterial material = {};
    material.texture = texture.gpuResourceID._impl;
    material.sampler = sampler.gpuResourceID._impl;
    material.textured = 1;
    const void* key = (__bridge const void*)texture;
    const auto at = std::lower_bound(g_resident.begin(), g_resident.end(), key);
    if (at == g_resident.end() || *at != key) {
        g_resident.insert(at, key);
        [g_residency addAllocation:texture];
        [g_residency commit];
    }
    return material;
}

void ResetSceneGpu() {
    g_resident.clear();
    if (g_residency != nil) {
        [g_residency removeAllAllocations];
        [g_residency commit];
    }
}

}  // namespace frontline::render
