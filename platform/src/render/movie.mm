// Movies drawn by the scene renderer (frontline/scene.h NativeMovieDraw).
//
// A picture's planes go to the GPU as they are, but for the blue and the red:
// each of their bytes becomes the two halves it adds to the colors, from the
// original's tables which rounded them to bytes.

#import <Metal/Metal.h>

#include <vector>

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "flat.h"
#include "frontline/scene.h"
#include "perf.h"
#include "scene_gpu.h"
#include "scene_shader.h"
#undef BOOL

namespace frontline::render {
namespace {

// The planes of a picture. A frame the GPU hasn't finished may still show the
// last one, and it's two frames behind at most.
struct Planes {
    id<MTLTexture> y, u, v;
};
Planes g_planes[3];
uint32_t g_shown;

// What a byte of the blue plane adds to the green and the blue, and of the red
// plane to the red and the green: halved, and raised so that a green's two and
// each of the others make a half more.
struct Tables {
    uint8_t blue[256][2], red[256][2];

    Tables() {
        for (int i = 0; i < 256; i++) {
            const float c = i - 128.0f;
            red[i][0] = (uint8_t)(0.701f * c + 128.0f);         // 1.402 / 2
            red[i][1] = (uint8_t)(-0.35705f * c + 85.333336f);  // -0.7141 / 2
            blue[i][0] = (uint8_t)(-0.17205f * c + 42.666668f);  // -0.3441 / 2
            blue[i][1] = (uint8_t)(0.886f * c + 128.0f);        // 1.772 / 2
        }
    }
};

id<MTLTexture> Plane(MTLPixelFormat format, NSUInteger width, NSUInteger height) {
    MTLTextureDescriptor* desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                                                    width:width
                                                                                   height:height
                                                                                mipmapped:NO];
    desc.usage = MTLTextureUsageShaderRead;
    return [Device() newTextureWithDescriptor:desc];
}

void Upload(const NativeMovie& m) {
    static const Tables tables;
    static std::vector<uint8_t> pairs;
    g_shown = (g_shown + 1) % 3;
    Planes& p = g_planes[g_shown];
    const NSUInteger width = (NSUInteger)m.width, height = (NSUInteger)m.height, w = width / 2, h = height / 2;
    if (p.y == nil || p.y.width != width || p.y.height != height) {
        p.y = Plane(MTLPixelFormatR8Unorm, width, height);
        p.u = Plane(MTLPixelFormatRG8Unorm, w, h);
        p.v = Plane(MTLPixelFormatRG8Unorm, w, h);
    }
    [p.y replaceRegion:MTLRegionMake2D(0, 0, width, height) mipmapLevel:0 withBytes:m.y bytesPerRow:width];
    pairs.resize(w * h * 2);
    auto chroma = [&](id<MTLTexture> to, const uint8_t* from, const uint8_t (&table)[256][2]) {
        for (size_t i = 0; i < w * h; i++) {
            pairs[i * 2] = table[from[i]][0];
            pairs[i * 2 + 1] = table[from[i]][1];
        }
        [to replaceRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:0 withBytes:pairs.data() bytesPerRow:w * 2];
    };
    chroma(p.u, m.u, tables.blue);
    chroma(p.v, m.v, tables.red);
}

}  // namespace
}  // namespace frontline::render

using namespace frontline;
using namespace frontline::render;

extern "C" void NativeMovieDraw(const NativeMovie* movie, const float view[3][4], int fresh) {
    const uint64_t started = PartStart();
    const NativeMovie& m = *movie;
    MTLViewport viewport;
    MTLScissorRect scissor;
    if (m.width < 2 || m.height < 2 || !ViewRect(&viewport, &scissor)) {
        return;
    }
    if (fresh != 0 || g_planes[g_shown].y == nil) {
        Upload(m);
    }
    uint32_t fog;
    const FlatUniforms uniforms = FlatUniformsFor(view, &fog);
    fog = NATIVE_FOG_NONE;
    NativeCorner corners[6];
    static constexpr int kOrder[6] = {0, 1, 2, 0, 2, 3};  // around it from the top left, as two triangles
    for (int i = 0; i < 6; i++) {
        const bool right = kOrder[i] == 1 || kOrder[i] == 2, bottom = kOrder[i] >= 2;
        NativeCornerSet(&corners[i], right ? m.x1 : m.x0, bottom ? m.y1 : m.y0, 0.0f, 0xFFFFFFFF, right ? 1.0f : 0.0f,
                        bottom ? 1.0f : 0.0f);
        corners[i].material = 0;
    }
    id<MTLRenderCommandEncoder> e = OpenPicture(For::kScreen);
    PipelineKey key;
    key.blend = Blend::kReplace;
    key.fog = fog;
    const Planes& p = g_planes[g_shown];
    [e setRenderPipelineState:ScenePipeline(key, @"flat_vertex", @"movie_fragment")];
    [e setDepthStencilState:DepthState(false, false)];
    [e setCullMode:MTLCullModeNone];
    [e setViewport:viewport];
    [e setScissorRect:scissor];
    [e setVertexBytes:corners length:sizeof(corners) atIndex:kFlatVertices];
    [e setVertexBytes:&uniforms length:sizeof(uniforms) atIndex:kFlatUniforms];
    [e setFragmentBytes:&uniforms length:sizeof(uniforms) atIndex:kFlatUniforms];
    [e setFragmentTexture:p.y atIndex:kMovieY];
    [e setFragmentTexture:p.u atIndex:kMovieU];
    [e setFragmentTexture:p.v atIndex:kMovieV];
    [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
    PerfDrew(2);
    PartEnd(NATIVE_PART_MOVIES, started);
}
