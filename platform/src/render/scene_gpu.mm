// The scene renderer's shaders, pipelines and textures (scene_gpu.h).

#include "scene_gpu.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "frontline/hooks.h"
#include "frontline/platform.h"
#include "os/os_internal.h"
#include "ahead.h"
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

// Made for this, by these functions. (Their names are constants, the same one wherever
// they're written.)
struct Pipeline {
    uint64_t key;
    const void *vertex, *fragment;
    bool operator==(const Pipeline&) const = default;
};
struct HashPipeline {
    size_t operator()(const Pipeline& p) const {
        return (size_t)((p.key ^ (uint64_t)p.vertex * 31 ^ (uint64_t)p.fragment * 131) * 0x9E3779B97F4A7C15ull >> 16);
    }
};
std::unordered_map<Pipeline, AheadRef, HashPipeline> g_pipelines;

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

// Waits for the shaders, before anything's made of them. (Not on the game's threads.)
static void WaitForShaders() {
    dispatch_group_wait(g_compile, DISPATCH_TIME_FOREVER);
    if (g_vertexLibrary == nil || g_fragmentLibrary == nil || g_residency == nil) {
        std::abort();
    }
}

[[noreturn]] static void Fail(NSString* what, NSError* error) {
    std::fprintf(stderr, "frontline: %s: %s\n", what.UTF8String, error.localizedDescription.UTF8String);
    std::abort();
}

// The one there is, or has it made. (The game thread's.)
static const AheadRef& PlanPipeline(const PipelineKey& key, Target target, NSString* vertex, NSString* fragment) {
    const uint64_t packed = (uint64_t)key.blend | (uint64_t)Samples() << 8 | (uint64_t)key.fog << 16 |
                            (uint64_t)target << 29 | (uint64_t)FloatPicture() << 32 | (uint64_t)key.lit << 25 |
                            (uint64_t)key.bicubic << 26 | (uint64_t)key.corrected << 27 | (uint64_t)key.skinned << 28 |
                            (uint64_t)key.rays << 33 | (uint64_t)key.shine << 34 | (uint64_t)key.around << 35 |
                            (uint64_t)Mode1999() << 36;
    AheadRef& made = g_pipelines[{packed, (__bridge const void*)vertex, (__bridge const void*)fragment}];
    if (made != nullptr) {
        return made;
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
    NSString* name = fragment != nil ? fragment : vertex;
    if (TracePipelines()) {
        name = [NSString stringWithFormat:@"%@ %@ blend %d target %d fog %u%s%s%s%s%s%s%s", vertex, fragment, (int)key.blend,
                                          (int)target, key.fog, key.lit ? " lit" : "", key.bicubic ? " bicubic" : "",
                                          key.corrected ? " corrected" : "", key.skinned ? " skinned" : "",
                                          key.rays ? " rays" : "", key.shine ? " shine" : "", key.around ? " around" : ""];
    }
    made = MakeAhead(name, ^id {
        WaitForShaders();
        NSError* error = nil;
        desc.vertexFunction = [g_vertexLibrary newFunctionWithName:vertex constantValues:values error:&error];
        if (desc.vertexFunction != nil && fragment != nil) {
            desc.fragmentFunction = [g_fragmentLibrary newFunctionWithName:fragment constantValues:values error:&error];
        }
        id<MTLRenderPipelineState> state = nil;
        if (desc.vertexFunction != nil && (desc.fragmentFunction != nil || fragment == nil)) {
            state = [Device() newRenderPipelineStateWithDescriptor:desc error:&error];
        }
        if (state == nil) {
            Fail(vertex, error);
        }
        return state;
    });
    return made;
}

id<MTLRenderPipelineState> ScenePipeline(const PipelineKey& key, NSString* vertex, NSString* fragment) {
    return PlanPipeline(key, key.target == Target::kPicture ? OpenTarget() : key.target, vertex, fragment)->Get();
}

static std::map<std::string, AheadRef> g_kernels, g_rayKernels;

static const AheadRef& PlanKernel(NSString* name) {
    AheadRef& made = g_kernels[name.UTF8String];
    if (made == nullptr) {
        made = MakeAhead(name, ^id {
            WaitForShaders();
            NSError* error = nil;
            id<MTLFunction> function = [g_fragmentLibrary newFunctionWithName:name];
            id state = function != nil ? [Device() newComputePipelineStateWithFunction:function error:&error] : nil;
            if (state == nil) {
                Fail(name, error);
            }
            return state;
        });
    }
    return made;
}

id<MTLComputePipelineState> SceneKernel(NSString* name) { return PlanKernel(name)->Get(); }

// (What it makes is the kernel and its two tables: RayPipeline's.)
static const AheadRef& PlanRayKernel(NSString* name) {
    AheadRef& made = g_rayKernels[name.UTF8String];
    if (made == nullptr) {
        made = MakeAhead(name, ^id {
            WaitForShaders();
            NSError* error = nil;
            const RayPipeline p = MakeRayPipeline(Device(), g_fragmentLibrary, name, &error);
            if (p.state == nil) {
                Fail(name, error);
            }
            return @[ p.state, p.holes, p.leaves ];
        });
    }
    return made;
}

void SetRayKernel(id<MTLComputeCommandEncoder> e, NSString* name) {
    NSArray* const made = PlanRayKernel(name)->Get();
    RayPipeline{made[0], made[1], made[2]}.Set(e);
}

// The keys are those the passes make for themselves (world.mm, objects.mm, particles.mm
// and the rest), for what's been seen on the disc's 19 stages: scenes in linear fog, the
// weapon in hand and the screen in none. FRONTLINE_PIPELINE_TRACE names what's missing.
void PlanScene() {
    constexpr uint32_t kFog = NATIVE_FOG_LINEAR;
    const bool rays = RayTracing(), corrected = NativeCorrectedLighting() != 0, bicubic = BicubicTextures();
    const auto plan = [](const PipelineKey& key, NSString* vertex, NSString* fragment) {
        PlanPipeline(key, key.target, vertex, fragment);
    };

    // The screen, which is up first; lines and marks in the level are drawn as it is.
    plan({.fog = kFog, .bicubic = bicubic}, @"flat_vertex", @"flat_fragment");
    plan({.bicubic = bicubic}, @"flat_vertex", @"flat_fragment");
    plan({}, @"flat_vertex", @"flat_fragment");
    plan({.blend = Blend::kReplace}, @"flat_vertex", @"movie_fragment");

    // The level, and how what mirrors in it lies.
    for (const Blend blend : {Blend::kTested, Blend::kAlpha}) {
        for (const bool lit : {false, true}) {
            for (int shine = 0; shine <= (rays ? 1 : 0); shine++) {
                plan({.blend = blend, .fog = kFog, .lit = lit, .bicubic = bicubic, .shine = shine != 0, .rays = lit && rays},
                     @"world_vertex", @"world_fragment");
            }
        }
        if (rays) {
            plan({.blend = blend == Blend::kTested ? blend : Blend::kReplace, .target = Target::kShine, .lit = true, .corrected = true},
                 @"world_vertex", @"world_lies");
        }
    }

    // Props, characters and the weapon in hand. `seen`: rays say which lights reach them.
    const auto object = [&](PipelineKey key) {
        key.corrected = corrected;
        for (int seen = 0; seen <= (rays && key.lit ? 1 : 0); seen++) {
            key.rays = seen != 0;
            plan(key, @"object_vertex", @"object_fragment");
        }
    };
    for (const Blend blend : {Blend::kTested, Blend::kAlpha}) {
        for (const bool lit : {true, false}) {
            object({.blend = blend, .fog = kFog, .lit = lit, .bicubic = bicubic});
            if (rays) {
                object({.blend = blend, .fog = kFog, .lit = lit, .bicubic = bicubic, .shine = true});
                object({.blend = blend, .fog = kFog, .lit = lit, .bicubic = bicubic, .around = true});
            }
        }
    }
    object({.fog = kFog, .lit = true, .bicubic = bicubic, .skinned = true});
    object({.lit = true, .bicubic = bicubic, .skinned = true});
    if (rays) {
        object({.lit = true, .bicubic = bicubic, .skinned = true, .around = true});
        plan({.blend = Blend::kReplace, .target = Target::kShine, .lit = true, .corrected = true}, @"object_vertex", @"object_lies");
    }
    if (bicubic) {  // (what has no texture)
        object({.fog = kFog, .lit = true});
        object({.fog = kFog, .lit = true, .skinned = true});
        object({.lit = true, .skinned = true});
    }

    // What lies on the level, and what's round it.
    if (NativeBlobShadows() != 0) {
        plan({.blend = Blend::kDarken, .fog = kFog}, @"shadow_vertex", @"shadow_fragment");
        plan({.blend = Blend::kDarken}, @"shadow_vertex", @"shadow_fragment");
    }
    plan({.fog = kFog}, @"sky_vertex", @"sky_fragment");
    if (RealisticWater()) {
        plan({.fog = kFog}, @"water_vertex", @"water_fragment");
        if (rays) {
            plan({.fog = kFog, .rays = true}, @"water_vertex", @"water_fragment");
            plan({.blend = Blend::kReplace, .target = Target::kWater}, @"water_vertex", @"water_lies");
        }
    }

    // Particles, into the picture and the buffer for heavy smoke, and the guns' flashes.
    for (const Target target : {Target::kPicture, Target::kParticles}) {
        const bool buffer = target == Target::kParticles, hdr = FloatPicture();
        const PipelineKey key = {.fog = kFog, .target = target, .bicubic = bicubic};
        const auto particles = [&](Blend blend, NSString* fragment) {
            PipelineKey one = key;
            one.blend = blend;
            plan(one, @"particle_vertex", fragment);
        };
        particles(Blend::kAlpha, @"particle_fragment");
        particles(Blend::kAdd, hdr ? @"particle_added" : @"particle_fragment");
        particles(Blend::kSubtract, hdr && !buffer ? @"particle_taken" : @"particle_fragment");
        if (RealisticEffects()) {
            PipelineKey glow = key;
            glow.blend = Blend::kGlow;
            plan(glow, @"look_vertex", !buffer ? @"look_fragment" : Samples() > 1 ? @"look_soft_ms" : @"look_soft");
            glow.bicubic = false;
            plan(glow, @"shot_vertex", @"shot_fragment");
        }
    }
    if (RealisticEffects()) {
        plan({.blend = Blend::kGlow}, @"flash_vertex", @"flash_fragment");
    }

    if (rays) {
        for (NSString* name in @[ @"rays_skin", @"rays_lights_even", @"rays_around_smaller" ]) {
            PlanKernel(name);
        }
        for (NSString* name in @[ @"rays_lights", @"rays_lights_hand", @"rays_shine", @"rays_around", @"rays_water" ]) {
            PlanRayKernel(name);
        }
    }
}

void SetRayCover(id<MTLRenderCommandEncoder> e, NSString* fragment) {
    static id<MTLRenderPipelineState> state;  // (there's only the one: rays_show)
    static id<MTLIntersectionFunctionTable> holes;
    if (state == nil) {
        __block NSError* error = nil;
        os::RunAside(^{
            WaitForShaders();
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
