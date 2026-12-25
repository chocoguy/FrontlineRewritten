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
#include "frontline/models.h"
#include "frontline/platform.h"
#include "frontline/scene.h"
#include "geometry.h"
#include "os/os_internal.h"
#include "outputs.h"
#include "perf.h"
#include "rays.h"
#include "scene_gpu.h"
#include "scene_shader.h"
#include "stickers_file.h"
#include "textures.h"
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
    float low[3], high[3];  // in its own space, or its first vertex's bone's
    uint8_t bone;
};
std::vector<Mesh> g_meshes(1);  // by number; the first is none
std::unordered_map<uint32_t, uint32_t> g_byList;  // their numbers by their lists' addresses
std::vector<uint32_t> g_freeNumbers;
std::vector<uint32_t> g_stickerMeshes;
std::vector<id<MTLTexture>> g_modelMaterials;  // our models' (NativeModelPieces), by number

// The pass being put together (NativeObjectsBegin to End). Kept between
// passes for their memory.
struct Queued {
    uint32_t mesh;
    uint8_t cull;
    bool lit, bicubic;
    bool paint;  // a sticker, which blends among what doesn't
    bool holes;  // (for the rays) its texture has some
    enum : uint8_t { kDull, kFlat, kAround } shine;  // it mirrors (rays.h ShinePass, MirrorAround)
};
std::vector<Queued> g_queue;
std::vector<SceneRecord> g_records;
std::vector<SceneObject> g_objects;
std::vector<uint64_t> g_ids;            // (NativeObject::id and slot)
std::vector<uint32_t> g_objectBlended;  // their first blended vertices, or kNone
std::vector<float> g_transforms;        // 3 x 4 each
std::vector<short> g_blended;           // BlendedVertex each
std::vector<SceneMaterial> g_materials;
constexpr uint32_t kNone = ~0u;
ObjectUniforms g_uniforms;
float g_camera[3][4];
uint32_t g_fog, g_cull;
int g_part;
uint64_t g_started;
// The scene's point lights this frame (NativeSceneLights).
float g_points[NATIVE_MAX_POINT_LIGHTS][2][4];
uint32_t g_numPoints;
bool g_blendedPass, g_corrected, g_bicubic, g_vertexColors;

// The weapon in hand is in front of everything: it has this much of the depth
// range to itself, at its front. (A power of two, which leaves its depths as
// exact as they were. In the scene, it's within a thousandth of the nearest
// anything is drawn.)
constexpr double kWeaponDepth = 1.0 / 1024;

// For the motion: this frame's solid things and the last's, with their bones as
// their views saw them. Known by id, slot and view.
struct Thing {
    uint64_t key;
    uint64_t pose;  // its place, bones and blended vertices, as a hash: the same if it stood still
    float proj[8];
    uint32_t transform, numTransforms;
    uint32_t blended, numBlended;  // its first, or kNone
    uint32_t id, view;
    bool weapon;
};
struct Things {
    std::vector<Thing> things;
    std::vector<std::pair<uint32_t, uint32_t>> pieces;  // a mesh, and the thing it's of
    std::vector<float> transforms;
    std::vector<short> blended;
    std::unordered_map<uint64_t, uint32_t> byKey;

    void Clear() {
        things.clear();
        pieces.clear();
        transforms.clear();
        blended.clear();
        byKey.clear();
    }
};
Things g_things[2];
int g_thisFrame;
struct Identity {
    uint64_t pose;
    uint32_t id, slot;
};
std::vector<Identity> g_identities;  // the pass's objects'
uint32_t g_viewNumber;                    // the pass's (NoteView)
bool g_moving;                       // the pass's things are for the motion

// For the rays (rays.h): the pass's objects' places, and what tells one from another
// and whether it moved.
std::vector<float> g_places;
std::vector<uint64_t> g_keys, g_poses;
std::vector<RayPiece> g_rayPieces;
bool g_holes, g_shines, g_shinesAround;

uint64_t Hash(uint64_t hash, const void* data, size_t bytes) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    for (; bytes >= 8; bytes -= 8, p += 8) {
        uint64_t word;
        std::memcpy(&word, p, 8);
        hash = (hash ^ word) * 0x9E3779B97F4A7C15ull;
        hash ^= hash >> 29;
    }
    for (; bytes != 0; bytes--, p++) {
        hash = (hash ^ *p) * 0x100000001b3ull;
    }
    return hash;
}

uint64_t BonesOf(const NativeObject& o, uint64_t hash = 0xcbf29ce484222325ull) {
    if (o.bones != nullptr) {
        hash = Hash(hash, o.bones, (size_t)o.numBones * 48);
    }
    if (o.blended != nullptr) {
        hash = Hash(hash, o.blended, (size_t)o.numBlended * 12);
    }
    return hash;
}

uint64_t PoseOf(const NativeObject& o) { return BonesOf(o, Hash(0xcbf29ce484222325ull, o.world, 64)); }

// Hands the pass's things to the rays.
void GiveRays() {
    g_rayPieces.clear();
    for (size_t i = 0; i < g_queue.size(); i++) {
        const Queued& q = g_queue[i];
        const Mesh& m = g_meshes[q.mesh];
        const Block& b = g_blocks[m.block];
        const uint32_t material = g_records[i].material;
        g_rayPieces.push_back({{q.mesh, b.positions, b.vertices, b.indices, m.firstVertex, m.numVertices, m.firstIndex,
                                m.numIndices},
                               g_records[i].object,
                               g_materials[material & 0xFFFFu],
                               (uint8_t)((q.cull != 0 ? kRayCull : 0) | (q.holes ? kRayHoles : 0)),
                               (material & kRecordVertexColors) != 0});
    }
    AddRayThings({g_part != NATIVE_PART_PROPS, g_part == NATIVE_PART_PROPS && g_blendedPass, &g_objects, &g_transforms,
                  &g_places, &g_objectBlended, &g_blended, &g_poses, &g_keys, &g_rayPieces});
}

// Keeps the pass's things for the motion.
void KeepThings() {
    Things& t = g_things[g_thisFrame];
    const uint32_t first = (uint32_t)t.things.size(), transforms = (uint32_t)(t.transforms.size() / 12),
                   blended = (uint32_t)(t.blended.size() / 6);
    for (size_t i = 0; i < g_objects.size(); i++) {
        const SceneObject& o = g_objects[i];
        const Identity& who = g_identities[i];
        Thing to = {};
        to.key = ((uint64_t)who.id << 32 | who.slot) ^ (uint64_t)g_viewNumber << 60;
        to.pose = who.pose;
        std::memcpy(to.proj, o.proj, sizeof(to.proj));
        const bool last = i + 1 == g_objects.size();
        to.transform = transforms + o.transform;
        to.numTransforms = (last ? (uint32_t)(g_transforms.size() / 12) : g_objects[i + 1].transform) - o.transform;
        to.blended = kNone;
        if (g_objectBlended[i] != kNone) {
            uint32_t end = (uint32_t)(g_blended.size() / 6);
            for (size_t next = i + 1; next < g_objects.size(); next++) {
                if (g_objectBlended[next] != kNone) {
                    end = g_objectBlended[next];
                    break;
                }
            }
            to.blended = blended + g_objectBlended[i];
            to.numBlended = end - g_objectBlended[i];
        }
        to.id = who.id;
        to.view = g_viewNumber;
        to.weapon = g_part == NATIVE_PART_WEAPON;
        t.byKey[to.key] = (uint32_t)t.things.size();
        t.things.push_back(to);
    }
    t.transforms.insert(t.transforms.end(), g_transforms.begin(), g_transforms.end());
    t.blended.insert(t.blended.end(), g_blended.begin(), g_blended.end());
    for (size_t i = 0; i < g_queue.size(); i++) {
        t.pieces.push_back({g_queue[i].mesh, first + g_records[i].object});
    }
}

// FRONTLINE_SCENE_IDS=1: says when a thing has no id, or two have the same.
void CheckId(const NativeObject& o) {
    static std::unordered_set<uint64_t> drawn, blended;  // (a prop can be in both of its passes)
    static uint32_t frame = ~0u, reported;
    if (FrameNumber() != frame) {
        frame = FrameNumber();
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

bool g_keepReplaced;  // KeepReplacedMeshes

void Clear(Block& b) {
    LetGoRayMemory(b.positions);
    LetGoRayMemory(b.vertices);
    LetGoRayMemory(b.indices);
    b = {};
}

void Free(uint32_t number) {
    if (g_keepReplaced) {
        return;
    }
    Mesh& m = g_meshes[number];
    Block& b = g_blocks[m.block];
    ForgetRayMesh(number);
    if (--b.live == 0 && (int)m.block != g_filling[b.skinned]) {
        Clear(b);
    }
    m = {};
    g_freeNumbers.push_back(number);
}

// A mesh of these triangles, made from the list at `list` (null: from none in
// the game's memory, so nothing replaces it). `positions` are a prop's, null for a character's (which has them in its vertices).
template <class Vertex>
uint32_t Add(const void* list, const std::vector<float>* positions, const std::vector<Vertex>& vertices,
             const std::vector<uint32_t>& indices) {
    os::NoteLoad(os::kLoadMesh);
    const uint32_t key = PTR_TO_ADDR(list);
    const auto old = key != 0 ? g_byList.find(key) : g_byList.end();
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
            Clear(g_blocks[filling]);
        }
        Block b = {};
        b.skinned = skinned;
        b.maxVertices = std::max(numVertices, kBlockVertices);
        b.maxIndices = std::max(numIndices, kBlockIndices);
        id<MTLDevice> device = Device();
        if (!skinned) {
            b.positions = [device newBufferWithLength:b.maxVertices * 12 options:MTLResourceStorageModeShared];
        }
        b.vertices = [device newBufferWithLength:b.maxVertices * sizeof(Vertex) options:MTLResourceStorageModeShared];
        b.indices = [device newBufferWithLength:b.maxIndices * 4 options:MTLResourceStorageModeShared];
        RayMemory(b.positions);
        RayMemory(b.vertices);
        RayMemory(b.indices);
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
    Mesh mesh = {(uint32_t)filling, b.numVertices, numVertices, b.numIndices, numIndices};
    std::fill_n(mesh.low, 3, 1e9f);
    std::fill_n(mesh.high, 3, -1e9f);
    for (size_t i = 0; i < vertices.size(); i++) {
        for (int c = 0; c < 3; c++) {
            float at;
            if constexpr (std::is_same_v<Vertex, SkinVertex>) {
                mesh.bone = vertices[0].bone;
                at = vertices[i].pos[c] / 16384.0f;
            } else {
                at = (*positions)[i * 3 + (size_t)c];
            }
            mesh.low[c] = std::min(mesh.low[c], at);
            mesh.high[c] = std::max(mesh.high[c], at);
        }
    }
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
    if (key != 0) {
        g_byList[key] = number;
    }
    return number;
}

// Draws a piece, whose block's vertices are set.
void DrawPiece(id<MTLRenderCommandEncoder> e, const Mesh& m, uint32_t record) {
    [e drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                  indexCount:m.numIndices
                   indexType:MTLIndexTypeUInt32
                 indexBuffer:g_blocks[m.block].indices
           indexBufferOffset:m.firstIndex * 4
               instanceCount:1
                  baseVertex:m.firstVertex
                baseInstance:record];
    PerfDrew(m.numIndices / 3);
}

void Encode(id<MTLRenderCommandEncoder> e) {
    MTLViewport viewport;
    MTLScissorRect scissor;
    if (!ViewRect(&viewport, &scissor)) {
        return;
    }
    // (An empty table still needs something to bind.)
    auto upload = [](const auto& table, uint32_t* offset) {
        using Row = typename std::decay_t<decltype(table)>::value_type;
        static const Row none = {};
        return table.empty() ? Upload(&none, sizeof(Row), offset)
                             : Upload(table.data(), (uint32_t)(table.size() * sizeof(Row)), offset);
    };
    uint32_t recordAt, objectAt, transformAt, materialAt, blendedAt;
    id<MTLBuffer> records = upload(g_records, &recordAt), objects = upload(g_objects, &objectAt);
    id<MTLBuffer> transforms = upload(g_transforms, &transformAt), materials = upload(g_materials, &materialAt);
    id<MTLBuffer> blended = upload(g_blended, &blendedAt);
    if (records == nil || objects == nil || transforms == nil || materials == nil || blended == nil) {
        return;
    }
    const bool blends = g_part != NATIVE_PART_PROPS || g_blendedPass, solid = InOtherView();
    // (Characters blend, to fade, but hide what's behind them all the same.)
    [e setDepthStencilState:DepthState(true, g_part != NATIVE_PART_PROPS || !g_blendedPass)];
    if (g_part == NATIVE_PART_WEAPON) {
        viewport.zfar = kWeaponDepth;
    }
    const auto bind = [&](id<MTLRenderCommandEncoder> to) {
        [to setVertexBuffer:records offset:recordAt atIndex:kObjectRecords];
        [to setVertexBuffer:objects offset:objectAt atIndex:kObjectObjects];
        [to setVertexBuffer:transforms offset:transformAt atIndex:kObjectTransforms];
        [to setVertexBuffer:blended offset:blendedAt atIndex:kObjectBlended];
        [to setFragmentBytes:&g_uniforms length:sizeof(g_uniforms) atIndex:kObjectUniforms];
        [to setFragmentBuffer:records offset:recordAt atIndex:kObjectRecords];
        [to setFragmentBuffer:objects offset:objectAt atIndex:kObjectObjects];
        [to setFragmentBuffer:materials offset:materialAt atIndex:kObjectMaterials];
    };
    // How what mirrors lies, for the rays.
    id<MTLRenderCommandEncoder> const lies = g_shines ? ShinePass(g_camera) : nil;
    if (lies != nil) {
        bind(lies);
        HalfView(lies, viewport, scissor);
        [lies setRenderPipelineState:ScenePipeline({.blend = Blend::kReplace, .target = Target::kShine, .lit = true,
                                                    .corrected = true, .skinned = g_part != NATIVE_PART_PROPS},
                                                   @"object_vertex", @"object_lies")];
        for (uint32_t i = 0; i < g_queue.size(); i++) {
            const Queued& q = g_queue[i];
            if (q.shine == Queued::kFlat) {
                const Block& b = g_blocks[g_meshes[q.mesh].block];
                [lies setVertexBuffer:b.positions offset:0 atIndex:kObjectPositions];
                [lies setVertexBuffer:b.vertices offset:0 atIndex:kObjectVertices];
                [lies setCullMode:q.cull != 0 ? MTLCullModeFront : MTLCullModeNone];
                DrawPiece(lies, g_meshes[q.mesh], i);
            }
        }
        [e setFragmentTexture:MirroredInShine(0) atIndex:kSurfaceMirrored];
        [e setFragmentTexture:MirroredInShine(1) atIndex:kSurfaceMirrored + 1];
    }
    if (g_shinesAround) {
        [e setFragmentTexture:MirroredAround(g_part == NATIVE_PART_WEAPON) atIndex:kSurfaceAround];
    }
    [e setViewport:viewport];
    [e setScissorRect:scissor];
    bind(e);

    PipelineKey key;
    key.blend = blends ? Blend::kAlpha : Blend::kTested;
    key.fog = g_fog;
    key.corrected = g_corrected;
    key.skinned = g_part != NATIVE_PART_PROPS;
    const bool rays = g_corrected && !solid && LightPlaces() != nil;
    if (rays) {
        [e setFragmentTexture:LightPlaces() atIndex:kSurfaceSeen];
        [e setFragmentBuffer:LightsOnHand() offset:0 atIndex:kObjectHand];
    }
    const Block* block = nullptr;
    int lit = -1, bicubic = -1, cull = -1, paint = -1, shine = -1;
    for (uint32_t i = 0; i < g_queue.size(); i++) {
        const Queued& q = g_queue[i];
        const Mesh& m = g_meshes[q.mesh];
        if (q.paint && solid) {
            continue;
        }
        if (q.lit != lit || q.bicubic != bicubic || q.paint != paint || q.shine != shine) {
            paint = q.paint;
            shine = q.shine;
            key.shine = q.shine == Queued::kFlat && lies != nil;
            key.around = q.shine == Queued::kAround;
            key.blend = blends || q.paint ? Blend::kAlpha : Blend::kTested;
            lit = key.lit = q.lit;
            key.rays = rays && q.lit;
            bicubic = key.bicubic = q.bicubic;
            if (solid) {  // only its depth; a character's textures have no holes
                [e setRenderPipelineState:ScenePipeline({.blend = Blend::kTested, .skinned = key.skinned},
                                                        @"object_vertex", key.skinned ? nil : @"object_solid")];
            } else {
                [e setRenderPipelineState:ScenePipeline(key, @"object_vertex", @"object_fragment")];
            }
        }
        if (q.cull != cull) {
            cull = q.cull;
            [e setCullMode:cull != 0 && !solid ? MTLCullModeFront : MTLCullModeNone];
        }
        if (block != &g_blocks[m.block]) {
            block = &g_blocks[m.block];
            [e setVertexBuffer:block->positions offset:0 atIndex:kObjectPositions];
            [e setVertexBuffer:block->vertices offset:0 atIndex:kObjectVertices];
        }
        DrawPiece(e, m, i);
    }
}

}  // namespace

void DrawMotion(const MotionPass& pass) {
    const Things &now = g_things[g_thisFrame], &last = g_things[g_thisFrame ^ 1];
    static std::vector<MotionThing> rows;
    static std::vector<uint32_t> meshes;
    static std::vector<bool> weapons;
    rows.clear();
    meshes.clear();
    weapons.clear();
    for (const auto& [mesh, index] : now.pieces) {
        const Thing& t = now.things[index];
        const auto at = last.byKey.find(t.key);
        const Thing* before = at != last.byKey.end() && !pass.cut[t.view] ? &last.things[at->second] : nullptr;
        // (Another thing altogether may be in its slot: a new gun in his hand.)
        if (before != nullptr && (before->numTransforms != t.numTransforms || before->numBlended != t.numBlended)) {
            before = nullptr;
        }
        // The weapon in hand goes by its place on the screen even at rest.
        const bool moved = before != nullptr && (t.weapon || before->pose != t.pose);
        if ((!moved && !pass.everything) || g_meshes[mesh].numIndices == 0) {
            continue;
        }
        MotionThing row = {};
        std::memcpy(row.proj, t.proj, sizeof(row.proj));
        row.now = t.transform;
        row.blended = t.blended != kNone ? t.blended - g_meshes[mesh].firstVertex : kNone;
        row.lastBlended = kNone;
        row.view = t.view;
        row.id = t.id;
        row.how = moved ? kMotionOwn : t.weapon ? kMotionNone : kMotionCamera;
        if (moved) {
            std::memcpy(row.lastProj, before->proj, sizeof(row.lastProj));
            row.last = before->transform;
            row.lastBlended = before->blended != kNone ? before->blended - g_meshes[mesh].firstVertex : kNone;
        }
        rows.push_back(row);
        meshes.push_back(mesh);
        weapons.push_back(t.weapon);
    }
    if (rows.empty()) {
        return;
    }
    auto upload = [](const auto& table, uint32_t* offset) {
        using Row = typename std::decay_t<decltype(table)>::value_type;
        static const Row none = {};
        return table.empty() ? Upload(&none, sizeof(Row), offset)
                             : Upload(table.data(), (uint32_t)(table.size() * sizeof(Row)), offset);
    };
    uint32_t rowAt, nowAt, lastAt, blendedAt, lastBlendedAt;
    id<MTLBuffer> things = upload(rows, &rowAt);
    id<MTLBuffer> transforms = upload(now.transforms, &nowAt), lastTransforms = upload(last.transforms, &lastAt);
    id<MTLBuffer> blended = upload(now.blended, &blendedAt), lastBlended = upload(last.blended, &lastBlendedAt);
    if (things == nil || transforms == nil || lastTransforms == nil || blended == nil || lastBlended == nil) {
        return;
    }
    id<MTLRenderCommandEncoder> e = pass.encoder;
    [e setCullMode:MTLCullModeNone];  // (a hidden side isn't at the picture's depth)
    [e setVertexBuffer:things offset:rowAt atIndex:kMotionThings];
    [e setVertexBuffer:pass.views offset:pass.viewsAt atIndex:kMotionViews];
    [e setVertexBuffer:transforms offset:nowAt atIndex:kMotionNow];
    [e setVertexBuffer:lastTransforms offset:lastAt atIndex:kMotionLast];
    [e setVertexBuffer:blended offset:blendedAt atIndex:kMotionBlended];
    [e setVertexBuffer:lastBlended offset:lastBlendedAt atIndex:kMotionLastBlended];
    [e setFragmentBuffer:things offset:rowAt atIndex:kMotionThings];
    [e setFragmentBuffer:pass.views offset:pass.viewsAt atIndex:kMotionViews];
    const MotionView* views =
        reinterpret_cast<const MotionView*>(static_cast<const uint8_t*>(pass.views.contents) + pass.viewsAt);
    NSString* const fragment = Samples() > 1 ? @"motion_fragment_ms" : @"motion_fragment";
    int skinned = -1, weapon = -1, view = -1;
    const Block* block = nullptr;
    for (uint32_t i = 0; i < rows.size(); i++) {
        const Mesh& m = g_meshes[meshes[i]];
        const Block& b = g_blocks[m.block];
        if (b.skinned != skinned) {
            skinned = b.skinned;
            [e setRenderPipelineState:ScenePipeline({.blend = Blend::kReplace, .target = Target::kMotion,
                                                     .skinned = b.skinned},
                                                    @"motion_vertex", fragment)];
        }
        if (weapons[i] != weapon || (int)rows[i].view != view) {
            weapon = weapons[i];
            view = (int)rows[i].view;
            const float* r = views[view].rect;
            [e setViewport:(MTLViewport){r[0] + pass.shift[0], r[1] + pass.shift[1], r[2], r[3], 0.0, weapon != 0 ? kWeaponDepth : 1.0}];
        }
        if (block != &b) {
            block = &b;
            [e setVertexBuffer:b.positions offset:0 atIndex:kMotionPositions];
            [e setVertexBuffer:b.vertices offset:0 atIndex:kMotionVertices];
        }
        [e drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                      indexCount:m.numIndices
                       indexType:MTLIndexTypeUInt32
                     indexBuffer:b.indices
               indexBufferOffset:m.firstIndex * 4
                   instanceCount:1
                      baseVertex:m.firstVertex
                    baseInstance:i];
        PerfDrew(m.numIndices / 3);
    }
}

int SceneLightAt(const float pos[3], float* radius, float color[4]) {
    for (uint32_t i = 0; i < g_numPoints; i++) {
        if (std::memcmp(g_points[i][0], pos, 12) == 0) {
            *radius = g_points[i][0][3];
            std::memcpy(color, g_points[i][1], 16);
            return (int)i;
        }
    }
    return -1;
}

void ForgetThings() {
    g_things[0].Clear();
    g_things[1].Clear();
}

void ThingsAreLast() {
    g_thisFrame ^= 1;
    g_things[g_thisFrame].Clear();
}

void ForgetStickers() {
    for (uint32_t number : g_stickerMeshes) {
        Free(number);
    }
    g_stickerMeshes.clear();
    ForgetStickerPictures();
}

void KeepReplacedMeshes() { g_keepReplaced = true; }

void ResetObjects() {
    g_keepReplaced = false;
    g_things[0].Clear();
    g_things[1].Clear();
    for (Block& b : g_blocks) {
        Clear(b);
    }
    g_blocks.clear();
    g_filling[0] = g_filling[1] = -1;
    g_meshes.assign(1, Mesh{});
    g_stickerMeshes.clear();
    g_modelMaterials.clear();
    g_byList.clear();
    g_freeNumbers.clear();
    g_queue.clear();
}

}  // namespace frontline::render

using namespace frontline;
using namespace frontline::render;

extern "C" unsigned NativePropLoad(const NativeStrip* piece) {
    static std::vector<float> positions;
    static std::vector<RigidVertex> vertices;
    static std::vector<uint32_t> indices;
    positions.clear();
    vertices.clear();
    indices.clear();
    const uint8_t* p = static_cast<const uint8_t*>(piece->indices);
    const uint32_t count = (uint32_t)piece->count;
    Triangles(piece->triangles ? kTriangles : kStrip, count, 0, &indices);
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
    return Add(piece->indices, &positions, vertices, indices);
}

extern "C" unsigned NativeSkinLoad(const NativeSkinList* lists, int count, const void* positions, const void* normals,
                                   const void* texCoords) {
    static std::vector<SkinVertex> vertices;
    static std::vector<uint32_t> indices;
    vertices.clear();
    indices.clear();
    std::vector<SkinList> parts;
    for (int i = 0; i < count; i++) {
        parts.push_back({static_cast<const uint8_t*>(lists[i].list), lists[i].size, lists[i].bones,
                         (uint32_t)lists[i].numBones});
    }
    if (count == 0 || !DecodeSkin(parts.data(), (uint32_t)count, static_cast<const uint8_t*>(positions),
                                  static_cast<const uint8_t*>(normals), static_cast<const uint8_t*>(texCoords),
                                  &vertices, &indices)) {
        if (count != 0) {
            std::fprintf(stderr, "frontline: a character's list isn't understood\n");
        }
        return 0;
    }
    return Add(lists[0].list, nullptr, vertices, indices);
}

extern "C" void NativeObjectsBegin(int part, const float view[3][4], int blended) {
    g_started = PartStart();
    g_part = part;
    g_blendedPass = blended != 0;
    g_corrected = NativeCorrectedLighting() != 0;
    g_queue.clear();
    g_shines = g_shinesAround = false;
    g_records.clear();
    g_objects.clear();
    g_identities.clear();
    // (What's seen through hides nothing, so it has no depth to go by.)
    g_moving = Wants().motion && !InOtherView() && !(part == NATIVE_PART_PROPS && g_blendedPass);
    if (g_moving) {
        g_viewNumber = NoteView(view);
    }
    g_ids.clear();
    g_objectBlended.clear();
    g_transforms.clear();
    g_blended.clear();
    g_materials.clear();
    g_places.clear();
    g_keys.clear();
    g_poses.clear();
    std::memcpy(g_camera, view, sizeof(g_camera));
    std::memset(&g_uniforms, 0, sizeof(g_uniforms));
    std::memcpy(g_uniforms.fog, g_view.fog, sizeof(g_view.fog));
    std::memcpy(g_uniforms.fogColor, g_view.fogColor, sizeof(g_view.fogColor));
    std::memcpy(g_uniforms.view, view, sizeof(g_uniforms.view));
    g_fog = g_view.fogType;
    if (g_corrected) {
        g_uniforms.numPoints = g_numPoints;
        g_uniforms.inHand = part == NATIVE_PART_WEAPON ? 1 : 0;
        std::memcpy(g_uniforms.points, g_points, sizeof(g_points));
    }
}

extern "C" int NativeObjectAdd(const NativeObject* object) {
    static const bool checkIds = std::getenv("FRONTLINE_SCENE_IDS") != nullptr;
    if (checkIds && !InOtherView()) {
        CheckId(*object);
    }
    if (g_moving) {
        g_identities.push_back({PoseOf(*object), object->id, object->slot});
    }
    SceneObject o = {};
    if (object->projection != nullptr && !InOtherView()) {
        const float(*m)[4] = object->projection;  // (as NativeSetProjection takes a perspective)
        const float terms[7] = {0.0f, m[0][0], m[0][2], m[1][1], m[1][2], m[2][2], m[2][3]};
        std::memcpy(o.proj, terms, sizeof(terms));
    } else {
        std::memcpy(o.proj, g_view.projection, sizeof(g_view.projection));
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
    Compose(object->world, g_camera, seen);
    const bool rays = InRayView();
    if (rays) {
        g_places.insert(g_places.end(), &seen[0][0], &seen[0][0] + 12);
        g_keys.push_back((uint64_t)object->id << 32 | object->slot);
        g_poses.push_back(object->bones != nullptr ? BonesOf(*object) : 0);
    }
    const size_t at = g_transforms.size();
    o.transform = (uint32_t)(at / 12);
    if (object->bones == nullptr) {
        g_transforms.insert(g_transforms.end(), &seen[0][0], &seen[0][0] + 12);
    } else if (rays) {  // (its vertices are kept in its own space)
        g_transforms.insert(g_transforms.end(), &object->bones[0][0][0], &object->bones[0][0][0] + object->numBones * 12);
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
    g_ids.push_back((uint64_t)object->id << 32 | object->slot);
    return (int)g_objects.size() - 1;
}

extern "C" void NativeObjectMaterial(const NativeTexture* texture, int cull, int vertexColors) {
    if (g_part == NATIVE_PART_WEAPON && texture != nullptr) {
        NoteInHand(*texture);
    }
    g_materials.push_back(InRayView() ? RayMaterialFor(texture, &g_holes) : MaterialFor(texture, &g_bicubic));
    g_cull = (uint32_t)cull;
    g_vertexColors = vertexColors != 0;
}

// What a piece that shines mirrors, if that's what's around it, seen from its middle
// (MirrorAround). Not what's big, along which that changes, nor flat panes, which mirror as
// sharply as glass does.
static uint32_t AroundPiece(const Mesh& m, const SceneObject& o, uint64_t id, float blur) {
    if (g_part == NATIVE_PART_WEAPON) {
        const float eye[3] = {};
        return MirrorAround(g_camera, eye, 1.0f, 0.3f, kInHand);
    }
    const float* at = &g_transforms[(size_t)(o.transform + m.bone) * 12];
    float middle[3], eye[3], size[3];
    for (int c = 0; c < 3; c++) {
        middle[c] = (m.low[c] + m.high[c]) * 0.5f;
        size[c] = (m.high[c] - m.low[c]) * std::sqrt(at[c] * at[c] + at[4 + c] * at[4 + c] + at[8 + c] * at[8 + c]);
    }
    std::sort(size, size + 3);
    if (size[2] > 1.6f || (blur < 0.1f && size[0] < size[2] * 0.25f)) {
        return 0;
    }
    for (int r = 0; r < 3; r++) {
        eye[r] = at[r * 4] * middle[0] + at[r * 4 + 1] * middle[1] + at[r * 4 + 2] * middle[2] + at[r * 4 + 3];
    }
    // (A helmet has a head in it, and a rifle hands on it, that show from inside too. But a
    // bottle stands on a table.)
    const float least = blur < 0.1f ? size[0] * 0.45f : size[2] * 0.5f + 0.08f;
    return MirrorAround(g_camera, eye, size[2], least, id);
}

extern "C" void NativeObjectPiece(unsigned mesh, int object) {
    if (mesh == 0 || mesh >= g_meshes.size()) {
        return;
    }
    SceneRecord r = {(uint32_t)object, (uint32_t)g_materials.size() - 1, 0, 0};
    if (g_vertexColors) {
        r.material |= kRecordVertexColors;
    }
    if (g_objectBlended[(size_t)object] != kNone) {  // (the face, the one mesh its object has)
        r.material |= kRecordBlended;
        r.blended = g_objectBlended[(size_t)object] - g_meshes[mesh].firstVertex;
    }
    auto shine = Queued::kDull;
    if (g_materials.back().share > 0.0f && !InOtherView()) {
        r.around = AroundPiece(g_meshes[mesh], g_objects[(size_t)object], g_ids[(size_t)object], g_materials.back().blur);
        shine = r.around != 0 ? Queued::kAround : Queued::kFlat;
        (r.around != 0 ? g_shinesAround : g_shines) = true;
    }
    g_records.push_back(r);
    g_queue.push_back({mesh, (uint8_t)g_cull, !g_vertexColors && g_objects[(size_t)object].numLights != 0, g_bicubic, false, g_holes, shine});
}

static StickerFrame FrameOf(NativeSticker sticker, id<MTLTexture> picture, const NativeStickerPlace& place,
                            const float joint[3][4]) {
    const float margin = (float)stickers::kStickerMargin, w = (float)picture.width, h = (float)picture.height;
    StickerFrame frame = FrameAt(joint, place.at, place.face, place.up);
    frame.width = stickers::Current().images[(size_t)stickers::ImageOf(sticker)].width;
    frame.height = frame.width * (h - 2.0f * margin) / (w - 2.0f * margin) * place.stretch;
    frame.margin[0] = margin / w;
    frame.margin[1] = margin / h;
    std::memcpy(frame.depth, place.depth, sizeof(frame.depth));
    for (float& axis : frame.right) {
        axis = place.mirror != 0 ? -axis : axis;
    }
    return frame;
}

extern "C" unsigned NativeStickerMesh(NativeSticker sticker, const NativeStickerPlace* place, const float joint[3][4],
                                      const unsigned* pieces, int count, const float (*rest)[3][4], int numBones) {
    const int image = stickers::ImageOf(sticker);
    id<MTLTexture> picture = StickerPicture(image);
    if (picture == nil) {
        return 0;
    }
    const StickerFrame frame = FrameOf(sticker, picture, *place, joint);
    std::vector<SkinVertex> vertices;
    std::vector<uint32_t> indices;
    for (int i = 0; i < count; i++) {
        if (pieces[i] == 0 || pieces[i] >= g_meshes.size()) {
            continue;
        }
        const Mesh& m = g_meshes[pieces[i]];
        const Block& b = g_blocks[m.block];
        ProjectSticker(frame, static_cast<const SkinVertex*>(b.vertices.contents) + m.firstVertex,
                       static_cast<const uint32_t*>(b.indices.contents) + m.firstIndex, m.numIndices, rest,
                       (uint32_t)numBones, &vertices, &indices);
    }
    const uint32_t number = Add(nullptr, nullptr, vertices, indices);
    if (number != 0) {
        g_stickerMeshes.push_back(number);
    }
    return number;
}

extern "C" unsigned NativeStickerPropMesh(NativeSticker sticker, const NativeStickerPlace* place, const unsigned* pieces,
                                          int count) {
    id<MTLTexture> picture = StickerPicture(stickers::ImageOf(sticker));
    if (picture == nil) {
        return 0;
    }
    const float still[3][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};
    const StickerFrame frame = FrameOf(sticker, picture, *place, still);
    std::vector<float> positions;
    std::vector<RigidVertex> vertices;
    std::vector<uint32_t> indices;
    for (int i = 0; i < count; i++) {
        if (pieces[i] == 0 || pieces[i] >= g_meshes.size() || g_blocks[g_meshes[pieces[i]].block].skinned) {
            continue;
        }
        const Mesh& m = g_meshes[pieces[i]];
        const Block& b = g_blocks[m.block];
        ProjectSticker(frame, static_cast<const float*>(b.positions.contents) + m.firstVertex * 3,
                       static_cast<const RigidVertex*>(b.vertices.contents) + m.firstVertex,
                       static_cast<const uint32_t*>(b.indices.contents) + m.firstIndex, m.numIndices, &positions, &vertices,
                       &indices);
    }
    const uint32_t number = Add(nullptr, &positions, vertices, indices);
    if (number != 0) {
        g_stickerMeshes.push_back(number);
    }
    return number;
}

extern "C" unsigned NativeStickerCloth(unsigned piece, const float cloth[4]) {
    if (piece == 0 || piece >= g_meshes.size()) {
        return 0;
    }
    const Mesh m = g_meshes[piece];
    const SkinVertex* from = static_cast<const SkinVertex*>(g_blocks[m.block].vertices.contents) + m.firstVertex;
    const uint32_t* order = static_cast<const uint32_t*>(g_blocks[m.block].indices.contents) + m.firstIndex;
    std::vector<SkinVertex> vertices(from, from + m.numVertices);
    const std::vector<uint32_t> indices(order, order + m.numIndices);
    for (SkinVertex& v : vertices) {
        for (int a = 0; a < 2; a++) {
            v.st[a] = (int16_t)std::lround(cloth[a] * 16384.0f + (float)v.st[a] * (cloth[a + 2] - cloth[a]));
        }
    }
    const uint32_t number = Add(nullptr, nullptr, vertices, indices);
    g_stickerMeshes.push_back(number);
    return number;
}

extern "C" void NativeObjectSticker(NativeSticker sticker, unsigned mesh, int object) {
    id<MTLTexture> picture = InRayView() ? nil : StickerPicture(stickers::ImageOf(sticker));
    if (picture == nil) {
        return;
    }
    g_materials.push_back(MaterialOf(picture, StickerSampler()));
    g_cull = 0;
    g_vertexColors = g_bicubic = false;
    const size_t before = g_queue.size();
    NativeObjectPiece(mesh, object);
    if (g_queue.size() != before) {
        g_queue.back().paint = true;
    }
}

extern "C" int NativeModelPieces(const char* name, const NativeModelBone* bones, int numBones, NativeModelPiece* pieces) {
    const models::Model* model = models::Named(name);
    if (model == nullptr) {
        return 0;
    }
    const size_t first = g_modelMaterials.size();
    for (const models::Material& material : model->materials) {
        g_modelMaterials.push_back(ModelPicture(*model, material));
    }
    int count = 0;
    for (const models::Piece& piece : model->pieces) {
        const NativeModelBone* bone =
            std::find_if(bones, bones + numBones, [&](const NativeModelBone& b) { return piece.joint == b.joint; });
        if (bone == bones + numBones || count == NATIVE_MAX_MODEL_PIECES) {
            continue;  // (NativeModelRead's joints are these)
        }
        std::vector<SkinVertex> vertices = piece.vertices;
        for (SkinVertex& v : vertices) {
            v.bone = (uint8_t)bone->bone;
        }
        pieces[count++] = {Add(nullptr, nullptr, vertices, piece.indices), (unsigned)(first + (size_t)piece.material), nullptr, 0};
    }
    return count;
}

extern "C" unsigned NativeModelHang(unsigned prop, const NativeModelHold* holds, int count) {
    if (prop == 0 || prop >= g_meshes.size() || g_blocks[g_meshes[prop].block].skinned) {
        return 0;
    }
    const Mesh m = g_meshes[prop];
    const Block& b = g_blocks[m.block];
    std::vector<Hold> on((size_t)count);
    for (int i = 0; i < count; i++) {
        std::memcpy(on[(size_t)i].low, holds[i].low, sizeof(on[0].low));
        std::memcpy(on[(size_t)i].high, holds[i].high, sizeof(on[0].high));
        std::memcpy(on[(size_t)i].move, holds[i].move, sizeof(on[0].move));
        on[(size_t)i].bone = (uint8_t)holds[i].bone;
    }
    std::vector<SkinVertex> vertices;
    std::vector<uint32_t> indices;
    Hang(static_cast<const float*>(b.positions.contents) + m.firstVertex * 3,
         static_cast<const RigidVertex*>(b.vertices.contents) + m.firstVertex, m.numVertices,
         static_cast<const uint32_t*>(b.indices.contents) + m.firstIndex, m.numIndices, on, &vertices, &indices);
    return Add(nullptr, nullptr, vertices, indices);
}

extern "C" void NativeObjectModelMaterial(unsigned material) {
    g_materials.push_back(material < g_modelMaterials.size() ? MaterialOf(g_modelMaterials[material], ModelSampler())
                                                             : SceneMaterial{});
    g_cull = 0;
    g_vertexColors = g_holes = false;
    g_bicubic = BicubicTextures();
}

extern "C" void NativeObjectsEnd(void) {
    if (InRayView()) {
        if (g_part != NATIVE_PART_WEAPON && !g_queue.empty()) {
            GiveRays();
        }
        return;
    }
    const bool unseen = InOtherView() && (g_part == NATIVE_PART_WEAPON || (g_part == NATIVE_PART_PROPS && g_blendedPass));
    if (!g_queue.empty() && !unseen) {
        Encode(OpenPicture(g_part == NATIVE_PART_WEAPON ? For::kWeapon : For::kScene));
        if (g_moving) {
            KeepThings();
        }
    }
    PartEnd(g_part, g_started);
}

extern "C" void NativeSceneLights(const float view[3][4], const NativePointLight* lights, int count) {
    g_numPoints = 0;
    for (int i = 0; i < count && i < NATIVE_MAX_POINT_LIGHTS; i++) {
        const NativePointLight& l = lights[i];
        const float point[2][4] = {{l.pos[0], l.pos[1], l.pos[2], l.radius}, {l.color[0], l.color[1], l.color[2], l.flash != 0 ? 1.0f : 0.0f}};
        std::memcpy(g_points[g_numPoints++], point, sizeof(point));
    }
    g_perf.pointLights = std::max<uint64_t>(g_perf.pointLights, g_numPoints);
    TraceLights(view, lights, (int)g_numPoints);
}
