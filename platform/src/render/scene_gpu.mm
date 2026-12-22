// The scene renderer's shaders, pipelines and textures (scene_gpu.h).

#include "scene_gpu.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <vector>

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "gx/gx_efb.h"
#include "gx/gx_metal.h"
#include "os/os_internal.h"
#undef BOOL

namespace frontline::render {
namespace {

id<MTLLibrary> g_vertexLibrary, g_fragmentLibrary;
dispatch_group_t g_compile;
std::atomic<bool> g_compiled;

struct Pipeline {
    uint64_t key;
    NSString* vertex;
    id<MTLRenderPipelineState> state;
};
std::vector<Pipeline> g_pipelines;

// Holds every texture a material table names: the GPU finds them there, and
// they live as long as it does.
id<MTLResidencySet> g_residency;
std::vector<const void*> g_resident;  // sorted

}  // namespace

bool SceneReady() {
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        g_compile = dispatch_group_create();
        dispatch_group_async(g_compile, dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
            // Each stage with the math of the one it stands in for: positions
            // to the last bit as the native meshes' (mesh_draw.mm), pixels as
            // the TEV shader's. The other way round, leaves' edges differ (their
            // alpha is right at the test) or floors under the shadows do.
            auto compile = [](MTLMathMode math) {
                MTLCompileOptions* options = [MTLCompileOptions new];
                options.mathMode = math;
                NSError* error = nil;
                id<MTLLibrary> library =
                    [gx::Device() newLibraryWithSource:[NSString stringWithUTF8String:kSceneShaderSource]
                                               options:options
                                                 error:&error];
                if (library == nil) {
                    std::fprintf(stderr, "frontline: scene shaders: %s\n", error.localizedDescription.UTF8String);
                }
                return library;
            };
            g_vertexLibrary = compile(MTLMathModeSafe);
            g_fragmentLibrary = compile(MTLMathModeFast);
            g_compiled.store(true, std::memory_order_release);
        });
        NSError* error = nil;
        MTLResidencySetDescriptor* desc = [MTLResidencySetDescriptor new];
        desc.label = @"scene textures";
        g_residency = [gx::Device() newResidencySetWithDescriptor:desc error:&error];
        if (g_residency == nil) {
            std::fprintf(stderr, "frontline: scene textures: %s\n", error.localizedDescription.UTF8String);
        } else {
            [gx::Queue() addResidencySet:g_residency];
        }
    });
    if (!g_compiled.load(std::memory_order_acquire) && gx::EfbSyncShaders()) {
        while (dispatch_group_wait(g_compile, dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_MSEC)) != 0) {
            os::SafePoint();
        }
    }
    return g_compiled.load(std::memory_order_acquire) && g_vertexLibrary != nil && g_fragmentLibrary != nil &&
           g_residency != nil;
}

id<MTLRenderPipelineState> ScenePipeline(const PipelineKey& key, NSString* vertex, NSString* fragment) {
    const uint64_t packed = key.blend | (uint64_t)gx::EfbSamples() << 32 | (uint64_t)key.fog << 40 |
                            (uint64_t)key.blended << 48 | (uint64_t)key.lit << 49 | (uint64_t)key.bicubic << 50 |
                            (uint64_t)key.corrected << 51 | (uint64_t)key.skinned << 52;
    for (const Pipeline& p : g_pipelines) {
        if (p.key == packed && p.vertex == vertex) {
            return p.state;
        }
    }
    MTLRenderPipelineDescriptor* desc = gx::EfbPipelineDescriptor(key.blend);
    const bool coverage = desc.alphaToCoverageEnabled;
    MTLFunctionConstantValues* values = [MTLFunctionConstantValues new];
    [values setConstantValue:&key.blended type:MTLDataTypeBool atIndex:kConstantBlended];
    [values setConstantValue:&coverage type:MTLDataTypeBool atIndex:kConstantCoverage];
    [values setConstantValue:&key.lit type:MTLDataTypeBool atIndex:kConstantLit];
    [values setConstantValue:&key.bicubic type:MTLDataTypeBool atIndex:kConstantBicubic];
    [values setConstantValue:&key.fog type:MTLDataTypeUInt atIndex:kConstantFog];
    [values setConstantValue:&key.corrected type:MTLDataTypeBool atIndex:kConstantCorrected];
    [values setConstantValue:&key.skinned type:MTLDataTypeBool atIndex:kConstantSkinned];
    NSError* error = nil;
    desc.vertexFunction = [g_vertexLibrary newFunctionWithName:vertex constantValues:values error:&error];
    desc.fragmentFunction = [g_fragmentLibrary newFunctionWithName:fragment constantValues:values error:&error];
    id<MTLRenderPipelineState> state = nil;
    if (desc.vertexFunction != nil && desc.fragmentFunction != nil) {
        state = [gx::Device() newRenderPipelineStateWithDescriptor:desc error:&error];
    }
    if (state == nil) {
        std::fprintf(stderr, "frontline: %s: %s\n", vertex.UTF8String, error.localizedDescription.UTF8String);
        std::abort();
    }
    g_pipelines.push_back({packed, vertex, state});
    return state;
}

bool SceneTexture(const void* texObj, const void* tlutObj, SceneMaterial* material, bool* bicubic) {
    *material = {};
    *bicubic = false;
    id<MTLTexture> texture = nil;
    id<MTLSamplerState> sampler = nil;
    if (!(texObj != nullptr ? gx::EfbTexture(texObj, tlutObj, &texture, &sampler, bicubic)
                            : gx::EfbBoundTexture(&texture, &sampler, bicubic))) {
        return false;
    }
    material->texture = texture.gpuResourceID._impl;
    material->sampler = sampler.gpuResourceID._impl;
    material->textured = 1;
    const void* key = (__bridge const void*)texture;
    const auto at = std::lower_bound(g_resident.begin(), g_resident.end(), key);
    if (at == g_resident.end() || *at != key) {
        g_resident.insert(at, key);
        [g_residency addAllocation:texture];
        [g_residency commit];
    }
    return true;
}

void ResetSceneGpu() {
    g_resident.clear();
    if (g_residency != nil) {
        [g_residency removeAllAllocations];
        [g_residency commit];
    }
}

}  // namespace frontline::render
