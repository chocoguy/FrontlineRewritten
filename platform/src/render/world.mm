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
#include "frontline/render.h"
#include "frontline/scene.h"
#include "gx/gx_efb.h"
#include "gx/gx_metal.h"
#include "gx/gx_state.h"
#include "gx/gx_tint.h"
#include "geometry.h"
#include "mode.h"
#include "scene_gpu.h"
#include "scene_shader.h"
#include "types.h"
#undef BOOL

namespace frontline::render {
namespace {

struct Mesh {
    const void* owner;
    uint32_t firstChunk, numChunks;
    uint32_t firstVertex, numVertices;  // in the shared buffers, once packed
    std::vector<float> positions;       // until then
    std::vector<WorldVertex> vertices;
};

struct Chunk {
    const Mesh* mesh;  // null: a number not in use
    uint32_t firstVertex, numVertices;  // a strip of the mesh's
};

std::vector<std::unique_ptr<Mesh>> g_meshes;  // by their first chunk
std::vector<Chunk> g_chunks;                  // by number
// Every mesh's vertices, so that chunks of different compartments can share a
// draw. Made anew when one was added (Pack): the GPU may still be drawing a
// frame from the old ones.
id<MTLBuffer> g_positions, g_vertices;
bool g_packed;

// The pass being put together (NativeWorldBegin to End). Kept between passes
// for their memory.
struct Queued {
    uint32_t chunk;
    uint8_t cull;
    bool lit;
};
std::vector<Queued> g_queue;
std::vector<uint32_t> g_records;
std::vector<SceneMaterial> g_materials;
std::vector<WorldLights> g_lightSets;  // the first has none
uint32_t g_numIndices, g_cull, g_lights, g_fog;
uint64_t g_started;
WorldUniforms g_uniforms;
bool g_blended, g_bicubic;

id<MTLRenderPipelineState> PipelineFor(bool lit) {
    PipelineKey key;
    key.blend = gx::EfbBlendKey();
    key.blended = g_blended;
    key.lit = lit;
    key.bicubic = g_bicubic;
    key.fog = g_fog;
    return ScenePipeline(key, @"world_vertex", @"world_fragment");
}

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
    id<MTLBuffer> positions = [gx::Device() newBufferWithLength:room * 12 options:MTLResourceStorageModeShared];
    id<MTLBuffer> vertices = [gx::Device() newBufferWithLength:room * sizeof(WorldVertex)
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
    if (gx::EfbNativeCounts() != nullptr) {
        std::fprintf(stderr, "[perf] world: %zu compartments, %u vertices packed in %.2f ms\n", g_meshes.size(), at,
                     (clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - start) * 1e-6);
    }
}

void Encode(id<MTLRenderCommandEncoder> e) {
    MTLViewport viewport;
    MTLScissorRect scissor;
    if (!gx::EfbRect(&viewport, &scissor)) {
        return;
    }
    uint32_t indexOffset, recordOffset, materialOffset, lightOffset;
    id<MTLBuffer> indices = gx::EfbUpload(nullptr, g_numIndices * 4, &indexOffset);
    id<MTLBuffer> records = gx::EfbUpload(g_records.data(), (uint32_t)g_records.size() * 4, &recordOffset);
    id<MTLBuffer> materials =
        gx::EfbUpload(g_materials.data(), (uint32_t)(g_materials.size() * sizeof(SceneMaterial)), &materialOffset);
    id<MTLBuffer> lights =
        gx::EfbUpload(g_lightSets.data(), (uint32_t)(g_lightSets.size() * sizeof(WorldLights)), &lightOffset);
    if (indices == nil || records == nil || materials == nil || lights == nil) {
        return;
    }
    [e setDepthStencilState:gx::EfbDepthState()];
    [e setViewport:viewport];
    [e setScissorRect:scissor];
    [e setVertexBytes:&g_uniforms length:sizeof(g_uniforms) atIndex:kWorldUniforms];
    [e setFragmentBytes:&g_uniforms length:sizeof(g_uniforms) atIndex:kWorldUniforms];
    [e setVertexBuffer:g_positions offset:0 atIndex:kWorldPositions];
    [e setVertexBuffer:g_vertices offset:0 atIndex:kWorldVertices];
    [e setVertexBuffer:records offset:recordOffset atIndex:kWorldRecords];
    [e setFragmentBuffer:materials offset:materialOffset atIndex:kWorldMaterials];
    [e setFragmentBuffer:lights offset:lightOffset atIndex:kWorldLights];

    uint32_t* const out = reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(indices.contents) + indexOffset);
    gx::NativeCounts* counts = gx::EfbNativeCounts();
    uint32_t written = 0, drawn = 0;
    int lit = -1, cull = -1;
    for (size_t i = 0; i < g_queue.size(); i++) {
        const Queued& q = g_queue[i];
        const Chunk& c = g_chunks[q.chunk];
        if (q.lit != lit) {
            lit = q.lit;
            [e setRenderPipelineState:PipelineFor(q.lit)];
        }
        if (q.cull != cull) {
            cull = q.cull;
            [e setCullMode:cull == 1 ? MTLCullModeFront : cull == 2 ? MTLCullModeBack : MTLCullModeNone];
        }
        // The strip as triangles, not as a strip: the blob shadows redraw the
        // floor as triangles (BlobShadows.cpp), and a triangle's depths differ
        // in the last bits with the order of its corners.
        uint32_t* const to = out + written;
        const uint32_t first = c.mesh->firstVertex + c.firstVertex, count = c.numVertices - 2;
        for (uint32_t v = 0; v < count; v++) {
            to[v * 3] = first + v + (v & 1);
            to[v * 3 + 1] = first + v + 1 - (v & 1);
            to[v * 3 + 2] = first + v + 2;
        }
        written += count * 3;
        const Queued* next = i + 1 < g_queue.size() ? &g_queue[i + 1] : nullptr;
        if (next != nullptr && next->lit == q.lit && next->cull == q.cull) {
            continue;
        }
        [e drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                      indexCount:written - drawn
                       indexType:MTLIndexTypeUInt32
                     indexBuffer:indices
               indexBufferOffset:indexOffset + drawn * 4];
        if (counts != nullptr) {
            counts->draws++;
            counts->triangles += (written - drawn) / 3;
        }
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
}

}  // namespace frontline::render

using namespace frontline;
using namespace frontline::render;

extern "C" void NativeWorldLoad(const void* owner, const NativeStrip* strips, int count, unsigned* chunks) {
    NativeWorldFree(owner);
    const uint64_t start = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    auto mesh = std::make_unique<Mesh>();
    mesh->owner = owner;
    mesh->numChunks = (uint32_t)count;
    mesh->firstChunk = FreeNumbers(mesh->numChunks);
    if (g_chunks.size() < mesh->firstChunk + mesh->numChunks) {
        g_chunks.resize(mesh->firstChunk + mesh->numChunks);
    }
    // A strip is in its GX list: 0x32 bytes of set-up, its length, its vertices'
    // indices (position, normal, color, coordinate).
    uint32_t vertices = 0;
    for (int i = 0; i < count; i++) {
        vertices += strips[i].list != nullptr ? Be16(static_cast<const uint8_t*>(strips[i].list) + 0x32) : 0;
    }
    mesh->numVertices = vertices;
    mesh->positions.resize(vertices * 3);
    mesh->vertices.resize(vertices);
    float* pos = mesh->positions.data();
    WorldVertex* out = mesh->vertices.data();
    uint32_t base = 0;
    for (int i = 0; i < count; i++) {
        const NativeStrip& s = strips[i];
        const uint32_t number = mesh->firstChunk + (uint32_t)i, first = base;
        chunks[i] = number;
        if (s.list != nullptr) {
            const uint8_t* p = static_cast<const uint8_t*>(s.list) + 0x32;
            const uint32_t n = Be16(p);
            p += 2;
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
    if (std::getenv("FRONTLINE_PERF") != nullptr) {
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

extern "C" int NativeWorldBegin(const float view[3][4], int blended) {
    if (!SceneReady()) {
        return 0;
    }
    if (!g_packed) {
        Pack();
    }
    g_started = gx::PerfListStart();
    g_blended = blended != 0;
    g_queue.clear();
    g_materials.clear();
    g_records.resize(g_chunks.size());
    g_lightSets.assign(1, WorldLights{});
    g_numIndices = g_cull = g_lights = 0;
    g_bicubic = false;
    const gx::State& s = gx::g_state;
    std::memset(&g_uniforms, 0, sizeof(g_uniforms));
    std::memcpy(g_uniforms.view, view, sizeof(g_uniforms.view));
    std::memcpy(g_uniforms.proj, s.projection, sizeof(s.projection));
    std::memcpy(g_uniforms.fog, s.fog, sizeof(s.fog));
    for (int c = 0; c < 4; c++) {
        g_uniforms.fogColor[c] = s.fogColor[c] / 255.0f;
    }
    g_fog = s.fogType & 7;
    g_uniforms.tint = gx::g_worldTint.load(std::memory_order_relaxed);
    return 1;
}

extern "C" void NativeWorldMaterial(const void* texObj, const void* tlutObj, unsigned cull) {
    SceneMaterial m = {};
    if (texObj != nullptr) {
        // (The level's textures all have the same filters.)
        bool bicubic = false;
        SceneTexture(texObj, tlutObj, &m, &bicubic);
        g_bicubic |= bicubic;
    }
    g_materials.push_back(m);
    g_cull = cull;
}

extern "C" void NativeWorldLights(const void* const* lightObjs, int count) {
    g_lights = 0;
    if (count == 0) {
        return;
    }
    WorldLights set = {};
    set.count = (uint32_t)std::min(count, 3);
    for (uint32_t i = 0; i < set.count; i++) {
        const auto* l = static_cast<const gx::LightObj*>(lightObjs[i]);
        WorldLight& to = set.lights[i];
        for (int c = 0; c < 4; c++) {
            to.color[c] = l->color[c] / 255.0f;
        }
        for (int c = 0; c < 3; c++) {
            to.pos[c] = l->pos[c], to.dir[c] = l->dir[c], to.a[c] = l->a[c], to.k[c] = l->k[c];
        }
    }
    g_lights = (uint32_t)g_lightSets.size();
    g_lightSets.push_back(set);
}

extern "C" void NativeWorldChunk(unsigned chunk) {
    if (chunk >= g_chunks.size() || g_chunks[chunk].numVertices < 3) {
        return;
    }
    g_queue.push_back({chunk, (uint8_t)g_cull, g_lights != 0});
    g_records[chunk] = (uint32_t)(g_materials.size() - 1) | g_lights << 16;
    g_numIndices += (g_chunks[chunk].numVertices - 2) * 3;
}

extern "C" void NativeWorldEnd(void) {
    if (!g_queue.empty()) {
        const gx::EfbPass pass = gx::EfbOpen();
        id<MTLRenderCommandEncoder> e = Verifying() ? pass.verify : pass.encoder;
        if (e != nil) {
            Encode(e);
        }
        gx::EfbBoundOther();
        if (Verifying()) {
            gx::EfbNativeDrew();
        }
    }
    gx::PerfListEnd(g_started, NATIVE_BIN_WORLD);
}
