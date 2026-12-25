// What a frame leaves besides its picture (outputs.h).

#include "outputs.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "frontline/scene.h"
#include "geometry.h"
#include "objects.h"
#include "os/os_internal.h"
#include "picture.h"
#include "rays.h"
#include "scene_gpu.h"
#undef BOOL

namespace frontline::render {

extern const char kOutputShaderSource[];

const uint32_t kSunSize = 2048;

const Wanted& Wants() {
    static const Wanted wanted = [] {
        Wanted w = {};
        auto set = [](const char* name) {
            const char* value = std::getenv(name);
            return value != nullptr ? value : "";
        };
        const char *outputs = set("FRONTLINE_SCENE_OUTPUTS"), *show = set("FRONTLINE_SCENE_VIEW");
        w.floatColor = std::strcmp(set("FRONTLINE_SCENE_FORMAT"), "rgba16f") == 0;
        w.check = (float)std::atof(set("FRONTLINE_MOTION_CHECK"));
        static constexpr const char* kNames[] = {"", "motion", "ids", "depth", "ui", "sun", "lit", "rays", "raydiff"};
        for (int i = 1; i < 9; i++) {
            if (std::strcmp(show, kNames[i]) == 0) {
                w.show = (Show)i;
            }
        }
        w.layerCheck = std::atoi(set("FRONTLINE_LAYER_CHECK")) != 0;
        w.ids = w.check != 0 || w.show == Show::kIds || std::strstr(outputs, "ids") != nullptr;
        w.sun = w.show == Show::kSun || w.show == Show::kLit || std::strstr(outputs, "sun") != nullptr;
        w.layer = w.check != 0 || w.layerCheck || w.show == Show::kLayer || std::strstr(outputs, "ui") != nullptr || RaysShown();
        w.motion = w.ids || w.show == Show::kMotion || w.show == Show::kDepth || w.show == Show::kLit ||
                   RaysShown() || std::strstr(outputs, "motion") != nullptr;
        return w;
    }();
    return wanted;
}

namespace {

id<MTLLibrary> g_library;
id<MTLRenderCommandEncoder> g_encoder;  // the layer's or the light's pass, if one's open

// The HUD's layer.
id<MTLTexture> g_layer, g_layerSamples;
id<MTLRenderPipelineState> g_layerOver;
bool g_layerDrawn;     // this frame's has something in it
bool g_layerLeftOver;  // the last frame's has, which the picture goes on from

// The key light's view.
bool g_otherView, g_sunDrawn;
id<MTLTexture> g_sun;
float g_sunView[3][4], g_sunProj[4][4];

// The motion.
struct SeenView {
    float camera[3][4];
    float proj[8];
    float rect[4];
};
std::vector<SeenView> g_views, g_lastViews;
id<MTLTexture> g_motion, g_ids, g_depth;
id<MTLRenderPipelineState> g_finish;

// FRONTLINE_MOTION_CHECK.
struct Counts {
    uint32_t pixels[2], moved[2], still[2];
};
id<MTLTexture> g_lastPicture;
id<MTLComputePipelineState> g_checkPipeline;
bool g_haveLast;
uint32_t g_checked, g_cuts;

id<MTLTexture> Make(MTLPixelFormat format, uint32_t width, uint32_t height, uint32_t samples = 1) {
    MTLTextureDescriptor* desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                                                    width:width
                                                                                   height:height
                                                                                mipmapped:NO];
    if (samples > 1) {
        desc.textureType = MTLTextureType2DMultisample;
        desc.sampleCount = samples;
    }
    desc.usage = MTLTextureUsageRenderTarget | (samples > 1 ? 0 : MTLTextureUsageShaderRead);
    desc.storageMode = MTLStorageModePrivate;
    return [Device() newTextureWithDescriptor:desc];
}

[[noreturn]] void Fail(NSString* what, NSError* error) {
    std::fprintf(stderr, "frontline: %s: %s\n", what.UTF8String, error.localizedDescription.UTF8String);
    std::abort();
}

id<MTLLibrary> Library() {
    if (g_library == nil) {
        os::RunAside(^{
            NSError* error = nil;
            g_library = [Device() newLibraryWithSource:[NSString stringWithUTF8String:kOutputShaderSource]
                                               options:nil
                                                 error:&error];
            if (g_library == nil) {
                Fail(@"output shaders", error);
            }
        });
    }
    return g_library;
}

id<MTLRenderPipelineState> Cover(MTLRenderPipelineDescriptor* desc, NSString* fragment) {
    id<MTLLibrary> library = Library();
    __block id<MTLRenderPipelineState> state = nil;
    os::RunAside(^{
        NSError* error = nil;
        desc.vertexFunction = [library newFunctionWithName:@"cover_vertex"];
        desc.fragmentFunction = [library newFunctionWithName:fragment];
        state = [Device() newRenderPipelineStateWithDescriptor:desc error:&error];
        if (state == nil) {
            Fail(fragment, error);
        }
    });
    return state;
}

void DrawCover(id<MTLRenderCommandEncoder> e, uint32_t width, uint32_t height) {
    [e setCullMode:MTLCullModeNone];
    [e setViewport:(MTLViewport){0, 0, (double)width, (double)height, 0, 1}];
    [e setScissorRect:(MTLScissorRect){0, 0, width, height}];
    [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
}

bool SameView(const SeenView& a, const SeenView& b) { return std::memcmp(&a, &b, sizeof(SeenView)) == 0; }

// The camera's motion into the whole picture, then what moved besides.
void MakeMotion() {
    const Picture& p = g_picture;
    if (g_motion == nil) {
        g_motion = Make(MTLPixelFormatRG16Float, p.width, p.height);
        g_depth = Make(MTLPixelFormatDepth32Float, p.width, p.height);
        if (Wants().ids) {
            g_ids = Make(MTLPixelFormatR32Uint, p.width, p.height);
        }
    }
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = g_motion;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    if (g_ids != nil) {
        pass.colorAttachments[1].texture = g_ids;
        pass.colorAttachments[1].loadAction = MTLLoadActionClear;
        pass.colorAttachments[1].storeAction = MTLStoreActionStore;
    }
    pass.depthAttachment.texture = g_depth;
    pass.depthAttachment.loadAction = MTLLoadActionClear;
    pass.depthAttachment.clearDepth = 1.0;
    pass.depthAttachment.storeAction = MTLStoreActionStore;
    // With MSAA the picture's first sample stands for a pixel, whose depth this
    // takes. It isn't at the pixel's middle, where this pass samples: what's
    // drawn is moved by as much.
    MTLSamplePosition first = {0.5f, 0.5f};
    if (p.samples > 1) {
        MTLSamplePosition all[8];
        [Device() getDefaultSamplePositions:all count:p.samples];
        first = all[0];
    }
    id<MTLRenderCommandEncoder> e = [p.commands renderCommandEncoderWithDescriptor:pass];
    [e setFrontFacingWinding:MTLWindingClockwise];

    std::vector<MotionView> rows(std::max<size_t>(g_views.size(), 1));
    bool cut[16];
    std::fill(std::begin(cut), std::end(cut), true);
    for (size_t i = 0; i < g_views.size(); i++) {
        const SeenView& now = g_views[i];
        cut[i] = i >= g_lastViews.size() || g_views.size() != g_lastViews.size() ||
                 IsCut(g_lastViews[i].camera, now.camera);
        const SeenView& last = cut[i] ? now : g_lastViews[i];
        MotionView& row = rows[i];
        Between(now.camera, last.camera, row.toLast);
        std::memcpy(row.proj, now.proj, sizeof(row.proj));
        std::memcpy(row.lastProj, last.proj, sizeof(row.lastProj));
        std::memcpy(row.rect, now.rect, sizeof(row.rect));
        std::memcpy(row.lastRect, last.rect, sizeof(row.lastRect));
        g_cuts += cut[i] ? 1 : 0;
    }
    uint32_t viewsAt;
    id<MTLBuffer> views = Upload(rows.data(), (uint32_t)(rows.size() * sizeof(MotionView)), &viewsAt);
    [e setRenderPipelineState:ScenePipeline({.blend = Blend::kReplace, .target = Target::kMotion}, @"motion_cover",
                                            p.samples > 1 ? @"motion_camera_ms" : @"motion_camera")];
    [e setDepthStencilState:DepthState(false, true)];
    [e setCullMode:MTLCullModeNone];
    [e setFragmentTexture:p.depth atIndex:0];
    for (size_t i = 0; i < g_views.size(); i++) {
        const float* r = rows[i].rect;
        const uint32_t x0 = (uint32_t)std::clamp(r[0], 0.0f, (float)p.width);
        const uint32_t y0 = (uint32_t)std::clamp(r[1], 0.0f, (float)p.height);
        const uint32_t x1 = (uint32_t)std::clamp(r[0] + r[2] + 0.5f, 0.0f, (float)p.width);
        const uint32_t y1 = (uint32_t)std::clamp(r[1] + r[3] + 0.5f, 0.0f, (float)p.height);
        if (x1 <= x0 || y1 <= y0) {
            continue;
        }
        [e setScissorRect:(MTLScissorRect){x0, y0, x1 - x0, y1 - y0}];
        [e setFragmentBuffer:views offset:viewsAt + i * sizeof(MotionView) atIndex:0];
        [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    }
    [e setScissorRect:(MTLScissorRect){0, 0, p.width, p.height}];
    [e setDepthStencilState:DepthState(false, false)];  // (the shader looks at the picture's)
    if (!g_views.empty()) {
        DrawMotion({e, views, viewsAt, cut, {0.5f - first.x, 0.5f - first.y}, Wants().ids});
    }
    [e endEncoding];
}

// FRONTLINE_LAYER_CHECK: the picture before the frame's HUD.
id<MTLTexture> g_beforeHud;
id<MTLComputePipelineState> g_layerCheck;
bool g_keptBefore;

id<MTLComputePipelineState> Kernel(NSString* name) {
    NSError* error = nil;
    id<MTLComputePipelineState> state =
        [Device() newComputePipelineStateWithFunction:[Library() newFunctionWithName:name] error:&error];
    if (state == nil) {
        Fail(name, error);
    }
    return state;
}

void CheckLayer() {
    if (!g_keptBefore) {
        return;
    }
    g_keptBefore = false;
    if (g_layerCheck == nil) {
        g_layerCheck = Kernel(@"check_layer");
    }
    static uint32_t frames, sum[4], most;  // (the completion handlers')
    id<MTLBuffer> counts = [Device() newBufferWithLength:5 * 4 options:MTLResourceStorageModeShared];
    id<MTLComputeCommandEncoder> e = [g_picture.commands computeCommandEncoder];
    [e setComputePipelineState:g_layerCheck];
    [e setTexture:g_beforeHud atIndex:0];
    [e setTexture:g_layer atIndex:1];
    [e setTexture:g_picture.color atIndex:2];
    [e setBuffer:counts offset:0 atIndex:0];
    [e dispatchThreads:MTLSizeMake(g_picture.width, g_picture.height, 1) threadsPerThreadgroup:MTLSizeMake(16, 16, 1)];
    [e endEncoding];
    [g_picture.commands addCompletedHandler:^(id<MTLCommandBuffer>) {
        const uint32_t* c = static_cast<const uint32_t*>(counts.contents);
        for (int i = 0; i < 4; i++) {
            sum[i] += c[i];
        }
        most = std::max(most, c[4]);
        if (++frames % 60 == 0) {
            std::fprintf(stderr,
                         "[layer] frame %u: a frame has %u pixels of HUD, %u of them partly seen through; %u differ, "
                         "%u by more than 8, at most %u\n",
                         frames, sum[0] / 60, sum[1] / 60, sum[2] / 60, sum[3] / 60, most);
            std::fill(std::begin(sum), std::end(sum), 0u);
            most = 0;
        }
    }];
}

void CheckMotion() {
    const Picture& p = g_picture;
    if (g_lastPicture == nil) {
        g_lastPicture = Make(PictureFormat(), p.width, p.height);
        g_checkPipeline = Kernel(@"check_motion");
    }
    static Counts sum;  // (the completion handlers', which come one at a time)
    if (g_haveLast && !g_views.empty() && !g_lastViews.empty()) {
        id<MTLBuffer> counts = [Device() newBufferWithLength:sizeof(Counts) options:MTLResourceStorageModeShared];
        id<MTLComputeCommandEncoder> e = [p.commands computeCommandEncoder];
        [e setComputePipelineState:g_checkPipeline];
        [e setTexture:p.color atIndex:0];
        [e setTexture:g_lastPicture atIndex:1];
        [e setTexture:g_motion atIndex:2];
        [e setTexture:g_ids atIndex:3];
        [e setBuffer:counts offset:0 atIndex:0];
        [e setBytes:&Wants().check length:4 atIndex:1];
        [e dispatchThreads:MTLSizeMake(p.width, p.height, 1) threadsPerThreadgroup:MTLSizeMake(16, 16, 1)];
        [e endEncoding];
        const bool print = ++g_checked % 60 == 0;
        const uint32_t checked = g_checked, cuts = g_cuts;
        [p.commands addCompletedHandler:^(id<MTLCommandBuffer>) {
            const Counts* c = static_cast<const Counts*>(counts.contents);
            for (int k = 0; k < 2; k++) {
                sum.pixels[k] += c->pixels[k], sum.moved[k] += c->moved[k], sum.still[k] += c->still[k];
            }
            if (print) {
                auto share = [](uint32_t part, uint32_t of) { return of != 0 ? 100.0 * part / of : 0.0; };
                std::fprintf(stderr,
                             "[motion] frame %u: off after the move %.2f%% of the level, %.2f%% of things (%.1f%% of "
                             "the picture); without it %.2f%%, %.2f%% | %u cuts\n",
                             checked, share(sum.moved[0], sum.pixels[0]), share(sum.moved[1], sum.pixels[1]),
                             share(sum.pixels[1], sum.pixels[0] + sum.pixels[1]), share(sum.still[0], sum.pixels[0]),
                             share(sum.still[1], sum.pixels[1]), cuts);
                sum = {};
            }
        }];
    }
    id<MTLBlitCommandEncoder> blit = [p.commands blitCommandEncoder];
    [blit copyFromTexture:p.color toTexture:g_lastPicture];
    [blit endEncoding];
    g_haveLast = true;
}

// The finish_fragment's FinishUniforms (output_shader.cpp).
struct FinishUniforms {
    float toLight[3][4];
    float proj[4], depth[4], rect[4];
    uint32_t layer, pad[3];
};

FinishUniforms UniformsForFinish() {
    FinishUniforms u = {};
    u.layer = g_layerDrawn ? 1 : 0;
    // (The frame's views are the last's by now: MakeOutputs.)
    if (!g_lastViews.empty()) {
        const SeenView& v = g_lastViews[0];
        std::memcpy(u.proj, &v.proj[1], sizeof(u.proj));
        std::memcpy(u.depth, &v.proj[5], 8);
        std::memcpy(u.rect, v.rect, sizeof(u.rect));
        float eye[3][4];
        Between(v.camera, g_sunView, eye);
        const float(*m)[4] = g_sunProj;
        for (int i = 0; i < 4; i++) {
            const float one = i == 3 ? 1.0f : 0.0f;
            u.toLight[0][i] = 0.5f * (m[0][0] * eye[0][i] + (m[0][3] + 1.0f) * one);
            u.toLight[1][i] = 0.5f * ((1.0f - m[1][3]) * one - m[1][1] * eye[1][i]);
            u.toLight[2][i] = m[2][2] * eye[2][i] + (m[2][3] + 1.0f) * one;
        }
    }
    return u;
}

}  // namespace

bool OutputPassOpen() { return g_encoder != nil; }

void EndOutputPasses() {
    [g_encoder endEncoding];
    g_encoder = nil;
}

id<MTLRenderCommandEncoder> OpenLayer() {
    if (g_encoder != nil) {
        return g_encoder;
    }
    EndPass();
    const Picture& p = g_picture;
    if (g_layer == nil) {
        g_layer = Make(MTLPixelFormatRGBA8Unorm, p.width, p.height);
        if (p.samples > 1) {
            g_layerSamples = Make(MTLPixelFormatRGBA8Unorm, p.width, p.height, p.samples);
        }
    }
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    auto* color = pass.colorAttachments[0];
    color.texture = p.samples > 1 ? g_layerSamples : g_layer;
    color.resolveTexture = p.samples > 1 ? g_layer : nil;
    // (Stored for more: split screen has a pass a player.)
    color.storeAction = p.samples > 1 ? MTLStoreActionStoreAndMultisampleResolve : MTLStoreActionStore;
    color.loadAction = g_layerDrawn ? MTLLoadActionLoad : MTLLoadActionClear;
    color.clearColor = MTLClearColorMake(0, 0, 0, 0);
    g_layerDrawn = true;
    g_encoder = [p.commands renderCommandEncoderWithDescriptor:pass];
    [g_encoder setFrontFacingWinding:MTLWindingClockwise];
    return g_encoder;
}

void KeepBeforeHud() {
    if (g_keptBefore) {
        return;
    }
    g_keptBefore = true;
    ResolveParticles(false);
    BeginPass();
    GradePicture();
    EndPass();
    if (g_beforeHud == nil) {
        g_beforeHud = Make(PictureFormat(), g_picture.width, g_picture.height);
    }
    id<MTLBlitCommandEncoder> blit = [g_picture.commands blitCommandEncoder];
    [blit copyFromTexture:g_picture.color toTexture:g_beforeHud];
    [blit endEncoding];
}

void PutLastLayer(id<MTLRenderCommandEncoder> encoder) {
    if (!g_layerLeftOver) {
        return;
    }
    g_layerLeftOver = false;
    if (g_layerOver == nil) {
        MTLRenderPipelineDescriptor* desc = [MTLRenderPipelineDescriptor new];
        auto* att = desc.colorAttachments[0];
        att.pixelFormat = PictureFormat();
        att.writeMask = MTLColorWriteMaskRed | MTLColorWriteMaskGreen | MTLColorWriteMaskBlue;
        att.blendingEnabled = YES;
        att.sourceRGBBlendFactor = MTLBlendFactorOne;
        att.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        desc.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
        desc.rasterSampleCount = g_picture.samples;
        g_layerOver = Cover(desc, @"layer_over");
    }
    [encoder setRenderPipelineState:g_layerOver];
    [encoder setDepthStencilState:DepthState(false, false)];
    [encoder setFragmentTexture:g_layer atIndex:0];
    DrawCover(encoder, g_picture.width, g_picture.height);
}

bool InOtherView() { return g_otherView || InRayView(); }

id<MTLRenderCommandEncoder> OpenOtherView() {
    if (g_encoder != nil) {
        return g_encoder;
    }
    EndPass();
    StartCommands();
    if (g_sun == nil) {
        g_sun = Make(MTLPixelFormatDepth32Float, kSunSize, kSunSize);
    }
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.depthAttachment.texture = g_sun;
    pass.depthAttachment.loadAction = g_sunDrawn ? MTLLoadActionLoad : MTLLoadActionClear;
    pass.depthAttachment.clearDepth = 1.0;
    pass.depthAttachment.storeAction = MTLStoreActionStore;
    g_sunDrawn = true;
    g_encoder = [g_picture.commands renderCommandEncoderWithDescriptor:pass];
    [g_encoder setFrontFacingWinding:MTLWindingClockwise];
    return g_encoder;
}

uint32_t NoteView(const float camera[3][4]) {
    if (!Wants().motion || InOtherView()) {
        return 0;
    }
    SeenView v = {};
    std::memcpy(v.camera, camera, sizeof(v.camera));
    std::memcpy(v.proj, g_view.projection, sizeof(g_view.projection));
    const float scale = g_picture.scale;
    for (int i = 0; i < 4; i++) {
        v.rect[i] = g_view.viewport[i] * scale;
    }
    for (uint32_t i = 0; i < g_views.size(); i++) {
        if (SameView(g_views[i], v)) {
            return i;
        }
    }
    if (g_views.size() == 8) {
        return 7;
    }
    g_views.push_back(v);
    return (uint32_t)g_views.size() - 1;
}

void MakeOutputs(bool cleared) {
    EndOutputPasses();
    CheckLayer();
    g_layerLeftOver = g_layerDrawn && !cleared && !Wants().layerCheck;  // (the check's picture has it)
    if (!Wants().motion) {
        return;
    }
    MakeMotion();
    if (Wants().check != 0) {
        CheckMotion();
    }
    if (!g_views.empty()) {
        CheckRays(g_picture.color, g_depth, g_views[0].camera, g_views[0].proj, g_views[0].rect);
    }
    g_lastViews.swap(g_views);
    g_views.clear();
    ThingsAreLast();
}

bool NeedsFinish() {
    const Wanted& w = Wants();
    return w.floatColor || w.layer || w.show != Show::kPicture;
}

void FinishFrame(id<MTLTexture> target) {
    static constexpr const char* kFragments[] = {"finish_picture", "show_motion", "show_ids", "show_depth",
                                                 "show_layer",     "show_sun",    "show_lit"};
    const Show show = Wants().show;
    if ((show == Show::kRays || show == Show::kRayDifferences) && !g_lastViews.empty()) {
        const SeenView& v = g_lastViews[0];
        ShowRays(target, g_picture.color, g_depth, show == Show::kRayDifferences, v.camera, v.proj, v.rect);
        g_layerDrawn = false;
        return;
    }
    if (g_finish == nil) {
        MTLRenderPipelineDescriptor* desc = [MTLRenderPipelineDescriptor new];
        desc.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
        g_finish = Cover(desc, [NSString stringWithUTF8String:kFragments[show >= Show::kRays ? 0 : (int)show]]);
    }
    if (g_layer == nil) {
        g_layer = Make(MTLPixelFormatRGBA8Unorm, Wants().layer ? g_picture.width : 1, Wants().layer ? g_picture.height : 1);
        if (Wants().layer && g_picture.samples > 1) {
            g_layerSamples = Make(MTLPixelFormatRGBA8Unorm, g_picture.width, g_picture.height, g_picture.samples);
        }
    }
    if (Wants().sun && !g_sunDrawn) {
        OpenOtherView();  // (cleared: nothing was drawn for it)
        EndOutputPasses();
    }
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = target;
    pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> e = [g_picture.commands renderCommandEncoderWithDescriptor:pass];
    [e setRenderPipelineState:g_finish];
    const FinishUniforms u = UniformsForFinish();
    [e setFragmentBytes:&u length:sizeof(u) atIndex:0];
    id<MTLTexture> textures[3] = {g_picture.color, g_layer, nil};
    switch (show) {
    case Show::kRays:
    case Show::kRayDifferences:
    case Show::kPicture: break;
    case Show::kMotion: textures[0] = g_motion; break;
    case Show::kIds: textures[0] = g_ids, textures[1] = g_picture.color; break;
    case Show::kDepth: textures[0] = g_depth; break;
    case Show::kLayer: textures[0] = g_layer; break;
    case Show::kSun: textures[0] = g_sun, textures[1] = g_picture.color; break;
    case Show::kLit: textures[0] = g_depth, textures[1] = g_sun, textures[2] = g_picture.color; break;
    }
    [e setFragmentTextures:textures withRange:NSMakeRange(0, 3)];
    DrawCover(e, (uint32_t)target.width, (uint32_t)target.height);
    [e endEncoding];
    g_layerDrawn = false;
}

void ForgetOutputs() {
    g_layer = g_layerSamples = g_motion = g_ids = g_depth = g_lastPicture = g_beforeHud = nil;
    g_layerOver = nil;
    g_layerDrawn = g_layerLeftOver = g_haveLast = false;
}

void ForgetLastFrame() {
    g_lastViews.clear();
    g_haveLast = false;
    ForgetThings();
}

void ResetOutputs() {
    g_views.clear();
    g_lastViews.clear();
    g_layerDrawn = g_layerLeftOver = g_haveLast = g_otherView = false;
}

}  // namespace frontline::render

using namespace frontline::render;

extern "C" int NativeViewWanted(int which) { return which == NATIVE_VIEW_RAYS ? RaysOn() : Wants().sun; }

// (What's drawn through the view it was: the sky takes the fog the last thing left.)
static frontline::render::View g_viewBefore;

extern "C" void NativeViewBegin(int which, const float view[3][4], const float projection[4][4]) {
    g_viewBefore = g_view;
    if (which == NATIVE_VIEW_RAYS) {
        BeginRayView(view);
        return;
    }
    g_otherView = true;
    g_sunDrawn = false;
    std::memcpy(g_sunView, view, sizeof(g_sunView));
    std::memcpy(g_sunProj, projection, sizeof(g_sunProj));
    NativeSetProjection(projection, 1);
}

extern "C" void NativeViewEnd(void) {
    if (InRayView()) {
        EndRayView();
        g_view = g_viewBefore;
        return;
    }
    if (g_otherView && !g_sunDrawn) {
        OpenOtherView();  // empty, not the last frame's
    }
    EndOutputPasses();
    g_otherView = false;
    g_view = g_viewBefore;
}
