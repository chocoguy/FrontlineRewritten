// What's flat and made anew each frame, drawn by the scene renderer
// (frontline/scene.h NativeFlat*): the sky, bullet holes, tracers, and all
// that's on the screen. All of a pass's shapes are one run of triangles, each
// corner with its material's row, so a draw ends only where the filter changes.
// What's on the screen over the picture (NativeScreenBegin) is one pass
// together, but for a fade, which has a projection of its own.

#import <Metal/Metal.h>

#include <cstddef>
#include <cstring>
#include <vector>

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "frontline/scene.h"
#include "tint.h"
#include "flat.h"
#include "perf.h"
#include "outputs.h"
#include "scene_gpu.h"
#include "scene_shader.h"
#undef BOOL

namespace frontline::render {
namespace {

constexpr float kTracerOver = 2.0f;  // with HDR, how many times white a tracer is (hdr.h)

static_assert(sizeof(NativeCorner) == 28 && offsetof(NativeCorner, color) == 12 && offsetof(NativeCorner, st) == 16 &&
              offsetof(NativeCorner, material) == 24);

// How a part is drawn. All are blended by their alpha, in the view's fog:
// the level's, or none after something that turned it off. (So the sky is hazed by
// the last frame's when no weapon in hand turned that off: D-Day's landing. And
// the muzzle flash, on the screen, is by a trace.)
struct Kind {
    bool depth;   // hidden behind what's nearer (none hides anything itself)
    bool screen;  // on the screen, not in the scene

    bool operator==(const Kind&) const = default;
};

Kind KindOf(int part) {
    switch (part) {
    case NATIVE_PART_DECALS:
    case NATIVE_PART_TRACERS: return {.depth = true};
    case NATIVE_PART_FLASH:
    case NATIVE_PART_2D: return {.screen = true};
    default: return {};  // the sky, behind everything
    }
}

// The pass being put together (NativeFlatBegin to End). Kept between passes
// for their memory.
struct Shape {
    uint32_t first, corners;
    bool triangles, bicubic;
};
std::vector<Shape> g_shapes;
std::vector<NativeCorner> g_corners;
std::vector<SceneMaterial> g_materials;
uint32_t g_numIndices;
bool g_bicubic;
FlatUniforms g_uniforms;
uint32_t g_fog;
Kind g_kind;
MTLViewport g_viewport;
MTLScissorRect g_scissor;
bool g_hidden;      // the scissor lets nothing through
bool g_collecting;  // NativeScreenBegin
uint64_t g_started;
int g_part;

void Encode(id<MTLRenderCommandEncoder> e) {
    uint32_t cornerOffset, indexOffset, materialOffset;
    id<MTLBuffer> corners =
        Upload(g_corners.data(), (uint32_t)(g_corners.size() * sizeof(NativeCorner)), &cornerOffset);
    id<MTLBuffer> indices = Upload(nullptr, g_numIndices * 4, &indexOffset);
    id<MTLBuffer> materials =
        Upload(g_materials.data(), (uint32_t)(g_materials.size() * sizeof(SceneMaterial)), &materialOffset);
    if (corners == nil || indices == nil || materials == nil) {
        return;
    }
    [e setDepthStencilState:DepthState(g_kind.depth, false)];
    [e setCullMode:MTLCullModeNone];
    [e setViewport:g_viewport];
    [e setScissorRect:g_scissor];
    [e setVertexBuffer:corners offset:cornerOffset atIndex:kFlatVertices];
    [e setVertexBytes:&g_uniforms length:sizeof(g_uniforms) atIndex:kFlatUniforms];
    [e setFragmentBytes:&g_uniforms length:sizeof(g_uniforms) atIndex:kFlatUniforms];
    [e setFragmentBuffer:materials offset:materialOffset atIndex:kFlatMaterials];
    PipelineKey key;
    key.blend = Blend::kAlpha;
    key.fog = g_fog;

    uint32_t* const out = reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(indices.contents) + indexOffset);
    uint32_t written = 0, drawn = 0;
    for (size_t i = 0; i < g_shapes.size(); i++) {
        const Shape& s = g_shapes[i];
        for (uint32_t c = 2; c < s.corners; c += s.triangles ? 3 : 1) {
            out[written++] = s.first + (s.triangles ? c - 2 : 0);
            out[written++] = s.first + c - 1;
            out[written++] = s.first + c;
        }
        if (i + 1 < g_shapes.size() && g_shapes[i + 1].bicubic == s.bicubic) {
            continue;
        }
        key.bicubic = s.bicubic;
        [e setRenderPipelineState:ScenePipeline(key, @"flat_vertex", @"flat_fragment")];
        [e drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                      indexCount:written - drawn
                       indexType:MTLIndexTypeUInt32
                     indexBuffer:indices
               indexBufferOffset:indexOffset + drawn * 4];
        PerfDrew((written - drawn) / 3);
        drawn = written;
    }
}

// Draws what there is, and forgets it.
void Draw() {
    if (!g_shapes.empty() && !g_hidden && !InOtherView()) {
        const bool hud = g_kind.screen && g_part != NATIVE_PART_FLASH;
        if (hud && Wants().layerCheck) {
            KeepBeforeHud();
            Encode(OpenPicture(For::kFlash));  // over the picture, as without a layer
        }
        Encode(OpenPicture(!g_kind.screen ? For::kScene : g_part == NATIVE_PART_FLASH ? For::kFlash : For::kScreen));
    }
    g_shapes.clear();
    g_corners.clear();
    g_materials.clear();
    g_numIndices = 0;
}

}  // namespace

FlatUniforms FlatUniformsFor(const float view[3][4], uint32_t* fog) {
    FlatUniforms u;
    std::memset(&u, 0, sizeof(u));
    std::memcpy(u.view, view, sizeof(u.view));
    std::memcpy(u.proj, g_view.projection, sizeof(g_view.projection));
    *fog = g_view.fogType;
    std::memcpy(u.fog, g_view.fog, sizeof(g_view.fog));
    std::memcpy(u.fogColor, g_view.fogColor, sizeof(g_view.fogColor));
    return u;
}

void FlatMaterialIs(SceneMaterial material, int bright) {
    material.bright = (uint32_t)bright;
    g_materials.push_back(material);
    g_bicubic = false;
}

}  // namespace frontline::render

using namespace frontline;
using namespace frontline::render;

extern "C" void NativeFlatBegin(int part, const float view[3][4]) {
    g_started = PartStart();
    uint32_t fog;
    FlatUniforms uniforms = FlatUniformsFor(view, &fog);
    uniforms.tint = part == NATIVE_PART_SKY ? g_skyTint.load(std::memory_order_relaxed) : 0;
    uniforms.over = part == NATIVE_PART_TRACERS && FloatPicture() ? kTracerOver : 0.0f;
    const Kind kind = KindOf(part);
    if (kind.screen) {
        fog = NATIVE_FOG_NONE;  // (it's by the last thing drawn otherwise)
    }
    MTLViewport viewport = {};
    MTLScissorRect scissor = {};
    const bool hidden = !ViewRect(&viewport, &scissor);
    // One more bin of what's being collected?
    if (!g_shapes.empty() && kind == g_kind && fog == g_fog && hidden == g_hidden &&
        std::memcmp(&uniforms, &g_uniforms, sizeof(uniforms)) == 0 &&
        std::memcmp(&viewport, &g_viewport, sizeof(viewport)) == 0 &&
        std::memcmp(&scissor, &g_scissor, sizeof(scissor)) == 0) {
        return;
    }
    Draw();
    g_kind = kind;
    g_uniforms = uniforms;
    g_fog = fog;
    g_viewport = viewport;
    g_scissor = scissor;
    g_hidden = hidden;
    g_part = part;
}

extern "C" void NativeFlatMaterial(const NativeTexture* texture, int bright) {
    SceneMaterial m = MaterialFor(texture, &g_bicubic);
    m.bright = (uint32_t)bright;
    g_materials.push_back(m);
}

extern "C" NativeCorner* NativeFlatShape(int corners, int triangles) {
    const uint32_t first = (uint32_t)g_corners.size();
    g_corners.resize(first + (size_t)corners);
    for (size_t i = first; i < g_corners.size(); i++) {
        g_corners[i].material = (uint32_t)g_materials.size() - 1;
    }
    if (corners >= 3) {
        g_shapes.push_back({first, (uint32_t)corners, triangles != 0, g_bicubic});
        g_numIndices += triangles != 0 ? (uint32_t)corners / 3 * 3 : (uint32_t)(corners - 2) * 3;
    }
    return g_corners.data() + first;
}

extern "C" void NativeFlatEnd(void) {
    if (!g_collecting) {
        Draw();
    }
    PartEnd(g_part, g_started);
}

extern "C" void NativeScreenBegin(void) { g_collecting = true; }

extern "C" void NativeScreenEnd(void) {
    g_collecting = false;
    const uint64_t start = PartStart();
    Draw();
    PartEnd(NATIVE_PART_2D, start);
}
