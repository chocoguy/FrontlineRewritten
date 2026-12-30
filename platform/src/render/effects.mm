// The effects (effects.h).

#include "effects.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "ahead.h"
#include "color_grade.h"
#include "frontline/platform.h"
#include "frontline/scene.h"
#include "os/os_internal.h"
#include "outputs.h"
#include "perf.h"
#include "picture.h"
#undef BOOL

namespace frontline::render {

extern const char kEffectShaderSource[];

namespace {

id<MTLDepthStencilState> g_fillDepth;  // writes the depth everywhere

[[noreturn]] void Fail(NSString* what, NSError* error) {
    std::fprintf(stderr, "frontline: %s: %s\n", what.UTF8String, error.localizedDescription.UTF8String);
    std::abort();
}

// (Not on the game's threads.)
id<MTLLibrary> Library() {
    static id<MTLLibrary> library;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSError* error = nil;
        library = [Device() newLibraryWithSource:[NSString stringWithUTF8String:kEffectShaderSource] options:nil error:&error];
        if (library == nil) {
            Fail(@"effect shaders", error);
        }
    });
    return library;
}

// A pipeline for one triangle over all of what `like` draws into, made in the background.
// (From a copy: the caller may go on to change it for the next.)
AheadRef Cover(MTLRenderPipelineDescriptor* like, NSString* fragment) {
    MTLRenderPipelineDescriptor* const desc = [like copy];
    return MakeAhead(fragment, ^id {
        NSError* error = nil;
        desc.vertexFunction = [Library() newFunctionWithName:@"blit_vertex"];
        desc.fragmentFunction = [Library() newFunctionWithName:fragment];
        id state = desc.fragmentFunction != nil ? [Device() newRenderPipelineStateWithDescriptor:desc error:&error] : nil;
        if (state == nil) {
            Fail(fragment, error);
        }
        return state;
    });
}

// A descriptor for one over the picture, writing its color.
MTLRenderPipelineDescriptor* OverPicture() {
    MTLRenderPipelineDescriptor* p = [MTLRenderPipelineDescriptor new];
    p.colorAttachments[0].pixelFormat = PictureFormat();
    p.colorAttachments[0].writeMask = MTLColorWriteMaskRed | MTLColorWriteMaskGreen | MTLColorWriteMaskBlue;
    p.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
    p.rasterSampleCount = g_picture.samples;
    return p;
}

void DrawCover(id<MTLRenderCommandEncoder> e, const AheadRef& pipeline, MTLScissorRect scissor) {
    [e setRenderPipelineState:pipeline->Get()];
    [e setDepthStencilState:DepthState(false, false)];
    [e setCullMode:MTLCullModeNone];
    [e setViewport:(MTLViewport){0, 0, (double)g_picture.width, (double)g_picture.height, 0, 1}];
    [e setScissorRect:scissor];
    [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
}

// The particles.
//
// Smoke or spray near the camera blends the whole screen over many times. At
// the console's 640 x 448 that was affordable; at 4K with MSAA each layer is
// some hundred times the samples. So the particles are held until whatever
// comes next (ResolveParticles):
// - Into the picture while they cover little.
// - Into the particle buffer when they cover a lot: 1/g_divisor the picture's
//   size each way and one sample a pixel, with the farthest of the picture's
//   depth under each pixel. The buffer is then laid over the picture when its
//   pass resumes (PassBegan). Smoke is soft, so it loses little; a particle's
//   edge against something in front of it is only as sharp as the buffer.
// The buffer needs the picture's pass stopped, which costs a store and a load of
// all of it. So it's used from more screens covered in cutscenes, where the
// scene is light, than in play, with the weapon in hand to come.
//
// The smoke of the player's own gun has a buffer to itself while it's thick, a smaller
// one: each puff fills much of the view and an automatic's stand there by the dozen, some
// 50 screens of them, worked out live. They're the softest thing there is, where spray's
// droplets and sparks would blur that small. It's nearer than all the rest, so it goes
// over them.
HeldParticles g_held;
uint32_t g_divisor;  // the picture's pixels along a side of a buffer pixel (1: only for what's soft)
bool g_buffered;     // the last frame's went to the buffer
bool g_hazed;        // and its haze to its own
// The buffer is used from this many screens covered, and until they cover less
// than the second (so a scene near the line doesn't flicker between the two). So for kSoftFrom.
constexpr double kBufferFrom[2] = {11.8, 4.7};  // [with the weapon in hand to come]
constexpr double kBufferUntil = 0.7;            // (times the above)
// Blasts of ours always are, unless they're too small to matter: there the scene's
// depth can be read, so they fade out at a wall and aren't cut off by it.
constexpr double kSoftFrom = 0.08;
// The haze's is used from this many screens of it, and is about this many lines high.
constexpr double kHazeFrom = 4.0;
constexpr uint32_t kHazeLines = 360;

struct ParticleBuffer {
    uint32_t divisor;
    id<MTLTexture> color, depth;
    MTLScissorRect rect;
    bool waits, subtracts;  // it's to go over the picture when its pass resumes
};
ParticleBuffer g_smoke, g_haze;
AheadRef g_smokeDepthPipeline, g_smokeOver, g_smokeSubtract;

// FRONTLINE_PARTICLES, for measuring and comparing: off (not drawn), alternate
// (only every other second of FRONTLINE_PERF's), full (always into the
// picture), buffer (always into the buffer), compare (the two on alternate
// seconds), haze (thick haze into its own buffer only on alternate seconds).
enum { kAuto, kOff, kAlternate, kFull, kBuffer, kCompare, kHaze };
int g_mode;
bool g_otherSecond;

// The fragment shader's ParticleUniforms (effect_shader.cpp).
struct SmokeUniforms {
    uint32_t divisor, negative;
    float size[2];
};

void Make(ParticleBuffer& b, uint32_t divisor) {
    if (b.color != nil) {
        return;
    }
    const uint32_t d = b.divisor = divisor;
    MTLTextureDescriptor* desc =
        [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float
                                                           width:(g_picture.width + d - 1) / d
                                                          height:(g_picture.height + d - 1) / d
                                                       mipmapped:NO];
    desc.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    desc.storageMode = MTLStorageModePrivate;
    b.color = [Device() newTextureWithDescriptor:desc];
    desc.pixelFormat = MTLPixelFormatDepth32Float;
    desc.usage = MTLTextureUsageRenderTarget;
    desc.storageMode = MTLStorageModeMemoryless;  // made and used within its pass
    b.depth = [Device() newTextureWithDescriptor:desc];
    if (g_fillDepth == nil) {
        g_fillDepth = DepthState(false, true);
    }
}

void PlanSmoke() {
    MTLRenderPipelineDescriptor* p = [MTLRenderPipelineDescriptor new];
    p.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA16Float;
    p.colorAttachments[0].writeMask = MTLColorWriteMaskNone;
    p.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
    g_smokeDepthPipeline = Cover(p, g_picture.samples > 1 ? @"particle_depth_ms" : @"particle_depth");
    // Over the picture: what the particles add, plus the picture by what they let through.
    p = OverPicture();
    auto* att = p.colorAttachments[0];
    att.blendingEnabled = YES;
    att.sourceRGBBlendFactor = MTLBlendFactorOne;
    att.destinationRGBBlendFactor = MTLBlendFactorSourceAlpha;
    att.blendingEnabled = !FloatPicture();  // (there the shaders do it: nothing else stops at white, or at 0)
    g_smokeOver = Cover(p, FloatPicture() ? @"particle_over" : @"particle_composite");
    // (A fragment's color is clamped to 0..1 before it's blended into the
    // picture, so what the particles take away is subtracted by a second draw.)
    att.destinationRGBBlendFactor = MTLBlendFactorOne;
    att.rgbBlendOperation = MTLBlendOperationReverseSubtract;
    g_smokeSubtract = Cover(p, FloatPicture() ? @"particle_take" : @"particle_composite");
}

SmokeUniforms UniformsFor(const ParticleBuffer& b) {
    return {b.divisor, 0, {(float)(b.color.width * b.divisor), (float)(b.color.height * b.divisor)}};
}

// Lays a particle buffer over the picture.
void DrawBuffer(id<MTLRenderCommandEncoder> e, ParticleBuffer& b) {
    b.waits = false;
    SmokeUniforms u = UniformsFor(b);
    [e setFragmentTexture:b.color atIndex:0];
    [e setFragmentBytes:&u length:sizeof(u) atIndex:0];
    DrawCover(e, g_smokeOver, b.rect);
    if (b.subtracts) {
        u.negative = 1;
        [e setFragmentBytes:&u length:sizeof(u) atIndex:0];
        DrawCover(e, g_smokeSubtract, b.rect);
    }
}

// FRONTLINE_PARTICLE_REPEAT=<n>: they're drawn n times, to measure heavy smoke
// on a scene that has little (the picture is wrong).
uint32_t Repeat() {
    static const uint32_t repeat = [] {
        const char* n = std::getenv("FRONTLINE_PARTICLE_REPEAT");
        return n != nullptr ? (uint32_t)std::max(std::atoi(n), 1) : 1u;
    }();
    return repeat;
}

// FRONTLINE_PERF: the GPU's count of the samples the particles pass, eight
// bytes a scope in the command buffer's g_visibility. A scope drawn into the
// particle buffer counts its pixels, each worth g_worth of the picture's samples.
constexpr uint32_t kSlots = 32;
id<MTLBuffer> g_visibility;
uint32_t g_slots;
uint32_t g_worth[kSlots];

bool StartCounting(id<MTLRenderCommandEncoder> e, uint32_t worth) {
    if (!g_perf.on || g_visibility == nil || g_slots >= kSlots) {
        return false;
    }
    g_worth[g_slots] = worth;
    [e setVisibilityResultMode:MTLVisibilityResultModeCounting offset:8 * g_slots++];
    return true;
}

// Ambient occlusion (the Ambient occlusion setting; effect_shader.cpp
// ao_fragment): the level's world is baked vertex color, flat where things meet
// the ground and in corners. Once a frame, when the solid scene is drawn,
// nothing see-through yet and the weapon in hand still to come, the picture's
// pass stops as it does for the particle buffer; the occlusion is worked out
// from its depth at half size and smoothed; and the pass resumes with it
// multiplied into the color (PassBegan).
// - FRONTLINE_AO=show draws the occlusion alone; =alternate has it only every
//   other second of FRONTLINE_PERF's. FRONTLINE_AO_RADIUS (world units),
//   FRONTLINE_AO_STRENGTH (0..1) and FRONTLINE_AO_REACH (world units) tune it.
struct AoUniforms {
    float proj[4];
    float depth[4];
    float rect[4];
    float fog[4];
    float shape[4];
    float size[4];
};
bool g_ao, g_aoShow, g_aoAlternate;
float g_aoRadius = 0.9f, g_aoStrength = 0.8f, g_aoReach = 60.0f;
id<MTLTexture> g_aoRaw, g_aoSmooth;
AheadRef g_aoPipeline, g_aoBlur, g_aoOver;
AoUniforms g_aoUniforms;
MTLScissorRect g_aoRect;
uint32_t g_aoFrame = ~0u;  // the frame that has its occlusion
bool g_aoWaits;            // it's to go over the picture when its pass resumes

void MakeAo() {
    if (g_aoRaw != nil) {
        return;
    }
    MTLTextureDescriptor* desc =
        [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRG16Float
                                                           width:(g_picture.width + 1) / 2
                                                          height:(g_picture.height + 1) / 2
                                                       mipmapped:NO];
    desc.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    desc.storageMode = MTLStorageModePrivate;
    g_aoRaw = [Device() newTextureWithDescriptor:desc];
    desc.pixelFormat = MTLPixelFormatR8Unorm;
    g_aoSmooth = [Device() newTextureWithDescriptor:desc];
}

void PlanAo() {
    MTLRenderPipelineDescriptor* p = [MTLRenderPipelineDescriptor new];
    p.colorAttachments[0].pixelFormat = MTLPixelFormatRG16Float;
    g_aoPipeline = Cover(p, g_picture.samples > 1 ? @"ao_fragment_ms" : @"ao_fragment");
    p = [MTLRenderPipelineDescriptor new];
    p.colorAttachments[0].pixelFormat = MTLPixelFormatR8Unorm;
    g_aoBlur = Cover(p, @"ao_blur");
    // Over the picture: its color times what stays lit (or, shown alone, instead of it).
    p = OverPicture();
    if (!g_aoShow) {
        auto* att = p.colorAttachments[0];
        att.blendingEnabled = YES;
        att.sourceRGBBlendFactor = MTLBlendFactorZero;
        att.destinationRGBBlendFactor = MTLBlendFactorSourceColor;
    }
    g_aoOver = Cover(p, @"ao_composite");
}

// The color palette (color_grade.h): once a frame, the 3D picture is graded in
// its pass, by a triangle over it that reads its color where it is
// (effect_shader.cpp grade_fragment). It comes before the frame's first 2D
// after its 3D, so the HUD, text, fades and overlays stay as they were, or as
// it's shown if none came (a cutscene's frames have no 2D).
// - Only for a grade that changes something: D-Day and the menus have none.
// FRONTLINE_GRADE=split grades only the right half; =alternate only every other
// second of FRONTLINE_PERF's; =0 not at all (to compare, tools/grade_survey.py).
bool g_gradeSplit, g_gradeAlternate, g_gradeOff;
bool g_gradePending;  // 3D since the frame's grade, or its start
bool g_gradeDone;     // graded; 3D drawn after it stays ungraded
AheadRef g_grade;

float Tuned(const char* name, float value) {
    const char* set = std::getenv(name);
    return set != nullptr ? (float)std::atof(set) : value;
}

}  // namespace

void SetUpEffects() {
    static bool read;
    if (!read) {
        read = true;
        if (const char* particles = std::getenv("FRONTLINE_PARTICLES")) {
            static const char* const kNames[] = {"auto", "off", "alternate", "full", "buffer", "compare", "haze"};
            for (int i = 0; i < 7; i++) {
                if (std::strcmp(particles, kNames[i]) == 0) {
                    g_mode = i;
                }
            }
        }
        if (const char* ao = std::getenv("FRONTLINE_AO")) {
            g_aoAlternate = std::strcmp(ao, "alternate") == 0;
            g_aoShow = std::strcmp(ao, "show") == 0;
        }
        if (const char* grade = std::getenv("FRONTLINE_GRADE")) {
            g_gradeSplit = std::strcmp(grade, "split") == 0;
            g_gradeAlternate = std::strcmp(grade, "alternate") == 0;
            g_gradeOff = std::strcmp(grade, "0") == 0;
        }
        g_aoRadius = Tuned("FRONTLINE_AO_RADIUS", g_aoRadius);
        g_aoStrength = Tuned("FRONTLINE_AO_STRENGTH", g_aoStrength);
        g_aoReach = Tuned("FRONTLINE_AO_REACH", g_aoReach);
    }
    g_ao = AmbientOcclusion();
    g_divisor = 1;
    if (FastSmoke()) {
        // Two thirds of the way from the picture's size to the console's: 594
        // lines at 1080p, 792 at 1440p and 4K, and none at 720p. (At a quarter
        // of 4K, spray's droplets were plainly blurred.)
        const char* divisor = std::getenv("FRONTLINE_PARTICLE_DIVISOR");
        g_divisor =
            divisor != nullptr ? (uint32_t)std::atoi(divisor) : (uint32_t)std::lround(g_picture.scale / 1.5f);
        g_divisor = std::clamp(g_divisor, 1u, 4u);
    }
    PlanSmoke();
    if (g_ao) {
        PlanAo();
    }
    if (!Mode1999()) {
        g_grade = Cover(OverPicture(), @"grade_fragment");
    }
}

void ForgetEffects() {
    g_smoke = g_haze = {};
    g_aoRaw = g_aoSmooth = nil;
    g_smokeDepthPipeline = g_smokeOver = g_smokeSubtract = nullptr;
    g_aoPipeline = g_aoBlur = g_aoOver = g_grade = nullptr;
}

void ResetEffects() {
    g_held = {};
    g_smoke.waits = g_haze.waits = g_aoWaits = false;
    g_gradePending = g_gradeDone = false;
}

void PassBegan() {
    if (g_aoWaits) {
        g_aoWaits = false;
        [g_picture.encoder setFragmentTexture:g_aoSmooth atIndex:0];
        [g_picture.encoder setFragmentBytes:&g_aoUniforms length:sizeof(g_aoUniforms) atIndex:0];
        DrawCover(g_picture.encoder, g_aoOver, g_aoRect);
    }
    for (ParticleBuffer* b : {&g_smoke, &g_haze}) {
        if (b->waits) {
            DrawBuffer(g_picture.encoder, *b);
        }
    }
}

bool ResultsWait() { return g_smoke.waits || g_haze.waits || g_aoWaits; }

bool FastSmokeOn() { return g_divisor > 1; }

void HoldParticles(const HeldParticles& particles) {
    g_perf.systems += particles.systems;
    g_perf.particles += particles.particles;
    if (g_mode == kOff || (g_mode == kAlternate && g_otherSecond)) {
        return;
    }
    g_held = particles;
}

// Draws `those` into a buffer, with the picture's pass ended.
static void Fill(ParticleBuffer& b, const HeldParticles& held, Those those) {
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = b.color;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1);  // nothing added, everything shows
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    pass.depthAttachment.texture = b.depth;
    pass.depthAttachment.loadAction = MTLLoadActionDontCare;
    pass.depthAttachment.storeAction = MTLStoreActionDontCare;
    if (g_perf.on) {
        pass.visibilityResultBuffer = g_visibility;
    }
    id<MTLRenderCommandEncoder> e = [g_picture.commands renderCommandEncoderWithDescriptor:pass];
    [e setFrontFacingWinding:MTLWindingClockwise];
    const SmokeUniforms u = UniformsFor(b);
    [e setRenderPipelineState:g_smokeDepthPipeline->Get()];
    [e setDepthStencilState:g_fillDepth];
    [e setFragmentTexture:g_picture.depth atIndex:0];
    [e setFragmentBytes:&u length:sizeof(u) atIndex:0];
    [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    StartCounting(e, b.divisor * b.divisor * g_picture.samples);
    held.draw(e, b.divisor, Repeat(), those);
    [e endEncoding];
    // Over the picture: the rectangle the particles lie in, and a buffer pixel
    // more each way for the smoothing.
    const NSUInteger pad = b.divisor;
    const MTLScissorRect& s = held.scissor;
    const NSUInteger x0 = s.x > pad ? s.x - pad : 0, y0 = s.y > pad ? s.y - pad : 0;
    const NSUInteger x1 = std::min<NSUInteger>(s.x + s.width + pad, g_picture.width);
    const NSUInteger y1 = std::min<NSUInteger>(s.y + s.height + pad, g_picture.height);
    b.rect = {x0, y0, x1 - x0, y1 - y0};
    b.subtracts = held.subtracts && those != Those::kHaze;
    b.waits = true;
}

void ResolveParticles(bool weaponNext) {
    if (g_held.draw == nil) {
        return;
    }
    const HeldParticles held = g_held;
    g_held = {};
    const double picture = (double)g_picture.width * g_picture.height;
    const bool without = g_mode == kFull || (g_mode == kCompare && !g_otherSecond) || (g_mode == kHaze && g_otherSecond);
    const bool haze = g_divisor > 1 && !without &&
                      held.hazeDrawn / picture >= kHazeFrom * (g_hazed ? kBufferUntil : 1.0);
    g_hazed = haze;
    const double screens = (held.pixels - (haze ? held.haze : 0.0)) * Repeat() / picture;
    bool buffer = g_divisor > 1;
    switch (g_mode) {
    case kFull:
        buffer = false;
        break;
    case kBuffer:
        buffer = true;
        break;
    case kCompare:
        buffer = buffer && g_otherSecond;
        break;
    default: {
        const double enough = g_buffered ? kBufferUntil : 1.0;
        buffer = (buffer && screens >= kBufferFrom[weaponNext] * enough) || (held.soft && screens >= kSoftFrom * enough);
        break;
    }
    }
    g_buffered = buffer;
    g_perf.screens += held.pixels * Repeat() / picture;
    g_perf.buffered += buffer || haze ? 1 : 0;
    const Those rest = haze ? Those::kRest : Those::kAll;
    BeginPass();
    Drew3D();
    if (!buffer) {
        const bool counting = StartCounting(g_picture.encoder, 1);
        held.draw(g_picture.encoder, 0, Repeat(), rest);
        if (counting) {
            [g_picture.encoder setVisibilityResultMode:MTLVisibilityResultModeDisabled offset:0];
        }
        if (!haze) {
            return;
        }
    }
    EndPass();
    if (buffer) {
        Make(g_smoke, g_divisor);
        Fill(g_smoke, held, rest);
    }
    if (haze) {
        Make(g_haze, std::clamp((g_picture.height + kHazeLines / 2) / kHazeLines, g_divisor, 8u));
        Fill(g_haze, held, Those::kHaze);
    }
}

void OccludeScene() {
    if (InOtherView()) {
        return;
    }
    // Only a scene in perspective, drawn in this frame's pass.
    const View& v = g_view;
    MTLViewport viewport;
    if (!g_ao || (g_aoAlternate && g_otherSecond) || g_aoFrame == FrameNumber() || g_picture.encoder == nil ||
        v.projection[0] != 0.0f || !ViewRect(&viewport, &g_aoRect) || !(viewport.width > 0) ||
        !(viewport.height > 0)) {
        return;
    }
    g_aoFrame = FrameNumber();
    MakeAo();
    AoUniforms& u = g_aoUniforms;
    u = {{v.projection[1], v.projection[2], v.projection[3], v.projection[4]},
         {v.projection[5], v.projection[6], 0.0f, 1.0f},
         {(float)viewport.originX, (float)viewport.originY, (float)viewport.width, (float)viewport.height},
         {v.fog[0], v.fog[1], v.fog[2], v.fog[3]},
         {g_aoRadius, g_aoStrength, g_aoReach, (float)v.fogType},
         {(float)g_picture.width, (float)g_picture.height, 0.0f, 0.0f}};
    EndPass();
    for (int step = 0; step < 2; step++) {
        MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = step == 0 ? g_aoRaw : g_aoSmooth;
        pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> e = [g_picture.commands renderCommandEncoderWithDescriptor:pass];
        [e setRenderPipelineState:(step == 0 ? g_aoPipeline : g_aoBlur)->Get()];
        [e setFragmentTexture:step == 0 ? g_picture.depth : g_aoRaw atIndex:0];
        [e setFragmentBytes:&u length:sizeof(u) atIndex:0];
        [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [e endEncoding];
    }
    g_aoWaits = true;
}

void Drew3D() {
    g_gradePending = true;
    g_perf.gradeLate += g_gradeDone ? 1 : 0;
}

bool GradePending() { return g_gradePending; }

void GradePicture() {
    Grade grade;
    if (!g_gradePending) {
        return;
    }
    g_gradePending = false;
    if (g_gradeDone || g_gradeOff || Mode1999() || (g_gradeAlternate && g_otherSecond) || !CurrentGrade(&grade)) {
        return;
    }
    g_gradeDone = true;
    g_perf.grades++;
    const GradeUniforms u = MakeGradeUniforms(grade, g_gradeSplit || GradeCompare() ? g_picture.width * 0.5f : 0.0f);
    [g_picture.encoder setFragmentBytes:&u length:sizeof(u) atIndex:0];
    DrawCover(g_picture.encoder, g_grade, {0, 0, g_picture.width, g_picture.height});
}

void FrameEnded() {
    g_perf.gradeMissed += g_gradePending && !g_gradeDone ? 1 : 0;
    g_gradePending = g_gradeDone = false;
}

void SecondPassed() { g_otherSecond = !g_otherSecond; }

id<MTLBuffer> VisibilityBuffer() {
    if (g_visibility == nil) {
        g_visibility = [Device() newBufferWithLength:kSlots * 8 options:MTLResourceStorageModeShared];
        g_slots = 0;
    }
    return g_visibility;
}

void (^VisibilityDone())(void) {
    id<MTLBuffer> visibility = g_visibility;
    const uint32_t slots = g_slots;
    struct {
        uint32_t of[kSlots];
    } worth;
    std::memcpy(worth.of, g_worth, sizeof(worth.of));
    g_visibility = nil;
    return ^{
        const uint64_t* passed = static_cast<const uint64_t*>(visibility.contents);
        for (uint32_t i = 0; i < slots; i++) {
            g_perf.particleSamples.fetch_add(passed[i] * worth.of[i], std::memory_order_relaxed);
        }
    };
}

}  // namespace frontline::render

extern "C" void NativeSolidDone(void) { frontline::render::OccludeScene(); }
