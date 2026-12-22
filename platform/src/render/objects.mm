// Props, characters and the weapon in hand (objects.h).

#include "objects.h"

#import <Metal/Metal.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "frontline/hooks.h"
#include "frontline/render.h"
#include "frontline/scene.h"
#include "geometry.h"
#include "gx/gx_efb.h"
#include "gx/gx_metal.h"
#include "gx/gx_state.h"
#include "mesh/mesh.h"
#include "mode.h"
#include "scene_gpu.h"
#include "scene_shader.h"
#include "types.h"
#undef BOOL

namespace frontline::render {
namespace {

// GPU memory for meshes of one kind, filled from the start. A block goes when
// no mesh in it is left; the GPU keeps it while a frame still draws from it.
constexpr uint32_t kBlockVertices = 1u << 16, kBlockIndices = 3u << 16;
struct Block {
    bool skinned;
    id<MTLBuffer> positions;  // props'
    id<MTLBuffer> vertices, indices;
    uint32_t numVertices, numIndices, maxVertices, maxIndices;
    uint32_t live;
};
std::vector<Block> g_blocks;
int g_filling[2] = {-1, -1};  // props', characters'

struct Mesh {
    uint32_t block;
    uint32_t firstVertex, numVertices, firstIndex, numIndices;
    // Verifying: where each of a character part's lists ends, to draw them one
    // by one as the old path does. In one draw, the GPU works out a texture's
    // level across the seams between them too, which changes a pixel or two.
    std::vector<uint32_t> ends;
};
std::vector<Mesh> g_meshes(1);  // by number; the first is none
std::unordered_map<uint32_t, uint32_t> g_byList;  // their numbers by their lists' addresses
std::vector<uint32_t> g_freeNumbers;

// The pass being put together (NativeObjectsBegin to End). Kept between
// passes for their memory.
struct Queued {
    uint32_t mesh;
    uint8_t cull;
    bool lit, bicubic;
};
std::vector<Queued> g_queue;
std::vector<SceneRecord> g_records;
std::vector<SceneObject> g_objects;
std::vector<uint32_t> g_objectBlended;  // their first blended vertices, or kNone
std::vector<float> g_transforms;        // 3 x 4 each
std::vector<short> g_blended;           // BlendedVertex each
std::vector<SceneMaterial> g_materials;
constexpr uint32_t kNone = ~0u;
ObjectUniforms g_uniforms;
float g_view[3][4];
uint32_t g_fog, g_cull;
int g_part;
uint64_t g_started;
bool g_blendedPass, g_corrected, g_bicubic, g_vertexColors;

constexpr int kBins[3] = {NATIVE_BIN_PROP, NATIVE_BIN_CHARACTER, NATIVE_BIN_VIEWMODEL};

// FRONTLINE_SCENE_IDS=1: says when a thing has no id, or two have the same.
void CheckId(const NativeObject& o) {
    static std::unordered_set<uint64_t> drawn, blended;  // (a prop can be in both of its passes)
    static uint32_t frame = ~0u, reported;
    if (gx::EfbFrame() != frame) {
        frame = gx::EfbFrame();
        if (frame % 600 == 0) {
            std::fprintf(stderr, "[ids] frame %u: %zu things, %u wrong so far\n", frame, drawn.size(), reported);
        }
        drawn.clear();
        blended.clear();
    }
    auto& seen = g_part == NATIVE_PART_PROPS && g_blendedPass ? blended : drawn;
    if (o.id != 0 && seen.insert((uint64_t)o.id << 32 | o.slot).second) {
        return;
    }
    if (reported++ < 40) {
        std::fprintf(stderr, "[ids] frame %u: part %d %s id %u slot %#x at %.2f %.2f %.2f\n", frame, g_part,
                     o.id == 0 ? "has no" : "shares", o.id, o.slot, o.world[3][0], o.world[3][1], o.world[3][2]);
    }
}

void Free(uint32_t number) {
    Mesh& m = g_meshes[number];
    Block& b = g_blocks[m.block];
    if (--b.live == 0 && (int)m.block != g_filling[b.skinned]) {
        b = {};
    }
    m = {};
    g_freeNumbers.push_back(number);
}

// A mesh of these triangles, made from the list at `list`. `positions` are a
// prop's, null for a character's (which has them in its vertices).
template <class Vertex>
uint32_t Add(const void* list, const std::vector<float>* positions, const std::vector<Vertex>& vertices,
             const std::vector<uint32_t>& indices) {
    const uint32_t key = PTR_TO_ADDR(list);
    const auto old = g_byList.find(key);
    if (old != g_byList.end()) {
        Free(old->second);
        g_byList.erase(old);
    }
    const uint32_t numVertices = (uint32_t)vertices.size(), numIndices = (uint32_t)indices.size();
    if (numIndices == 0) {
        return 0;
    }
    const bool skinned = positions == nullptr;
    int& filling = g_filling[skinned];
    if (filling < 0 || g_blocks[filling].numVertices + numVertices > g_blocks[filling].maxVertices ||
        g_blocks[filling].numIndices + numIndices > g_blocks[filling].maxIndices) {
        if (filling >= 0 && g_blocks[filling].live == 0) {
            g_blocks[filling] = {};
        }
        Block b = {};
        b.skinned = skinned;
        b.maxVertices = std::max(numVertices, kBlockVertices);
        b.maxIndices = std::max(numIndices, kBlockIndices);
        id<MTLDevice> device = gx::Device();
        if (!skinned) {
            b.positions = [device newBufferWithLength:b.maxVertices * 12 options:MTLResourceStorageModeShared];
        }
        b.vertices = [device newBufferWithLength:b.maxVertices * sizeof(Vertex) options:MTLResourceStorageModeShared];
        b.indices = [device newBufferWithLength:b.maxIndices * 4 options:MTLResourceStorageModeShared];
        size_t at = 0;
        while (at < g_blocks.size() && g_blocks[at].vertices != nil) {
            at++;
        }
        if (at == g_blocks.size()) {
            g_blocks.emplace_back();
        }
        g_blocks[at] = b;
        filling = (int)at;
    }
    Block& b = g_blocks[filling];
    const Mesh mesh = {(uint32_t)filling, b.numVertices, numVertices, b.numIndices, numIndices, {}};
    if (!skinned) {
        std::memcpy(static_cast<float*>(b.positions.contents) + b.numVertices * 3, positions->data(), numVertices * 12);
    }
    std::memcpy(static_cast<Vertex*>(b.vertices.contents) + b.numVertices, vertices.data(), numVertices * sizeof(Vertex));
    std::memcpy(static_cast<uint32_t*>(b.indices.contents) + b.numIndices, indices.data(), numIndices * 4);
    b.numVertices += numVertices;
    b.numIndices += numIndices;
    b.live++;
    uint32_t number;
    if (!g_freeNumbers.empty()) {
        number = g_freeNumbers.back();
        g_freeNumbers.pop_back();
        g_meshes[number] = mesh;
    } else {
        number = (uint32_t)g_meshes.size();
        g_meshes.push_back(mesh);
    }
    g_byList[key] = number;
    return number;
}

void Encode(id<MTLRenderCommandEncoder> e) {
    MTLViewport viewport;
    MTLScissorRect scissor;
    if (!gx::EfbRect(&viewport, &scissor)) {
        return;
    }
    // (An empty table still needs something to bind.)
    auto upload = [](const auto& table, uint32_t* offset) {
        using Row = typename std::decay_t<decltype(table)>::value_type;
        static const Row none = {};
        return table.empty() ? gx::EfbUpload(&none, sizeof(Row), offset)
                             : gx::EfbUpload(table.data(), (uint32_t)(table.size() * sizeof(Row)), offset);
    };
    uint32_t recordAt, objectAt, transformAt, materialAt, blendedAt;
    id<MTLBuffer> records = upload(g_records, &recordAt), objects = upload(g_objects, &objectAt);
    id<MTLBuffer> transforms = upload(g_transforms, &transformAt), materials = upload(g_materials, &materialAt);
    id<MTLBuffer> blended = upload(g_blended, &blendedAt);
    if (records == nil || objects == nil || transforms == nil || materials == nil || blended == nil) {
        return;
    }
    [e setDepthStencilState:gx::EfbDepthState()];
    [e setViewport:viewport];
    [e setScissorRect:scissor];
    [e setVertexBuffer:records offset:recordAt atIndex:kObjectRecords];
    [e setVertexBuffer:objects offset:objectAt atIndex:kObjectObjects];
    [e setVertexBuffer:transforms offset:transformAt atIndex:kObjectTransforms];
    [e setVertexBuffer:blended offset:blendedAt atIndex:kObjectBlended];
    [e setFragmentBytes:&g_uniforms length:sizeof(g_uniforms) atIndex:kObjectUniforms];
    [e setFragmentBuffer:records offset:recordAt atIndex:kObjectRecords];
    [e setFragmentBuffer:objects offset:objectAt atIndex:kObjectObjects];
    [e setFragmentBuffer:materials offset:materialAt atIndex:kObjectMaterials];

    gx::NativeCounts* counts = gx::EfbNativeCounts();
    PipelineKey key;
    key.blend = gx::EfbBlendKey();
    key.fog = g_fog;
    key.blended = g_blendedPass;
    key.corrected = g_corrected;
    key.skinned = g_part != NATIVE_PART_PROPS;
    const Block* block = nullptr;
    int lit = -1, bicubic = -1, cull = -1;
    for (uint32_t i = 0; i < g_queue.size(); i++) {
        const Queued& q = g_queue[i];
        const Mesh& m = g_meshes[q.mesh];
        if (q.lit != lit || q.bicubic != bicubic) {
            lit = key.lit = q.lit;
            bicubic = key.bicubic = q.bicubic;
            [e setRenderPipelineState:ScenePipeline(key, @"object_vertex", @"object_fragment")];
        }
        if (q.cull != cull) {
            cull = q.cull;
            [e setCullMode:cull == 1 ? MTLCullModeFront : cull == 2 ? MTLCullModeBack : MTLCullModeNone];
        }
        if (block != &g_blocks[m.block]) {
            block = &g_blocks[m.block];
            [e setVertexBuffer:block->positions offset:0 atIndex:kObjectPositions];
            [e setVertexBuffer:block->vertices offset:0 atIndex:kObjectVertices];
        }
        const uint32_t* end = m.ends.empty() ? &m.numIndices : m.ends.data();
        const uint32_t* const last = m.ends.empty() ? end + 1 : end + m.ends.size();
        for (uint32_t from = 0; end != last; from = *end++) {
            [e drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                          indexCount:*end - from
                           indexType:MTLIndexTypeUInt32
                         indexBuffer:block->indices
                   indexBufferOffset:(m.firstIndex + from) * 4
                       instanceCount:1
                          baseVertex:m.firstVertex
                        baseInstance:i];
        }
        if (counts != nullptr) {
            counts->draws++;
            counts->triangles += m.numIndices / 3;
        }
    }
}

}  // namespace

void ResetObjects() {
    g_blocks.clear();
    g_filling[0] = g_filling[1] = -1;
    g_meshes.assign(1, Mesh{});
    g_byList.clear();
    g_freeNumbers.clear();
    g_queue.clear();
    ResetSceneGpu();
}

}  // namespace frontline::render

using namespace frontline;
using namespace frontline::render;

extern "C" unsigned NativePropLoad(const NativeStrip* piece) {
    // Its GX list: 0x31 bytes of set-up, the draw's command and length, its
    // vertices' indices (position, normal, color, coordinate).
    static std::vector<float> positions;
    static std::vector<RigidVertex> vertices;
    static std::vector<uint32_t> indices;
    positions.clear();
    vertices.clear();
    indices.clear();
    const uint8_t* p = static_cast<const uint8_t*>(piece->list) + 0x31;
    const uint32_t op = p[0], count = Be16(p + 1);
    p += 3;
    if (!Triangles(op, count, 0, &indices)) {
        std::fprintf(stderr, "frontline: a prop's list draws %#x, which isn't triangles\n", op);
        return 0;
    }
    for (uint32_t i = 0; i < count; i++) {
        uint32_t at[4];
        for (uint32_t& index : at) {
            index = piece->wide ? Be16(p) : *p;
            p += piece->wide ? 2 : 1;
        }
        const uint8_t* xyz = static_cast<const uint8_t*>(piece->positions) + at[0] * 12;
        const uint8_t* st = static_cast<const uint8_t*>(piece->texCoords) + at[3] * 8;
        positions.insert(positions.end(), {BeFloat(xyz), BeFloat(xyz + 4), BeFloat(xyz + 8)});
        RigidVertex v = {};
        std::memcpy(v.nrm, static_cast<const uint8_t*>(piece->normals) + at[1] * 3, 3);
        std::memcpy(v.color, static_cast<const uint8_t*>(piece->colors) + at[2] * 4, 4);
        v.st[0] = BeFloat(st);
        v.st[1] = BeFloat(st + 4);
        vertices.push_back(v);
    }
    return Add(piece->list, &positions, vertices, indices);
}

extern "C" unsigned NativeSkinLoad(const NativeSkinList* lists, int count, const void* positions, const void* normals,
                                   const void* texCoords) {
    static std::vector<SkinVertex> vertices;
    static std::vector<uint32_t> indices;
    vertices.clear();
    indices.clear();
    std::vector<uint32_t> ends;
    std::vector<SkinList> parts;
    for (int i = 0; i < count; i++) {
        parts.push_back({static_cast<const uint8_t*>(lists[i].list), lists[i].size, lists[i].bones,
                         (uint32_t)lists[i].numBones});
    }
    if (count == 0 || !DecodeSkin(parts.data(), (uint32_t)count, static_cast<const uint8_t*>(positions),
                                  static_cast<const uint8_t*>(normals), static_cast<const uint8_t*>(texCoords),
                                  &vertices, &indices, &ends)) {
        if (count != 0) {
            std::fprintf(stderr, "frontline: a character's list isn't understood\n");
        }
        return 0;
    }
    const uint32_t mesh = Add(lists[0].list, nullptr, vertices, indices);
    if (Verifying() && mesh != 0) {
        g_meshes[mesh].ends = std::move(ends);
    }
    return mesh;
}

extern "C" int NativeObjectsBegin(int part, const float view[3][4], int blended) {
    if (!SceneReady()) {
        return 0;
    }
    g_started = gx::PerfListStart();
    g_part = part;
    g_blendedPass = blended != 0;
    g_corrected = NativeCorrectedLighting() != 0;
    g_queue.clear();
    g_records.clear();
    g_objects.clear();
    g_objectBlended.clear();
    g_transforms.clear();
    g_blended.clear();
    g_materials.clear();
    std::memcpy(g_view, view, sizeof(g_view));
    const gx::State& s = gx::g_state;
    std::memset(&g_uniforms, 0, sizeof(g_uniforms));
    std::memcpy(g_uniforms.fog, s.fog, sizeof(s.fog));
    for (int c = 0; c < 4; c++) {
        g_uniforms.fogColor[c] = s.fogColor[c] / 255.0f;
    }
    g_fog = s.fogType & 7;
    if (g_corrected) {
        g_uniforms.numPoints = mesh::ScenePoints(g_uniforms.points);
    }
    return 1;
}

extern "C" int NativeObjectAdd(const NativeObject* object) {
    static const bool checkIds = std::getenv("FRONTLINE_SCENE_IDS") != nullptr;
    if (checkIds) {
        CheckId(*object);
    }
    SceneObject o = {};
    if (object->projection != nullptr) {
        const float(*m)[4] = object->projection;  // (as GXSetProjection takes a perspective)
        const float terms[7] = {0.0f, m[0][0], m[0][2], m[1][1], m[1][2], m[2][2], m[2][3]};
        std::memcpy(o.proj, terms, sizeof(terms));
    } else {
        std::memcpy(o.proj, gx::g_state.projection, sizeof(gx::g_state.projection));
    }
    o.numLights = (uint32_t)object->numLights;
    for (int l = 0; l < object->numLights; l++) {
        for (int c = 0; c < 3; c++) {
            o.lightDir[l][c] = object->lightDir[l][c];
        }
        for (int c = 0; c < 4; c++) {
            o.lightColor[l][c] = object->lightColor[l][c] / 255.0f;
        }
    }
    for (int c = 0; c < 4; c++) {
        o.ambient[c] = object->ambient[c] / 255.0f;
        o.material[c] = object->material[c] / 255.0f;
    }
    // Its place, or its bones', as the view sees them.
    float seen[3][4];
    Compose(object->world, g_view, seen);
    const size_t at = g_transforms.size();
    o.transform = (uint32_t)(at / 12);
    if (object->bones == nullptr) {
        g_transforms.insert(g_transforms.end(), &seen[0][0], &seen[0][0] + 12);
    } else {
        g_transforms.resize(at + (size_t)object->numBones * 12);
        for (int b = 0; b < object->numBones; b++) {
            ComposeBone(object->bones[b], seen, reinterpret_cast<float(*)[4]>(&g_transforms[at + (size_t)b * 12]));
        }
    }
    g_objectBlended.push_back(object->blended != nullptr ? (uint32_t)(g_blended.size() / 6) : kNone);
    if (object->blended != nullptr) {
        g_blended.insert(g_blended.end(), object->blended[0], object->blended[0] + (size_t)object->numBlended * 6);
    }
    g_objects.push_back(o);
    return (int)g_objects.size() - 1;
}

extern "C" void NativeObjectMaterial(const void* texObj, const void* tlutObj, unsigned cull, int vertexColors) {
    SceneMaterial m;
    SceneTexture(texObj, tlutObj, &m, &g_bicubic);
    g_materials.push_back(m);
    g_cull = texObj != nullptr ? cull : gx::g_state.cullMode;
    g_vertexColors = vertexColors != 0;
}

extern "C" void NativeObjectPiece(unsigned mesh, int object) {
    if (mesh == 0 || mesh >= g_meshes.size() || g_cull == 3) {
        return;
    }
    SceneRecord r = {(uint32_t)object, (uint32_t)g_materials.size() - 1, 0};
    if (g_vertexColors) {
        r.material |= kRecordVertexColors;
    }
    if (g_objectBlended[(size_t)object] != kNone) {  // (the face, the one mesh its object has)
        r.material |= kRecordBlended;
        r.blended = g_objectBlended[(size_t)object] - g_meshes[mesh].firstVertex;
    }
    g_records.push_back(r);
    g_queue.push_back({mesh, (uint8_t)g_cull, !g_vertexColors && g_objects[(size_t)object].numLights != 0, g_bicubic});
}

extern "C" void NativeObjectsEnd(void) {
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
    gx::PerfListEnd(g_started, kBins[g_part - NATIVE_PART_PROPS]);
}
