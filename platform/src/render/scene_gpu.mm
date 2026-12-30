// The scene renderer's shaders, pipelines and textures (scene_gpu.h).

#include "scene_gpu.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "frontline/platform.h"
#include "os/os_internal.h"
#include "effect_looks.h"
#include "flashes.h"
#include "hdr.h"
#include "outputs.h"
#include "rays.h"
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
            *to = [device newLibraryWithSource:[NSString stringWithFormat:@"%s%s%s%s%s%s%s%s", kHdrShaderSource, kSceneShaderSource, kRaysShaderSource,
                                                                             kSurfaceShaderSource, kWaterShaderSource, kNoiseShaderSource,
                                                                             kFlashShaderSource, kLookShaderSource]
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
                            (uint64_t)key.bicubic << 26 | (uint64_t)key.corrected << 27 | (uint64_t)key.skinned << 28 |
                            (uint64_t)key.rays << 33 | (uint64_t)key.shine << 34 | (uint64_t)key.around << 35 |
                            (uint64_t)Mode1999() << 36;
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
    [values setConstantValue:&key.rays type:MTLDataTypeBool atIndex:kConstantRays];
    [values setConstantValue:&key.shine type:MTLDataTypeBool atIndex:kConstantShine];
    [values setConstantValue:&key.around type:MTLDataTypeBool atIndex:kConstantAround];
    const bool hdr = FloatPicture();
    [values setConstantValue:&hdr type:MTLDataTypeBool atIndex:kConstantHdr];
    const bool old = Mode1999();
    [values setConstantValue:&old type:MTLDataTypeBool atIndex:kConstant1999];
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

id<MTLComputePipelineState> SceneKernel(NSString* name) {
    static NSMutableDictionary<NSString*, id<MTLComputePipelineState>>* made = [NSMutableDictionary dictionary];
    if (id<MTLComputePipelineState> state = made[name]; state != nil) {
        return state;
    }
    WaitForShaders();
    __block id<MTLComputePipelineState> state = nil;
    __block NSError* error = nil;
    os::RunAside(^{
        NSError* failure = nil;
        id<MTLFunction> function = [g_fragmentLibrary newFunctionWithName:name];
        state = function != nil ? [Device() newComputePipelineStateWithFunction:function error:&failure] : nil;
        error = failure;
    });
    if (state == nil) {
        std::fprintf(stderr, "frontline: %s: %s\n", name.UTF8String, error.localizedDescription.UTF8String);
        std::abort();
    }
    made[name] = state;
    return state;
}

static std::map<std::string, RayPipeline> g_rayKernels;

void MakeRayKernels(NSArray<NSString*>* names) {
    WaitForShaders();
    std::vector<RayPipeline> made(names.count);
    RayPipeline* const to = made.data();
    os::RunAside(^{
        dispatch_apply(names.count, dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^(size_t i) {
            NSError* error = nil;
            to[i] = MakeRayPipeline(Device(), g_fragmentLibrary, names[i], &error);
            if (to[i].state == nil) {
                std::fprintf(stderr, "frontline: %s: %s\n", names[i].UTF8String, error.localizedDescription.UTF8String);
                std::abort();
            }
        });
    });
    for (size_t i = 0; i < made.size(); i++) {
        g_rayKernels[names[i].UTF8String] = made[i];
    }
}

void SetRayKernel(id<MTLComputeCommandEncoder> e, NSString* name) {
    if (g_rayKernels.find(name.UTF8String) == g_rayKernels.end()) {
        MakeRayKernels(@[ name ]);
    }
    g_rayKernels[name.UTF8String].Set(e);
}

void SetRayCover(id<MTLRenderCommandEncoder> e, NSString* fragment) {
    static id<MTLRenderPipelineState> state;  // (there's only the one: rays_show)
    static id<MTLIntersectionFunctionTable> holes;
    if (state == nil) {
        WaitForShaders();
        __block NSError* error = nil;
        os::RunAside(^{
            NSError* failure = nil;
            id<MTLFunction> hole = [g_fragmentLibrary newFunctionWithName:@"rays_hole"];
            MTLRenderPipelineDescriptor* desc = [MTLRenderPipelineDescriptor new];
            desc.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
            desc.vertexFunction = [g_vertexLibrary newFunctionWithName:@"motion_cover"];
            desc.fragmentFunction = [g_fragmentLibrary newFunctionWithName:fragment];
            desc.fragmentLinkedFunctions = [MTLLinkedFunctions linkedFunctions];
            desc.fragmentLinkedFunctions.functions = @[ hole ];
            state = [Device() newRenderPipelineStateWithDescriptor:desc error:&failure];
            MTLIntersectionFunctionTableDescriptor* one = [MTLIntersectionFunctionTableDescriptor new];
            one.functionCount = 1;
            holes = [state newIntersectionFunctionTableWithDescriptor:one stage:MTLRenderStageFragment];
            [holes setFunction:[state functionHandleWithFunction:hole stage:MTLRenderStageFragment] atIndex:0];
            error = failure;
        });
        if (state == nil) {
            std::fprintf(stderr, "frontline: %s: %s\n", fragment.UTF8String, error.localizedDescription.UTF8String);
            std::abort();
        }
    }
    [e setRenderPipelineState:state];
    [e setFragmentIntersectionFunctionTable:holes atBufferIndex:5];
}

SceneMaterial RayMaterialFor(const NativeTexture* from, bool* holes) {
    *holes = false;
    id<MTLTexture> texture = nil;
    id<MTLSamplerState> sampler = nil;
    if (from == nullptr || !RayTextureFor(*from, &texture, &sampler, holes)) {
        return {};
    }
    return MaterialOf(texture, sampler);
}

static void KeepResident(id<MTLTexture> texture);

SceneMaterial MaterialFor(const NativeTexture* from, bool* bicubic) {
    *bicubic = false;
    id<MTLTexture> texture = nil;
    id<MTLSamplerState> sampler = nil;
    TextureShine shine;
    if (from == nullptr || !TextureFor(*from, &texture, &sampler, bicubic, &shine)) {
        return {};
    }
    SceneMaterial material = MaterialOf(texture, sampler);
    if (shine.look != nullptr) {
        KeepResident(shine.mask);
        material.mask = shine.mask.gpuResourceID._impl;
        material.share = shine.look->share;
        material.rim = shine.look->rim;
        material.blur = shine.look->blur;
        material.cover = shine.look->cover;
    }
    return material;
}

static void KeepResident(id<MTLTexture> texture) {
    const void* key = (__bridge const void*)texture;
    const auto at = std::lower_bound(g_resident.begin(), g_resident.end(), key);
    if (at == g_resident.end() || *at != key) {
        g_resident.insert(at, key);
        [g_residency addAllocation:texture];
        [g_residency commit];
    }
}

void ForgetMaterialTexture(id<MTLTexture> texture) {
    const void* key = (__bridge const void*)texture;
    const auto at = std::lower_bound(g_resident.begin(), g_resident.end(), key);
    if (at != g_resident.end() && *at == key) {
        g_resident.erase(at);
        [g_residency removeAllocation:texture];
        [g_residency commit];
    }
}

SceneMaterial MaterialOf(id<MTLTexture> texture, id<MTLSamplerState> sampler) {
    SceneMaterial material = {};
    material.texture = texture.gpuResourceID._impl;
    material.sampler = sampler.gpuResourceID._impl;
    material.textured = 1;
    KeepResident(texture);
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
