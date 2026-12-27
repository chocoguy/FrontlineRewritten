// The level drawn by the scene renderer (world.h).

#include "world.h"

#import <Metal/Metal.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "frontline/platform.h"
#include "frontline/scene.h"
#include "tint.h"
#include "geometry.h"
#include "objects.h"
#include "outputs.h"
#include "perf.h"
#include "rays.h"
#include "scene_gpu.h"
#include "scene_shader.h"
#include "types.h"
#include "os/os_internal.h"
#include "water.h"
#undef BOOL

namespace frontline::render {
namespace {

// What a chunk is drawn with, for the rays (rays.h).
struct Drawn {
    NativeTexture texture;
    bool textured, cull, blended;
};

struct Mesh {
    const void* owner;
    uint32_t firstChunk, numChunks;
    uint32_t firstVertex, numVertices;  // in the shared buffers, once packed
    std::vector<float> positions;       // until then
    std::vector<WorldVertex> vertices;
    std::vector<uint32_t> materials;  // by chunk (NATIVE_WATER_MATERIAL)
    bool water;                       // some of it is the water the GPU draws
    std::vector<Drawn> drawn;         // by chunk, with ray tracing on
};

struct Chunk {
    Mesh* mesh;  // null: a number not in use
    uint32_t firstVertex, numVertices;  // a strip of the mesh's
    uint32_t left;  // where in g_leftOut its triangles start, if some are the disc's water; else 0
};

std::vector<std::unique_ptr<Mesh>> g_meshes;  // by their first chunk
std::vector<Chunk> g_chunks;                  // by number
// Every mesh's vertices, so that chunks of different compartments can share a
// draw. Made anew when one was added (Pack): the GPU may still be drawing a
// frame from the old ones.
id<MTLBuffer> g_positions, g_vertices;
bool g_packed;
// The triangles of the disc's water, which the GPU's replaces (water.h): for
// each chunk that has some, whether each of its triangles is one.
std::vector<bool> g_leftOut;
bool g_waterFound;  // they've been looked for, with the settings there are

// The pass being put together (NativeWorldBegin to End). Kept between passes
// for their memory.
struct Queued {
    uint32_t chunk;
    uint8_t cull;
    bool lit;
    bool shine;  // it mirrors (rays.h ShinePass)
};
std::vector<Queued> g_queue;
std::vector<uint32_t> g_records;
std::vector<SceneMaterial> g_materials;
std::vector<WorldLights> g_lightSets;  // the first has none
uint32_t g_numIndices, g_cull, g_lights, g_fog;
uint64_t g_started;
WorldUniforms g_uniforms;
bool g_blended, g_bicubic, g_shines;

id<MTLRenderPipelineState> PipelineFor(bool lit, bool shine) {
    PipelineKey key;
    key.blend = g_blended ? Blend::kAlpha : Blend::kTested;
    key.lit = lit;
    key.rays = lit && LightPlaces() != nil;
    key.shine = shine;
    key.bicubic = g_bicubic;
    key.fog = g_fog;
    if (InOtherView()) {
        key = {.blend = Blend::kTested};
        return ScenePipeline(key, @"world_vertex", @"world_solid");
    }
    return ScenePipeline(key, @"world_vertex", @"world_fragment");
}

// The shadows being put together (NativeShadowsBegin to End).
struct Darkened {
    uint32_t chunk;
    uint16_t shadow;
    uint8_t cull;
};
std::vector<Darkened> g_darkened;
std::vector<SceneShadow> g_shadows;
std::vector<uint32_t> g_shadowRecords;  // by chunk: its material's row, 0 until it has one (that's the blob's)
std::vector<SceneMaterial> g_shadowMaterials;
uint32_t g_shadowIndices;
ShadowUniforms g_shadowUniforms;

// A place in the numbers for `count` more chunks.
uint32_t FreeNumbers(uint32_t count) {
    uint32_t at = 0;
    for (const auto& m : g_meshes) {
        if (m->firstChunk - at >= count) {
            break;
        }
        at = m->firstChunk + m->numChunks;
    }
    return at;
}

void Pack() {
    const uint64_t start = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    size_t total = 0;
    for (const auto& m : g_meshes) {
        total += m->numVertices;
    }
    const NSUInteger room = std::max<size_t>(total, 1);
    id<MTLBuffer> positions = [Device() newBufferWithLength:room * 12 options:MTLResourceStorageModeShared];
    id<MTLBuffer> vertices = [Device() newBufferWithLength:room * sizeof(WorldVertex)
                                                       options:MTLResourceStorageModeShared];
    float* pos = static_cast<float*>(positions.contents);
    WorldVertex* out = static_cast<WorldVertex*>(vertices.contents);
    uint32_t at = 0;
    for (const auto& m : g_meshes) {
        const bool fresh = !m->vertices.empty();
        const float* fromPos = fresh ? m->positions.data() : static_cast<const float*>(g_positions.contents) + m->firstVertex * 3;
        const WorldVertex* from =
            fresh ? m->vertices.data() : static_cast<const WorldVertex*>(g_vertices.contents) + m->firstVertex;
        if (m->numVertices != 0) {
            std::memcpy(pos + at * 3, fromPos, (size_t)m->numVertices * 12);
            std::memcpy(out + at, from, m->numVertices * sizeof(WorldVertex));
        }
        m->firstVertex = at;
        at += m->numVertices;
        m->positions = {};
        m->vertices = {};
    }
    g_positions = positions;
    g_vertices = vertices;
    g_packed = true;
    if (g_perf.on) {
        std::fprintf(stderr, "[perf] world: %zu compartments, %u vertices packed in %.2f ms\n", g_meshes.size(), at,
                     (clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - start) * 1e-6);
    }
}

// Finds the disc's water among the packed meshes, and has the water's map made.
void FindWater() {
    g_waterFound = true;
    g_leftOut.assign(1, false);
    for (Chunk& c : g_chunks) {
        c.left = 0;
    }
    for (const auto& m : g_meshes) {
        m->water = false;
    }
    const Water* water = WaterSettings();
    if (water == nullptr) {
        return;
    }
    os::RunAside(^{
        std::vector<WaterTriangle> level, wet;
        const float* const positions = static_cast<const float*>(g_positions.contents);
        for (const auto& m : g_meshes) {
            for (uint32_t i = 0; i < m->numChunks; i++) {
                Chunk& c = g_chunks[m->firstChunk + i];
                if (c.numVertices < 3) {
                    continue;
                }
                const bool may = std::find(water->materials.begin(), water->materials.end(), m->materials[i]) !=
                                 water->materials.end();
                const size_t left = g_leftOut.size();
                bool any = false;
                const float* p = positions + (m->firstVertex + c.firstVertex) * 3;
                for (uint32_t v = 0; v + 2 < c.numVertices; v++, p += 3) {
                    WaterTriangle t;
                    std::memcpy(t.p, p, sizeof(t.p));
                    float height;
                    const bool out = may && HeightOf(t, water->level, water->also, water->tolerance, &height);
                    if (out) {
                        t.p[0][2] = t.p[1][2] = t.p[2][2] = height;
                    }
                    (out ? wet : level).push_back(t);
                    any |= out;
                    if (may) {
                        g_leftOut.push_back(out);
                    }
                }
                if (any) {
                    c.left = (uint32_t)left;
                    m->water = true;
                } else {
                    g_leftOut.resize(left);
                }
            }
        }
        MakeWater(level, wet);
    });
}

// The level for the rays: with every chunk's material, and its triangles by the
// kind of their surface.
std::vector<SceneMaterial> g_rayMaterials;  // by chunk
std::vector<uint8_t> g_rayKinds;
bool g_raysHave, g_rayMaterialsNew;

uint8_t LookOf(uint32_t chunk, const Drawn& drawn) {
    bool holes = false;
    g_rayMaterials[chunk] = RayMaterialFor(drawn.textured ? &drawn.texture : nullptr, &holes);
    g_rayMaterialsNew = true;
    return (uint8_t)((drawn.cull ? kRayCull : 0) | (holes ? kRayHoles : 0) | (drawn.blended ? kRayBlended : 0));
}

void GiveRaysLevel() {
    g_raysHave = true;
    const uint64_t start = NowNanos();
    ClearRayLevel();
    SetRayLevelVertices(g_positions, g_vertices);
    g_rayMaterials.assign(g_chunks.size(), SceneMaterial{});
    g_rayKinds.assign(g_chunks.size(), 0);
    const float* const positions = static_cast<const float*>(g_positions.contents);
    const WorldVertex* const vertices = static_cast<const WorldVertex*>(g_vertices.contents);
    std::vector<uint32_t> indices[kRayKinds];
    for (const auto& m : g_meshes) {
        for (uint32_t i = 0; i < m->drawn.size(); i++) {
            const uint32_t number = m->firstChunk + i;
            const Chunk& c = g_chunks[number];
            if (c.numVertices < 3) {
                continue;
            }
            uint8_t kind = LookOf(number, m->drawn[i]);
            const uint32_t first = m->firstVertex + c.firstVertex;
            for (uint32_t v = 0; v < c.numVertices; v++) {
                kind |= vertices[first + v].color[3] <= 160 ? kRayHoles : 0;
            }
            g_rayKinds[number] = kind;
            for (uint32_t v = 0; v + 2 < c.numVertices; v++) {
                const float* p = positions + (first + v) * 3;
                const bool none = std::memcmp(p, p + 3, 12) == 0 || std::memcmp(p, p + 6, 12) == 0 ||
                                  std::memcmp(p + 3, p + 6, 12) == 0;  // (it only joins a strip's parts)
                if (none || (c.left != 0 && g_leftOut[c.left + v])) {
                    continue;
                }
                std::vector<uint32_t>& to = indices[kind];
                to.insert(to.end(), {first + v + (v & 1), first + v + 1 - (v & 1), first + v + 2});
            }
        }
        for (uint32_t kind = 0; kind < kRayKinds; kind++) {
            AddRayLevel(m->owner, (uint8_t)kind, indices[kind]);
            indices[kind].clear();
        }
    }
    if (g_perf.on) {
        std::fprintf(stderr, "[perf] rays: the level handed over in %.1f ms\n", (double)(NowNanos() - start) * 1e-6);
    }
}

void Prepare() {
    if (!g_packed) {
        Pack();
        g_waterFound = false;
    }
    if (!g_waterFound) {
        FindWater();
        g_raysHave = false;
    }
    if (InRayView()) {
        if (!g_raysHave) {
            GiveRaysLevel();
        }
        if (g_rayMaterialsNew) {
            SetRayLevelMaterials(g_rayMaterials);
            g_rayMaterialsNew = false;
        }
    }
}

// How many indices a chunk's strip takes as triangles, at the most.
uint32_t NumIndices(const Chunk& c) { return (c.numVertices - 2) * 3; }

// Writes them. (Strips are a third as many, and were no faster on either side.)
uint32_t* WriteIndices(const Chunk& c, uint32_t* to) {
    const uint32_t first = c.mesh->firstVertex + c.firstVertex, count = c.numVertices - 2;
    if (c.left != 0 && WaterOn()) {
        for (uint32_t v = 0; v < count; v++) {
            if (!g_leftOut[c.left + v]) {
                *to++ = first + v + (v & 1);
                *to++ = first + v + 1 - (v & 1);
                *to++ = first + v + 2;
            }
        }
        return to;
    }
    for (uint32_t v = 0; v < count; v++) {
        to[v * 3] = first + v + (v & 1);
        to[v * 3 + 1] = first + v + 1 - (v & 1);
        to[v * 3 + 2] = first + v + 2;
    }
    return to + count * 3;
}

// The triangles from `from` to `to` of the indices at `offset`.
void DrawRun(id<MTLRenderCommandEncoder> e, id<MTLBuffer> indices, uint32_t offset, uint32_t from, uint32_t to,
             uint32_t instance) {
    if (from == to) {
        return;  // (all of it was the disc's water)
    }
    [e drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                  indexCount:to - from
                   indexType:MTLIndexTypeUInt32
                 indexBuffer:indices
           indexBufferOffset:offset + from * 4
               instanceCount:1
                  baseVertex:0
                baseInstance:instance];
    PerfDrew((to - from) / 3);
}

// How the chunks that mirror lie, for the rays: whether they do now.
bool EncodeShine(id<MTLBuffer> records, uint32_t recordOffset, id<MTLBuffer> materials, uint32_t materialOffset,
                 const MTLViewport& viewport, const MTLScissorRect& scissor) {
    uint32_t count = 0, indexOffset;
    for (const Queued& q : g_queue) {
        count += q.shine ? NumIndices(g_chunks[q.chunk]) : 0;
    }
    id<MTLRenderCommandEncoder> e = count != 0 ? ShinePass(g_uniforms.view) : nil;
    id<MTLBuffer> indices = e != nil ? Upload(nullptr, count * 4, &indexOffset) : nil;
    if (indices == nil) {
        return false;
    }
    [e setRenderPipelineState:ScenePipeline({.blend = g_blended ? Blend::kReplace : Blend::kTested, .target = Target::kShine, .lit = true, .corrected = true},
                                            @"world_vertex", @"world_lies")];
    HalfView(e, viewport, scissor);
    [e setVertexBytes:&g_uniforms length:sizeof(g_uniforms) atIndex:kWorldUniforms];
    [e setVertexBuffer:g_positions offset:0 atIndex:kWorldPositions];
    [e setVertexBuffer:g_vertices offset:0 atIndex:kWorldVertices];
    [e setVertexBuffer:records offset:recordOffset atIndex:kWorldRecords];
    [e setFragmentBuffer:materials offset:materialOffset atIndex:kWorldMaterials];
    uint32_t* const out = reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(indices.contents) + indexOffset);
    uint32_t written = 0, drawn = 0;
    for (int cull = 0; cull < 2; cull++) {
        for (const Queued& q : g_queue) {
            if (q.shine && (q.cull != 0) == (cull != 0)) {
                written = (uint32_t)(WriteIndices(g_chunks[q.chunk], out + written) - out);
            }
        }
        [e setCullMode:cull != 0 ? MTLCullModeFront : MTLCullModeNone];
        DrawRun(e, indices, indexOffset, drawn, written, 0);
        drawn = written;
    }
    return true;
}

void Encode(id<MTLRenderCommandEncoder> e) {
    MTLViewport viewport;
    MTLScissorRect scissor;
    if (!ViewRect(&viewport, &scissor)) {
        return;
    }
    uint32_t indexOffset, recordOffset, materialOffset, lightOffset;
    id<MTLBuffer> indices = Upload(nullptr, g_numIndices * 4, &indexOffset);
    id<MTLBuffer> records = Upload(g_records.data(), (uint32_t)g_records.size() * 4, &recordOffset);
    id<MTLBuffer> materials =
        Upload(g_materials.data(), (uint32_t)(g_materials.size() * sizeof(SceneMaterial)), &materialOffset);
    id<MTLBuffer> lights =
        Upload(g_lightSets.data(), (uint32_t)(g_lightSets.size() * sizeof(WorldLights)), &lightOffset);
    if (indices == nil || records == nil || materials == nil || lights == nil) {
        return;
    }
    const bool shines = g_shines && EncodeShine(records, recordOffset, materials, materialOffset, viewport, scissor);
    if (shines) {
        [e setFragmentTexture:MirroredInShine(0) atIndex:kSurfaceMirrored];
        [e setFragmentTexture:MirroredInShine(1) atIndex:kSurfaceMirrored + 1];
    }
    [e setDepthStencilState:DepthState(true, !g_blended)];
    [e setViewport:viewport];
    [e setScissorRect:scissor];
    [e setVertexBytes:&g_uniforms length:sizeof(g_uniforms) atIndex:kWorldUniforms];
    [e setFragmentBytes:&g_uniforms length:sizeof(g_uniforms) atIndex:kWorldUniforms];
    [e setVertexBuffer:g_positions offset:0 atIndex:kWorldPositions];
    [e setVertexBuffer:g_vertices offset:0 atIndex:kWorldVertices];
    [e setVertexBuffer:records offset:recordOffset atIndex:kWorldRecords];
    [e setFragmentBuffer:materials offset:materialOffset atIndex:kWorldMaterials];
    [e setFragmentBuffer:lights offset:lightOffset atIndex:kWorldLights];
    [e setFragmentTexture:LightPlaces() atIndex:kSurfaceSeen];

    uint32_t* const out = reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(indices.contents) + indexOffset);
    uint32_t written = 0, drawn = 0;
    int lit = -1, cull = -1, shine = -1;
    for (size_t i = 0; i < g_queue.size(); i++) {
        const Queued& q = g_queue[i];
        if (q.lit != lit || q.shine != shine) {
            lit = q.lit;
            shine = q.shine;
            [e setRenderPipelineState:PipelineFor(q.lit, q.shine && shines)];
        }
        if (q.cull != cull) {
            cull = q.cull;
            // (A wall with one side stops the light from both.)
            [e setCullMode:cull != 0 && !InOtherView() ? MTLCullModeFront : MTLCullModeNone];
        }
        written = (uint32_t)(WriteIndices(g_chunks[q.chunk], out + written) - out);
        const Queued* next = i + 1 < g_queue.size() ? &g_queue[i + 1] : nullptr;
        if (next != nullptr && next->lit == q.lit && next->shine == q.shine && next->cull == q.cull) {
            continue;
        }
        DrawRun(e, indices, indexOffset, drawn, written, 0);
        drawn = written;
    }
}

// A draw for each shadow, and for each kind of culling in what it reaches.
void EncodeShadows(id<MTLRenderCommandEncoder> e) {
    MTLViewport viewport;
    MTLScissorRect scissor;
    if (!ViewRect(&viewport, &scissor)) {
        return;
    }
    uint32_t indexOffset, recordOffset, materialOffset, shadowOffset;
    id<MTLBuffer> indices = Upload(nullptr, g_shadowIndices * 4, &indexOffset);
    id<MTLBuffer> records =
        Upload(g_shadowRecords.data(), (uint32_t)g_shadowRecords.size() * 4, &recordOffset);
    id<MTLBuffer> materials = Upload(
        g_shadowMaterials.data(), (uint32_t)(g_shadowMaterials.size() * sizeof(SceneMaterial)), &materialOffset);
    id<MTLBuffer> shadows =
        Upload(g_shadows.data(), (uint32_t)(g_shadows.size() * sizeof(SceneShadow)), &shadowOffset);
    if (indices == nil || records == nil || materials == nil || shadows == nil) {
        return;
    }
    PipelineKey key;
    key.blend = Blend::kDarken;
    key.fog = g_view.fogType;
    [e setRenderPipelineState:ScenePipeline(key, @"shadow_vertex", @"shadow_fragment")];
    [e setDepthStencilState:DepthState(true, false)];
    [e setViewport:viewport];
    [e setScissorRect:scissor];
    [e setVertexBytes:&g_shadowUniforms length:sizeof(g_shadowUniforms) atIndex:kShadowUniforms];
    [e setVertexBuffer:g_positions offset:0 atIndex:kShadowPositions];
    [e setVertexBuffer:g_vertices offset:0 atIndex:kShadowVertices];
    [e setVertexBuffer:records offset:recordOffset atIndex:kShadowRecords];
    [e setVertexBuffer:shadows offset:shadowOffset atIndex:kShadowShadows];
    [e setFragmentBuffer:materials offset:materialOffset atIndex:kShadowMaterials];

    uint32_t* const out = reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(indices.contents) + indexOffset);
    uint32_t written = 0, drawn = 0;
    int cull = -1;
    for (size_t i = 0; i < g_darkened.size(); i++) {
        const Darkened& d = g_darkened[i];
        if (d.cull != cull) {
            cull = d.cull;
            [e setCullMode:cull != 0 ? MTLCullModeFront : MTLCullModeNone];
        }
        written = (uint32_t)(WriteIndices(g_chunks[d.chunk], out + written) - out);
        const Darkened* next = i + 1 < g_darkened.size() ? &g_darkened[i + 1] : nullptr;
        if (next != nullptr && next->shadow == d.shadow && next->cull == d.cull) {
            continue;
        }
        DrawRun(e, indices, indexOffset, drawn, written, d.shadow);
        drawn = written;
    }
}

}  // namespace

void ResetWorld() {
    g_meshes.clear();
    g_positions = g_vertices = nil;
    g_packed = false;
    g_chunks.clear();
    g_queue.clear();
    g_darkened.clear();
    g_leftOut.clear();
    g_waterFound = false;
    g_raysHave = g_rayMaterialsNew = false;
    g_rayMaterials.clear();
    g_rayKinds.clear();
}

void WaterChanged() { g_waterFound = false; }

}  // namespace frontline::render

using namespace frontline;
using namespace frontline::render;

extern "C" void NativeWorldLoad(const void* owner, const NativeStrip* strips, int count, unsigned* chunks) {
    os::NoteLoad(os::kLoadWorld);
    NativeWorldFree(owner);
    const uint64_t start = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    auto mesh = std::make_unique<Mesh>();
    mesh->owner = owner;
    mesh->numChunks = (uint32_t)count;
    mesh->firstChunk = FreeNumbers(mesh->numChunks);
    if (g_chunks.size() < mesh->firstChunk + mesh->numChunks) {
        g_chunks.resize(mesh->firstChunk + mesh->numChunks);
    }
    uint32_t vertices = 0;
    for (int i = 0; i < count; i++) {
        vertices += strips[i].indices != nullptr ? (uint32_t)strips[i].count : 0;
    }
    mesh->numVertices = vertices;
    mesh->positions.resize(vertices * 3);
    mesh->vertices.resize(vertices);
    mesh->materials.resize((size_t)count);
    if (RayTracing()) {
        mesh->drawn.resize((size_t)count);
        for (int i = 0; i < count; i++) {
            const NativeStrip& s = strips[i];
            mesh->drawn[(size_t)i] = {s.texture != nullptr ? *s.texture : NativeTexture{}, s.texture != nullptr,
                                      s.cull != 0, s.blended != 0};
        }
    }
    float* pos = mesh->positions.data();
    WorldVertex* out = mesh->vertices.data();
    uint32_t base = 0;
    for (int i = 0; i < count; i++) {
        const NativeStrip& s = strips[i];
        const uint32_t number = mesh->firstChunk + (uint32_t)i, first = base;
        chunks[i] = number;
        mesh->materials[(size_t)i] = s.material;
        if (s.indices != nullptr) {
            const uint8_t* p = static_cast<const uint8_t*>(s.indices);
            const uint32_t n = (uint32_t)s.count;
            for (uint32_t v = 0; v < n; v++) {
                uint32_t at[4];
                for (uint32_t& index : at) {
                    index = s.wide ? Be16(p) : *p;
                    p += s.wide ? 2 : 1;
                }
                const uint8_t* xyz = static_cast<const uint8_t*>(s.positions) + at[0] * 12;
                const uint8_t* st = static_cast<const uint8_t*>(s.texCoords) + at[3] * 8;
                for (int c = 0; c < 3; c++) {
                    *pos++ = BeFloat(xyz + c * 4);
                }
                std::memcpy(out->nrm, static_cast<const uint8_t*>(s.normals) + at[1] * 3, 3);
                out->pad = 0;
                std::memcpy(out->color, static_cast<const uint8_t*>(s.colors) + at[2] * 4, 4);
                out->st[0] = BeFloat(st);
                out->st[1] = BeFloat(st + 4);
                out->chunk = number;
                out++;
            }
            base += n;
        }
        g_chunks[number] = {mesh.get(), first, base - first};
    }
    g_packed = false;
    if (g_perf.on) {
        std::fprintf(stderr, "[perf] world: compartment of %d chunks, %u vertices made in %.2f ms\n", count,
                     vertices, (clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - start) * 1e-6);
    }
    g_meshes.push_back(std::move(mesh));
    std::sort(g_meshes.begin(), g_meshes.end(), [](const auto& a, const auto& b) { return a->firstChunk < b->firstChunk; });
}

extern "C" void NativeWorldFree(const void* owner) {
    for (size_t i = 0; i < g_meshes.size(); i++) {
        if (g_meshes[i]->owner == owner) {
            const Mesh& m = *g_meshes[i];
            std::fill_n(g_chunks.begin() + m.firstChunk, m.numChunks, Chunk{});
            g_meshes.erase(g_meshes.begin() + (ptrdiff_t)i);
            return;
        }
    }
}

extern "C" void NativeRaysShown(const void* owner) {
    if (InRayView()) {
        Prepare();
        ShowRayLevel(owner);
    }
}

extern "C" void NativeRaysChunk(unsigned chunk, const NativeTexture* texture, int cull, int blended) {
    if (!InRayView() || chunk >= g_chunks.size() || g_chunks[chunk].mesh == nullptr) {
        return;
    }
    Mesh& mesh = *g_chunks[chunk].mesh;
    if (mesh.drawn.empty()) {
        return;
    }
    Drawn& drawn = mesh.drawn[chunk - mesh.firstChunk];
    const Drawn now = {texture != nullptr ? *texture : NativeTexture{}, texture != nullptr, cull != 0, blended != 0};
    if (now.textured == drawn.textured && now.texture.texels == drawn.texture.texels &&
        now.texture.made == drawn.texture.made && now.cull == drawn.cull && now.blended == drawn.blended) {
        return;
    }
    drawn = now;
    // (A pane that's broken has holes where it had none: then the triangles go
    // with others.)
    if (const uint8_t kind = LookOf(chunk, now); (kind | g_rayKinds[chunk]) != g_rayKinds[chunk]) {
        g_raysHave = false;
    }
}

extern "C" int NativeWaterIn(const void* owner) {
    Prepare();
    if (!WaterOn()) {
        return 0;
    }
    const auto at = std::find_if(g_meshes.begin(), g_meshes.end(), [&](const auto& m) { return m->owner == owner; });
    return at != g_meshes.end() && (*at)->water;
}

extern "C" void NativeWorldBegin(const float view[3][4], int blended) {
    Prepare();
    g_started = PartStart();
    g_blended = blended != 0;
    g_queue.clear();
    g_materials.clear();
    g_records.resize(g_chunks.size());
    g_lightSets.assign(1, WorldLights{});
    g_numIndices = g_cull = g_lights = 0;
    g_bicubic = g_shines = false;
    std::memset(&g_uniforms, 0, sizeof(g_uniforms));
    std::memcpy(g_uniforms.view, view, sizeof(g_uniforms.view));
    std::memcpy(g_uniforms.proj, g_view.projection, sizeof(g_view.projection));
    std::memcpy(g_uniforms.fog, g_view.fog, sizeof(g_view.fog));
    std::memcpy(g_uniforms.fogColor, g_view.fogColor, sizeof(g_view.fogColor));
    g_fog = g_view.fogType;
    g_uniforms.tint = g_worldTint.load(std::memory_order_relaxed);
    if (!g_blended && !InOtherView()) {
        NoteView(view);
        NoteRayView(view);
    }
}

extern "C" void NativeWorldMaterial(const NativeTexture* texture, int cull) {
    bool bicubic;
    g_materials.push_back(MaterialFor(texture, &bicubic));
    g_bicubic |= bicubic;  // (the level's textures all have the same filters)
    g_cull = (uint32_t)cull;
}

extern "C" void NativeWorldLights(const NativeLight* const* lights, int count) {
    g_lights = 0;
    if (count == 0) {
        return;
    }
    WorldLights set = {};
    set.count = (uint32_t)std::min(count, (int)NATIVE_MAX_WALL_LIGHTS);
    static_assert(sizeof(set.lights) / sizeof(set.lights[0]) == NATIVE_MAX_WALL_LIGHTS);
    for (uint32_t i = 0; i < set.count; i++) {
        const NativeLight* l = lights[i];
        WorldLight& to = set.lights[i];
        for (int c = 0; c < 4; c++) {
            to.color[c] = l->color[c] / 255.0f;
        }
        for (int c = 0; c < 3; c++) {
            to.pos[c] = l->pos[c], to.dir[c] = l->dir[c], to.a[c] = l->angle[c], to.k[c] = l->distance[c];
        }
        float radius = 0.0f;
        float color[4];
        const int which = SceneLightAt(l->pos, &radius, color);
        if (which >= 0 && RaysOn()) {
            std::memcpy(to.color, color, 12);  // (unlike the game's, not cut off at 1)
            to.a[3] = color[3];
        }
        to.pos[3] = (float)which;
        to.dir[3] = radius * kLightReach;
    }
    g_lights = (uint32_t)g_lightSets.size();
    g_lightSets.push_back(set);
}

extern "C" void NativeWorldChunk(unsigned chunk) {
    if (chunk >= g_chunks.size() || g_chunks[chunk].numVertices < 3) {
        return;
    }
    const bool shine = g_materials.back().share > 0.0f && !InOtherView();
    g_shines |= shine;
    g_queue.push_back({chunk, (uint8_t)g_cull, g_lights != 0, shine});
    g_records[chunk] = (uint32_t)(g_materials.size() - 1) | g_lights << 16;
    g_numIndices += NumIndices(g_chunks[chunk]);
}

extern "C" void NativeWorldEnd(void) {
    if (!g_queue.empty() && !(InOtherView() && g_blended)) {
        Encode(OpenPicture(For::kScene));
    }
    PartEnd(NATIVE_PART_WORLD, g_started);
}

extern "C" void NativeShadowsBegin(const float view[3][4], const NativeTexture* blob) {
    Prepare();
    g_started = PartStart();
    g_darkened.clear();
    g_shadows.clear();
    g_shadowRecords.assign(g_chunks.size(), 0);
    bool bicubic;  // (a mask: never)
    g_shadowMaterials.assign(1, MaterialFor(blob, &bicubic));
    g_shadowIndices = 0;
    std::memcpy(g_shadowUniforms.view, view, sizeof(g_shadowUniforms.view));
    std::memcpy(g_shadowUniforms.proj, g_view.projection, sizeof(g_view.projection));
    std::memcpy(g_shadowUniforms.fog, g_view.fog, sizeof(g_view.fog));
}

extern "C" void NativeShadowAdd(const NativeShadow* shadow) {
    SceneShadow s = {};
    std::memcpy(s.across, shadow->across, sizeof(s.across));
    std::memcpy(s.down, shadow->down, sizeof(s.down));
    s.fade = shadow->fade;
    s.scorch = shadow->scorch;
    g_shadows.push_back(s);
}

extern "C" void NativeShadowChunk(unsigned chunk, const NativeTexture* texture, int cull) {
    if (chunk >= g_chunks.size() || g_chunks[chunk].numVertices < 3 || g_shadows.empty()) {
        return;
    }
    uint32_t& record = g_shadowRecords[chunk];
    if (record == 0) {
        record = (uint32_t)g_shadowMaterials.size();
        bool bicubic;
        g_shadowMaterials.push_back(MaterialFor(texture, &bicubic));
    }
    g_darkened.push_back({chunk, (uint16_t)(g_shadows.size() - 1), (uint8_t)cull});
    g_shadowIndices += NumIndices(g_chunks[chunk]);
}

extern "C" void NativeShadowsEnd(void) {
    if (!g_darkened.empty() && !InOtherView()) {
        EncodeShadows(OpenPicture(For::kScene));
    }
    PartEnd(NATIVE_PART_SHADOWS, g_started);
}
