// Drawing the particles (particles.h).

#include "particles.h"

#import <Metal/Metal.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <unordered_map>
#include <vector>

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "effect_looks.h"
#include "effect_sheets.h"
#include "effects.h"
#include "flashes.h"
#include "picture.h"
#include "frontline/hooks.h"
#include "geometry.h"
#include "outputs.h"
#include "perf.h"
#include "replace.h"
#include "scene_gpu.h"
#include "scene_shader.h"
#include "tint.h"
#include "types.h"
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
    bool ours;  // drawn by its look
    uint32_t emitter;
    int shot = -1;  // or it's this muzzle flash instead
    bool haze = false;  // Those::kHaze
};
std::vector<Draw> g_draws;
std::vector<SceneEmitter> g_emitters;
std::vector<NativeEmission> g_emissions;
std::vector<SceneMaterial> g_materials;
std::vector<NativeEmitter> g_given;          // to be sampled at the end
std::vector<std::array<float, 16>> g_places;  // (theirs, which `world` points at)
std::vector<float> g_hazes;                   // (how much larger than reckoned it's drawn, or 0: not the haze)
constexpr float kHazeNear = 3.0f;  // meters
std::vector<ShotUniforms> g_flashes;  // the muzzle flashes, far to near, to go among them
size_t g_nextFlash;
std::vector<ShotUniforms> g_shots;  // the flashes in the pass
ParticleUniforms g_uniforms;
float g_light[4] = {1.0f, 1.0f, 1.0f, 1.0f};  // (NativeSmokeLight)
uint32_t g_fog, g_particles;
bool g_soft;  // some fade out where they meet the scene
float g_camera[3][4];
const NativeTexture* g_texture;
uint64_t g_started;
bool g_bicubic;
MTLViewport g_viewport;
MTLScissorRect g_scissor;

void AddShot(const ShotUniforms& shot) {
    g_draws.push_back({.shot = (int)g_shots.size()});
    g_shots.push_back(shot);
}

// Puts the muzzle flashes that are farther than `distance` (squared) next.
void AddFlashes(float distance) {
    for (; g_nextFlash < g_flashes.size(); g_nextFlash++) {
        const float* at = g_flashes[g_nextFlash].at;
        if (at[0] * at[0] + at[1] * at[1] + at[2] * at[2] < distance) {
            return;
        }
        AddShot(g_flashes[g_nextFlash]);
    }
}

// A flash that's a particle effect on the disc (a plane's, a script's), or that one
// goes off with, as one of ours, `half` as many meters wide.
void AddFlashEffect(const EffectLook& look, const NativeEmitter& e, float half) {
    FlashLook flash;
    flash.world = half;
    flash.ahead = flash.jet = 0.0f;  // (which way it points isn't known)
    flash.ball = 0.75f, flash.reach = 0.4f;  // (a burst, not a star: it's often far off)
    flash.light = look.light;
    flash.frames = look.frames;
    flash.over = look.kind == EffectKind::kFlash || look.over > 0.0f ? OverOf(look) : flash.over;
    std::memcpy(flash.tint, look.tint, sizeof(flash.tint));
    // (A blast's goes off on the ground, which would cut it in half.)
    const float lift = e.floor > NATIVE_NO_FLOOR ? 0.35f * flash.world : 0.0f;
    const NativeEmission& from = e.emissions[0];  // (a frame old when it's first drawn)
    const NativeShot shot = {-1, {e.world[3][0], e.world[3][1], e.world[3][2] + lift}, {}, std::max(from.age * 60.0f - 1.0f, 0.0f),
                             (float)((unsigned)from.seed >> 8 & 0xFFFF) / 65536.0f};
    ShotUniforms u = {};
    if (PlaceShot(flash, shot, g_camera, &u)) {
        AddShot(u);
    }
}

// Whether a look has a shader, and what that needs.
bool CanDraw(const EffectLook& look, int blend) {
    switch (look.kind) {
    case EffectKind::kPuff:
    case EffectKind::kChunks: return blend == NATIVE_PARTICLES_BLEND;
    case EffectKind::kFlash: return true;
    default: return SheetsReady();
    }
}

// The look of one standing in a level, by its picture. (Those that only add light
// are the disc's: a glow, not smoke.)
const EffectLook* PlacedLook(const NativeEmitter& e) {
    static std::unordered_map<uint64_t, uint32_t> known;  // by where the picture is, and when it was made
    if (e.blend != NATIVE_PARTICLES_BLEND || e.texture == nullptr || e.texture->texels == 0) {
        return nullptr;
    }
    const NativeTexture& t = *e.texture;
    const auto [at, fresh] = known.try_emplace((uint64_t)t.texels << 32 | t.made, 0);
    if (fresh) {
        at->second = PictureId(ContentKey(t.format, t.width, t.height, ADDR_TO_PTR(const uint8_t, t.texels),
                                          t.palette != 0 ? ADDR_TO_PTR(const uint8_t, t.palette) : nullptr, t.paletteFormat,
                                          t.paletteCount));
    }
    return LookOf(at->second);
}

// The share of an effect's particles a look has drawn. One that goes on and on has
// so many at a time by how often they come and how long they live.
float ShareOf(const EffectLook& look, const NativeEmitter& e) {
    if (look.most <= 0.0f || e.numEmissions < 2) {
        return look.share;
    }
    const NativeEmission &oldest = e.emissions[0], &newest = e.emissions[e.numEmissions - 1];
    if (oldest.t <= 0.0f) {
        return look.share;
    }
    const float life = std::round(60.0f * oldest.age / oldest.t);  // in frames
    const float apart = std::max(std::round(60.0f * (oldest.age - newest.age) / (float)(e.numEmissions - 1)), 1.0f);
    return std::min(look.share, look.most * apart / (std::max(life, 1.0f) * (float)e.rate));
}

// Leaves a share of an effect's particles: so many of each emission, or whole
// emissions out too. Which ones goes by their seeds, so they're the same from
// frame to frame. The first few always stay, or a blast would start in pieces.
void Thin(NativeEmitter& e, float share, std::vector<NativeEmission>& kept) {
    const float wanted = std::clamp(share, 0.0f, 1.0f) * (float)e.rate;
    const int each = std::max((int)std::lround(wanted), 1);
    const float emissions = std::min(wanted / (float)each, 1.0f);
    kept.clear();
    for (int i = 0; i < e.numEmissions; i++) {
        const NativeEmission& from = e.emissions[i];
        const uint32_t mixed = ((uint32_t)from.seed ^ (uint32_t)from.seed >> 15) * 0x9E3779B1u;
        if (from.emitterAge < 0.04f || (float)(mixed >> 16) < emissions * 65536.0f) {
            kept.push_back(from);
        }
    }
    e.rate = each;
    e.emissions = kept.data();
    e.numEmissions = (int)kept.size();
}

// Leaves the first of a gun's puffs: it comes out in as many as the shot's smoke lasts frames,
// all but on top of each other. The ones left hide what they all did (`more[2]`).
void ThinPuff(NativeEmitter& e, float share, std::vector<NativeEmission>& kept) {
    const float lasts = 0.1f;  // seconds a shot smokes, on the disc
    kept.clear();
    for (int i = 0; i < e.numEmissions; i++) {
        if (e.emissions[i].emitterAge < lasts * share) {
            kept.push_back(e.emissions[i]);
        }
    }
    e.emissions = kept.data();
    e.numEmissions = (int)kept.size();
}

// Six indices for every four vertices, for as many particles as a draw has had.
id<MTLBuffer> g_quads;
uint32_t g_numQuads;

void MakeQuads(uint32_t count) {
    if (count <= g_numQuads) {
        return;
    }
    g_numQuads = std::max(count, 4096u);
    g_quads = [Device() newBufferWithLength:(NSUInteger)g_numQuads * 24 options:MTLResourceStorageModeShared];
    uint32_t* to = static_cast<uint32_t*>(g_quads.contents);
    for (uint32_t q = 0; q < g_numQuads; q++) {
        for (const uint32_t corner : {0u, 1u, 2u, 0u, 2u, 3u}) {
            *to++ = q * 4 + corner;
        }
    }
}

// Draws `those` of the pass; into a particle buffer, whose pixels are `divisor` of the
// picture's a side, if it isn't 0. `repeat` times (FRONTLINE_PARTICLE_REPEAT).
void Encode(id<MTLRenderCommandEncoder> e, uint32_t divisor, uint32_t repeat, Those those) {
    uint32_t emitterAt, emissionAt, materialAt;
    id<MTLBuffer> emitters =
        Upload(g_emitters.data(), (uint32_t)(g_emitters.size() * sizeof(SceneEmitter)), &emitterAt);
    id<MTLBuffer> emissions =
        Upload(g_emissions.data(), (uint32_t)(g_emissions.size() * sizeof(NativeEmission)), &emissionAt);
    id<MTLBuffer> materials =
        Upload(g_materials.data(), (uint32_t)(g_materials.size() * sizeof(SceneMaterial)), &materialAt);
    if (!g_emitters.empty() && (emitters == nil || emissions == nil || materials == nil)) {
        return;
    }
    MTLViewport viewport = g_viewport;
    MTLScissorRect scissor = g_scissor;
    if (divisor != 0) {
        const double d = divisor;
        viewport.originX /= d, viewport.originY /= d, viewport.width /= d, viewport.height /= d;
        // Every pixel of the buffer the scissor touches (it ends at the picture's
        // edge at the latest, and the buffer's size is rounded up).
        const NSUInteger x1 = (scissor.x + scissor.width + divisor - 1) / divisor;
        const NSUInteger y1 = (scissor.y + scissor.height + divisor - 1) / divisor;
        scissor.x /= divisor, scissor.y /= divisor;
        scissor.width = x1 - scissor.x, scissor.height = y1 - scissor.y;
    }
    g_uniforms.divisor = divisor;
    g_uniforms.haze = those == Those::kHaze ? 1 : 0;
    NSString* look = @"look_fragment";
    if (divisor != 0) {
        [e setFragmentTexture:g_picture.depth atIndex:2];
        look = g_picture.samples > 1 ? @"look_soft_ms" : @"look_soft";
    }
    [e setDepthStencilState:DepthState(true, false)];
    [e setCullMode:MTLCullModeNone];
    [e setViewport:viewport];
    [e setScissorRect:scissor];
    [e setVertexBuffer:emitters offset:emitterAt atIndex:kParticleEmitters];
    [e setVertexBuffer:emissions offset:emissionAt atIndex:kParticleEmissions];
    [e setVertexBytes:&g_uniforms length:sizeof(g_uniforms) atIndex:kParticleUniforms];
    [e setFragmentBytes:&g_uniforms length:sizeof(g_uniforms) atIndex:kParticleUniforms];
    [e setFragmentBuffer:materials offset:materialAt atIndex:kParticleMaterials];
    [e setFragmentBuffer:emitters offset:emitterAt atIndex:kParticleEmitters];
    if (SheetsReady()) {
        [e setFragmentTexture:FireSheets() atIndex:0];
        [e setFragmentTexture:SmokeSheets() atIndex:1];
        [e setFragmentTexture:ThrownSheets() atIndex:3];
    }
    PipelineKey key;
    key.fog = g_fog;
    key.target = divisor != 0 ? Target::kParticles : Target::kPicture;
    int blend = -1, bicubic = -1, ours = -1;
    for (uint32_t r = 0; r < repeat; r++) {
        for (uint32_t i = 0; i < g_draws.size(); i++) {
            const Draw& d = g_draws[i];
            if (those != Those::kAll && d.haze != (those == Those::kHaze)) {
                continue;
            }
            if (d.shot >= 0) {
                PipelineKey glow = key;
                glow.blend = Blend::kGlow, glow.bicubic = false;
                [e setRenderPipelineState:ScenePipeline(glow, @"shot_vertex", @"shot_fragment")];
                [e setVertexBytes:&g_shots[(size_t)d.shot] length:sizeof(ShotUniforms) atIndex:4];
                [e setFragmentBytes:&g_shots[(size_t)d.shot] length:sizeof(ShotUniforms) atIndex:4];
                [e drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
                PerfDrew(2);
                blend = bicubic = ours = -1;
                continue;
            }
            if (d.blend != blend || d.bicubic != bicubic || d.ours != ours) {
                blend = d.blend;
                bicubic = key.bicubic = d.bicubic;
                ours = d.ours;
                key.blend = ours                                 ? Blend::kGlow
                            : blend == NATIVE_PARTICLES_ADD      ? Blend::kAdd
                            : blend == NATIVE_PARTICLES_SUBTRACT ? Blend::kSubtract
                                                                 : Blend::kAlpha;
                NSString* fragment = !FloatPicture()                                  ? @"particle_fragment"
                                     : key.blend == Blend::kAdd                       ? @"particle_added"
                                     : key.blend == Blend::kSubtract && divisor == 0 ? @"particle_taken"
                                                                                     : @"particle_fragment";
                [e setRenderPipelineState:ours != 0 ? ScenePipeline(key, @"look_vertex", look)
                                                    : ScenePipeline(key, @"particle_vertex", fragment)];
            }
            [e drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                          indexCount:d.particles * 6
                           indexType:MTLIndexTypeUInt32
                         indexBuffer:g_quads
                   indexBufferOffset:0
                       instanceCount:1
                          baseVertex:0
                        baseInstance:d.emitter];
            PerfDrew(d.particles * 2);
        }
    }
}

// The picture's pixels the pass covers, reckoned, and the haze's part of them.
void Cover(HeldParticles* held) {
    ParticleCover onto = {{g_viewport.originX, g_viewport.originY, g_viewport.width, g_viewport.height},
                          {(double)g_scissor.x, (double)g_scissor.y, (double)g_scissor.width, (double)g_scissor.height},
                          {},
                          {}};
    std::memcpy(onto.proj, g_uniforms.proj, sizeof(onto.proj));
    std::memcpy(onto.view, g_camera, sizeof(onto.view));
    // Different ones every frame, and smoothed: one right at the camera can be
    // worth the rest together, and the picture shouldn't change with whether
    // it's among them.
    static uint32_t turn;
    static uint32_t frame;
    static double smooth, smoothHaze, smoothDrawn;
    const uint32_t stride = std::max(g_particles / kSamples, 1u);
    uint32_t next = turn++ % stride;
    double pixels = 0, haze = 0, drawn = 0;
    for (size_t i = 0; i < g_given.size(); i++) {
        NativeEmitter& e = g_given[i];
        e.world = reinterpret_cast<const float(*)[4]>(g_places[i].data());
        e.emissions = &g_emissions[g_emitters[i].emission];
        const double covers = EmitterCover(e, onto, stride, &next);
        pixels += covers;
        haze += g_hazes[i] > 0.0f ? covers : 0.0;
        drawn += covers * g_hazes[i];
    }
    if (FrameNumber() - frame > 1) {
        smooth = pixels, smoothHaze = haze, smoothDrawn = drawn;  // none were drawn just before
    }
    frame = FrameNumber();
    smooth += (pixels - smooth) * kSmoothing;
    smoothHaze += (haze - smoothHaze) * kSmoothing;
    smoothDrawn += (drawn - smoothDrawn) * kSmoothing;
    held->pixels = smooth;
    held->haze = smoothHaze;
    held->hazeDrawn = smoothDrawn;
}

}  // namespace
}  // namespace frontline::render

using namespace frontline;
using namespace frontline::render;

extern "C" void NativeEmittersBegin(const float view[3][4]) {
    g_started = PartStart();
    g_draws.clear();
    g_emitters.clear();
    g_emissions.clear();
    g_materials.clear();
    g_given.clear();
    g_places.clear();
    g_hazes.clear();
    g_particles = 0;
    g_texture = nullptr;
    std::memcpy(g_camera, view, sizeof(g_camera));
    std::memset(&g_uniforms, 0, sizeof(g_uniforms));
    std::memcpy(g_uniforms.proj, g_view.projection, sizeof(g_view.projection));
    std::memcpy(g_uniforms.fog, g_view.fog, sizeof(g_view.fog));
    std::memcpy(g_uniforms.fogColor, g_view.fogColor, sizeof(g_view.fogColor));
    // (By day, what was made for a night is left as it is.)
    static uint32_t s_tint;
    const uint32_t tint = g_worldTint.load(std::memory_order_relaxed);
    for (int c = 0; c < 4; c++) {
        g_uniforms.dim[c] = c < 3 && tint >> 24 == 0xFF ? (float)(tint >> c * 8 & 0xFF) / 128.0f : 1.0f;
    }
    if (tint != s_tint) {  // another stage: until the weapon in hand says how light it is there
        s_tint = tint;
        std::memcpy(g_light, g_uniforms.dim, sizeof(g_light));
    }
    std::memcpy(g_uniforms.light, g_light, sizeof(g_light));
    g_fog = g_view.fogType;
    TakeEffectLooksPreview();
    TakeFlashLooksPreview();
    TakeShots(view, g_flashes);
    g_nextFlash = 0;
    g_soft = false;
    g_shots.clear();
}

extern "C" void NativeSmokeLight(const float light[3]) {
    constexpr float kDay = 0.82f, kLeast = 0.3f, kMost = 1.1f;  // (1_1's, outdoors; it's never quite dark)
    for (int c = 0; c < 3; c++) {
        g_light[c] = std::clamp(light[c] / kDay, kLeast, kMost);
    }
}

extern "C" void NativeEmitterAdd(const NativeEmitter* from) {
    NativeEmitter e = *from;
    uint32_t particles = e.rate > 0 ? (uint32_t)(e.rate * e.numEmissions) : 0;
    if (particles == 0) {
        return;
    }
    SceneEmitter to = {};
    Compose(e.world, g_camera, to.place);
    const float away = to.place[0][3] * to.place[0][3] + to.place[1][3] * to.place[1][3] + to.place[2][3] * to.place[2][3];
    AddFlashes(away);
    const EffectLook* look = e.effect != 0 ? LookOf(e.effect) : PlacedLook(e);
    if (look != nullptr && CanDraw(*look, e.blend)) {
        if (look->size <= 0.0f) {
            return;
        }
        if (look->kind == EffectKind::kFlash) {
            AddFlashEffect(*look, e, look->size * 0.5f * (e.width + e.widthRange) * (1.0f + e.growth));
            return;
        }
    }
    const bool ours = look != nullptr && CanDraw(*look, e.blend);
    const float share = ours ? ShareOf(*look, e) : 1.0f;
    if (share < 1.0f) {
        static std::vector<NativeEmission> kept;
        if (look->kind == EffectKind::kPuff) {
            ThinPuff(e, share, kept);
        } else {
            Thin(e, share, kept);
        }
        particles = (uint32_t)(e.rate * e.numEmissions);
        if (particles == 0) {
            return;
        }
    }
    if (g_materials.empty() || e.texture != g_texture) {
        g_materials.push_back(MaterialFor(e.texture, &g_bicubic));
        g_texture = e.texture;
    }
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
    if (ours) {
        to.look[0] = look->size, to.look[1] = look->light, to.look[2] = look->cover, to.look[3] = look->ground;
        copy(to.tint, look->tint, 3);
        to.tint[3] = look->burst;
        to.kind = (uint32_t)look->kind;
        to.more[0] = look->own, to.more[1] = look->spray;
        // Where `most` leaves many out, the rest hide what those did (they're larger).
        to.more[2] = look->kind == EffectKind::kPuff ? 1.0f / std::max(share, 0.05f)
                     : look->most > 0.0f            ? std::max(0.2f * look->share / share, 1.0f)
                                                    : 1.0f;
        to.more[3] = FloatPicture() ? OverOf(*look) : 0.0f;
        g_soft |= look->kind != EffectKind::kPuff && look->kind != EffectKind::kChunks;
        if (look->ground > 0.0f && e.floor > NATIVE_NO_FLOOR) {
            for (int i = 0; i < 4; i++) {
                to.height[i] = e.world[i][2];
            }
            to.height[3] -= e.floor;
        } else {
            to.height[3] = 1e6f;
        }
    }
    g_emitters.push_back(to);
    g_emissions.insert(g_emissions.end(), e.emissions, e.emissions + e.numEmissions);
    const bool haze = ours && look->kind == EffectKind::kPuff && away < kHazeNear * kHazeNear;
    g_draws.push_back({.particles = particles, .blend = (uint8_t)e.blend, .bicubic = g_bicubic, .ours = ours,
                       .emitter = (uint32_t)g_emitters.size() - 1, .haze = haze});
    g_hazes.push_back(haze ? look->size * look->size : 0.0f);
    if (ours && look->flash > 0.0f) {
        AddFlashEffect(*look, *from, look->flash);
    }
    g_given.push_back(e);
    std::memcpy(g_places.emplace_back().data(), e.world, 64);
    g_particles += particles;
}

extern "C" void NativeEmittersEnd(void) {
    AddFlashes(0.0f);
    if (!g_draws.empty() && !InOtherView() && ViewRect(&g_viewport, &g_scissor)) {
        uint32_t most = 0;
        bool subtracts = false;
        for (const Draw& d : g_draws) {
            most = std::max(most, d.particles);
            subtracts |= d.blend == NATIVE_PARTICLES_SUBTRACT;
        }
        MakeQuads(most);
        HeldParticles held = {};
        held.systems = (uint32_t)g_draws.size();
        held.particles = g_particles;
        held.subtracts = subtracts;
        held.scissor = g_scissor;
        held.soft = g_soft;
        if (FastSmokeOn() || g_soft) {
            Cover(&held);
        }
        held.draw = ^(id<MTLRenderCommandEncoder> encoder, uint32_t divisor, uint32_t repeat, Those those) {
            Encode(encoder, divisor, repeat, those);
        };
        HoldParticles(held);
    }
    PartEnd(NATIVE_PART_PARTICLES, g_started);
}
