// Drawing the particles (particles.h).

#include "particles.h"

#import <Metal/Metal.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <vector>

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "frontline/hooks.h"
#include "geometry.h"
#include "gx/gx_efb.h"
#include "gx/gx_metal.h"
#include "gx/gx_state.h"
#include "mode.h"
#include "scene_gpu.h"
#include "scene_shader.h"
#undef BOOL

namespace frontline::render {
namespace {

// Fast smoke is decided from about this many particles a frame.
constexpr uint32_t kSamples = 256;
constexpr double kSmoothing = 0.1;  // of the way to a frame's own count

// The pass being put together (NativeEmittersBegin to End), held until it's
// drawn. Kept between passes for its memory.
struct Draw {
    uint32_t particles;
    uint8_t blend;
    bool bicubic;
};
std::vector<Draw> g_draws;
std::vector<SceneEmitter> g_emitters;
std::vector<NativeEmission> g_emissions;
std::vector<SceneMaterial> g_materials;
std::vector<NativeEmitter> g_given;          // to be sampled at the end
std::vector<std::array<float, 16>> g_places;  // (theirs, which `world` points at)
ParticleUniforms g_uniforms;
uint32_t g_fog, g_particles;
float g_view[3][4];
const void *g_texObj, *g_tlutObj;
bool g_bicubic;
MTLViewport g_viewport;
MTLScissorRect g_scissor;
id<MTLDepthStencilState> g_depth;

// Six indices for every four vertices, for as many particles as a draw has had.
id<MTLBuffer> g_quads;
uint32_t g_numQuads;

void MakeQuads(uint32_t count) {
    if (count <= g_numQuads) {
        return;
    }
    g_numQuads = std::max(count, 4096u);
    g_quads = [gx::Device() newBufferWithLength:(NSUInteger)g_numQuads * 24 options:MTLResourceStorageModeShared];
    uint32_t* to = static_cast<uint32_t*>(g_quads.contents);
    for (uint32_t q = 0; q < g_numQuads; q++) {
        for (const uint32_t corner : {0u, 1u, 2u, 0u, 2u, 3u}) {
            *to++ = q * 4 + corner;
        }
    }
}

// Draws the pass; into the particle buffer, whose pixels are `divisor` of the
// EFB's a side, if it isn't 0. `repeat` times (FRONTLINE_PARTICLE_REPEAT).
void Encode(id<MTLRenderCommandEncoder> e, uint32_t divisor, uint32_t repeat) {
    uint32_t emitterAt, emissionAt, materialAt;
    id<MTLBuffer> emitters =
        gx::EfbUpload(g_emitters.data(), (uint32_t)(g_emitters.size() * sizeof(SceneEmitter)), &emitterAt);
    id<MTLBuffer> emissions =
        gx::EfbUpload(g_emissions.data(), (uint32_t)(g_emissions.size() * sizeof(NativeEmission)), &emissionAt);
    id<MTLBuffer> materials =
        gx::EfbUpload(g_materials.data(), (uint32_t)(g_materials.size() * sizeof(SceneMaterial)), &materialAt);
    if (emitters == nil || emissions == nil || materials == nil) {
        return;
    }
    MTLViewport viewport = g_viewport;
    MTLScissorRect scissor = g_scissor;
    if (divisor != 0) {
        const double d = divisor;
        viewport.originX /= d, viewport.originY /= d, viewport.width /= d, viewport.height /= d;
        // Every pixel of the buffer the scissor touches (it ends at the EFB's
        // edge at the latest, and the buffer's size is rounded up).
        const NSUInteger x1 = (scissor.x + scissor.width + divisor - 1) / divisor;
        const NSUInteger y1 = (scissor.y + scissor.height + divisor - 1) / divisor;
        scissor.x /= divisor, scissor.y /= divisor;
        scissor.width = x1 - scissor.x, scissor.height = y1 - scissor.y;
    }
    [e setDepthStencilState:g_depth];
    [e setCullMode:MTLCullModeNone];
    [e setViewport:viewport];
    [e setScissorRect:scissor];
    [e setVertexBuffer:emitters offset:emitterAt atIndex:kParticleEmitters];
    [e setVertexBuffer:emissions offset:emissionAt atIndex:kParticleEmissions];
    [e setVertexBytes:&g_uniforms length:sizeof(g_uniforms) atIndex:kParticleUniforms];
    [e setFragmentBytes:&g_uniforms length:sizeof(g_uniforms) atIndex:kParticleUniforms];
    [e setFragmentBuffer:materials offset:materialAt atIndex:kParticleMaterials];
    PipelineKey key;
    key.fog = g_fog;
    key.blended = true;
    int blend = -1, bicubic = -1;
    for (uint32_t r = 0; r < repeat; r++) {
        for (uint32_t i = 0; i < g_draws.size(); i++) {
            const Draw& d = g_draws[i];
            if (d.blend != blend || d.bicubic != bicubic) {
                blend = d.blend;
                bicubic = key.bicubic = d.bicubic;
                // GXSetBlendMode's: source alpha and one, the destination less
                // the source, source alpha and the rest.
                key.blend = blend == NATIVE_PARTICLES_ADD        ? gx::EfbBlendKeyFor(1, 4, 1, divisor != 0)
                            : blend == NATIVE_PARTICLES_SUBTRACT ? gx::EfbBlendKeyFor(3, 1, 1, divisor != 0)
                                                                 : gx::EfbBlendKeyFor(1, 4, 5, divisor != 0);
                [e setRenderPipelineState:ScenePipeline(key, @"particle_vertex", @"particle_fragment")];
            }
            [e drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                          indexCount:d.particles * 6
                           indexType:MTLIndexTypeUInt32
                         indexBuffer:g_quads
                   indexBufferOffset:0
                       instanceCount:1
                          baseVertex:0
                        baseInstance:i];
        }
    }
}

// The EFB's pixels the pass covers, reckoned.
double Cover() {
    ParticleCover onto = {{g_viewport.originX, g_viewport.originY, g_viewport.width, g_viewport.height},
                          {(double)g_scissor.x, (double)g_scissor.y, (double)g_scissor.width, (double)g_scissor.height},
                          {},
                          {}};
    std::memcpy(onto.proj, g_uniforms.proj, sizeof(onto.proj));
    std::memcpy(onto.view, g_view, sizeof(onto.view));
    // Different ones every frame, and smoothed: one right at the camera can be
    // worth the rest together, and the picture shouldn't change with whether
    // it's among them.
    static uint32_t turn;
    static uint32_t frame;
    static double smooth;
    const uint32_t stride = std::max(g_particles / kSamples, 1u);
    uint32_t next = turn++ % stride;
    double pixels = 0;
    for (size_t i = 0; i < g_given.size(); i++) {
        NativeEmitter& e = g_given[i];
        e.world = reinterpret_cast<const float(*)[4]>(g_places[i].data());
        e.emissions = &g_emissions[g_emitters[i].emission];
        pixels += EmitterCover(e, onto, stride, &next);
    }
    if (gx::EfbFrame() - frame > 1) {
        smooth = pixels;  // none were drawn just before
    }
    frame = gx::EfbFrame();
    smooth += (pixels - smooth) * kSmoothing;
    return smooth;
}

}  // namespace
}  // namespace frontline::render

using namespace frontline;
using namespace frontline::render;

extern "C" int NativeEmittersBegin(const float view[3][4]) {
    if (!SceneReady()) {
        return 0;
    }
    g_draws.clear();
    g_emitters.clear();
    g_emissions.clear();
    g_materials.clear();
    g_given.clear();
    g_places.clear();
    g_particles = 0;
    g_texObj = g_tlutObj = nullptr;
    std::memcpy(g_view, view, sizeof(g_view));
    const gx::State& s = gx::g_state;
    std::memset(&g_uniforms, 0, sizeof(g_uniforms));
    std::memcpy(g_uniforms.proj, s.projection, sizeof(s.projection));
    std::memcpy(g_uniforms.fog, s.fog, sizeof(s.fog));
    for (int c = 0; c < 4; c++) {
        g_uniforms.fogColor[c] = s.fogColor[c] / 255.0f;
    }
    g_fog = s.fogType & 7;
    return 1;
}

extern "C" void NativeEmitterAdd(const NativeEmitter* from) {
    const NativeEmitter& e = *from;
    const uint32_t particles = e.rate > 0 ? (uint32_t)(e.rate * e.numEmissions) : 0;
    if (particles == 0) {
        return;
    }
    if (g_materials.empty() || e.texObj != g_texObj || e.tlutObj != g_tlutObj) {
        SceneMaterial m;
        SceneTexture(e.texObj, e.tlutObj, &m, &g_bicubic);
        g_materials.push_back(m);
        g_texObj = e.texObj;
        g_tlutObj = e.tlutObj;
    }
    SceneEmitter to = {};
    Compose(e.world, g_view, to.place);
    auto copy = [](float* into, const float* values, int count) { std::memcpy(into, values, (size_t)count * 4); };
    copy(to.right, e.right, 3), copy(to.up, e.up, 3), copy(to.forward, e.forward, 3);
    copy(to.pos, e.pos, 3), copy(to.posRange, e.posRange, 3);
    copy(to.vel, e.vel, 3), copy(to.velRange, e.velRange, 3), copy(to.accel, e.accel, 3);
    copy(to.emitterVel, e.emitterVel, 3), copy(to.emitterAccel, e.emitterAccel, 3);
    copy(to.start, e.start, 4), copy(to.startRange, e.startRange, 4);
    copy(to.end, e.end, 4), copy(to.endRange, e.endRange, 4);
    to.size[0] = e.width, to.size[1] = e.widthRange, to.size[2] = e.height, to.size[3] = e.heightRange;
    to.growth = e.growth, to.angle = e.angle, to.angleRange = e.angleRange;
    to.turning = e.turning != 0;
    to.rate = (uint32_t)e.rate;
    to.emission = (uint32_t)g_emissions.size();
    to.material = (uint32_t)g_materials.size() - 1;
    g_emitters.push_back(to);
    g_emissions.insert(g_emissions.end(), e.emissions, e.emissions + e.numEmissions);
    g_draws.push_back({particles, (uint8_t)e.blend, g_bicubic});
    g_given.push_back(e);
    std::memcpy(g_places.emplace_back().data(), e.world, 64);
    g_particles += particles;
}

extern "C" void NativeEmittersEnd(void) {
    if (g_draws.empty() || !gx::EfbRect(&g_viewport, &g_scissor)) {
        return;
    }
    uint32_t most = 0;
    bool subtracts = false;
    for (const Draw& d : g_draws) {
        most = std::max(most, d.particles);
        subtracts |= d.blend == NATIVE_PARTICLES_SUBTRACT;
    }
    MakeQuads(most);
    g_depth = gx::EfbDepthState();
    gx::EfbParticles held = {};
    held.draws = (uint32_t)g_draws.size();
    held.quads = g_particles;
    held.subtracts = subtracts;
    held.scissor = g_scissor;
    held.pixels = gx::EfbFastSmoke() ? Cover() : 0;
    held.draw = ^(id<MTLRenderCommandEncoder> encoder, uint32_t divisor, uint32_t repeat) {
        Encode(encoder, divisor, repeat);
    };
    gx::EfbHoldParticles(held);
}
