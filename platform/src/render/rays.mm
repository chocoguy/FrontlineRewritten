// The scene for rays (rays.h).

#include "rays.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <unordered_map>

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "frontline/platform.h"
#include "frontline/scene.h"
#include "geometry.h"
#include "os/os_internal.h"
#include "outputs.h"
#include "perf.h"
#include "picture.h"
#include "scene_gpu.h"
#include "shine.h"
#include "sky.h"
#include "tint.h"
#include "water_waves.h"
#undef BOOL

namespace frontline::render {
namespace {

using Structure = id<MTLAccelerationStructure>;

// FRONTLINE_RAYS=alternate: made only every other second.
bool g_alternate, g_otherSecond;
std::atomic<bool> g_hidden;  // SetRaysHidden

id<MTLResidencySet> g_residency;
bool g_residencyChanged;
// The scene is made after the last frame's passes are done with the one before,
// and a frame's passes wait for its own. (Metal follows what an encoder is given,
// but not what's only reached by address or through the scene.)
id<MTLFence> g_made, g_used;

// Let go of once no frame the GPU may be working on can have them.
struct LetGo {
    uint32_t frame;
    id<MTLAllocation> what;
};
std::vector<LetGo> g_letGo;

// The level: each compartment's triangles by the kind of their surface, and a
// structure for each kind over all the compartments that show. (A structure each
// would lie over one another, and a ray would look through many.)
struct LevelPiece {
    const void* owner;
    uint8_t kind;
    std::vector<uint32_t> indices;
};
std::vector<LevelPiece> g_level;
struct LevelStructure {
    uint8_t kind;
    uint32_t triangles;
    Structure structure;
    id<MTLBuffer> indices;
};
std::vector<LevelStructure> g_levelMade;
std::vector<const void*> g_levelMadeOf;  // the compartments
id<MTLBuffer> g_levelPositions, g_levelVertices, g_levelMaterials;
std::vector<const void*> g_levelShown;

std::unordered_map<uint32_t, Structure> g_props;  // by their meshes' numbers

struct Character {
    uint64_t pose, shape;  // hashes: of how it stands, and of its meshes
    uint32_t seen;         // the frame it was last there
    Structure structure;
    NSUInteger size;
    id<MTLBuffer> skinned;  // its vertices' positions, then their normals
    uint32_t numVertices;
    uint32_t refits;  // since it was made
};
std::unordered_map<uint64_t, Character> g_characters;
constexpr uint32_t kMostRefits = 120;

// This frame's, as they're collected.
bool g_inView, g_ready;
View g_sceneFog;  // the view the level was drawn through, for the check
float g_sceneCamera[3][4];
float g_camera[3][4];  // the rays' view
uint32_t g_readyFrame;
std::vector<MTLIndirectAccelerationStructureInstanceDescriptor> g_instances;
std::vector<RayRow> g_rows;
std::vector<SceneObject> g_objects;
std::vector<SceneMaterial> g_materials;
struct Build {
    MTLPrimitiveAccelerationStructureDescriptor* what;
    Structure into;
    NSUInteger scratch;
    bool refit;
};
std::vector<Build> g_builds;
struct Skin {
    id<MTLBuffer> vertices, out;
    RaySkinJob job;
};
std::vector<Skin> g_skins;
Structure g_scene;
NSUInteger g_sceneRoom;
id<MTLBuffer> g_scratch;
id<MTLBuffer> g_frameRows, g_frameObjects, g_frameMaterials, g_framePlaced;
uint32_t g_rowsAt, g_objectsAt, g_materialsAt, g_placedAt;

// The lights' answers, and the frame they're of.
id<MTLTexture> g_places, g_placesEven;
id<MTLBuffer> g_onHand;
uint32_t g_placesFrame = ~0u;
// The scene's lights, in the rays' space.
float g_lights[NATIVE_MAX_POINT_LIGHTS][2][4];
uint32_t g_numLights;
// How something that mirrors lies, and what it mirrors: the water, and all else.
struct Mirror {
    id<MTLTexture> face, ahead, depth, out[2];
    id<MTLCommandBuffer> commands;
    id<MTLRenderCommandEncoder> pass;
    RayWaterUniforms uniforms;
    id<MTLBuffer> scene;
    uint32_t sceneAt;
};
Mirror g_water, g_shine;
// What's around the weapon in hand, and small things (MirrorAround).
constexpr uint32_t kMostAround = 32;
struct RayArounds {  // (the shader's)
    float turn[3][4];
    struct {
        float place[4], ahead[4];
    } all[kMostAround];
};
struct Around {
    uint32_t size, most;
    id<MTLTexture> cubes;
    std::vector<id<MTLTexture>> flat, smaller;  // each of its sizes: its sides, and as cubes
    uint32_t count;
    uint64_t ids[kMostAround];  // whose they are
    RayArounds u;
};
Around g_aroundHand = {.size = 128, .most = 1}, g_around = {.size = 32, .most = kMostAround};
constexpr float kAroundFar = 130.0f;  // as many times its size away, nothing small mirrors: it's 10 pixels or so
float g_aroundFar = kAroundFar;       // as far as there have been enough of them for
std::vector<float> g_aroundAway;      // how far off all that asked this frame are

struct {
    uint64_t frames, instances, props, characters, posed, vertices, triangles, built, cpu, around;
    std::atomic<uint64_t> gpu, lights, lightsMost;  // on the GPU: making the scene, and tracing to lights
    std::atomic<uint64_t> water, shine;             // and what the water and all else mirrors
} g_counts;

MTLResourceID IdOf(Structure s) { return s.gpuResourceID; }

// A command buffer of the rays is done: its time counts for its part, and for the frame's.
// (Handlers run in the order the buffers went, the frame's own last: PerfGpu needs that.)
uint64_t Took(id<MTLCommandBuffer> done, std::atomic<uint64_t>& part) {
    if (done.error != nil) {
        std::fprintf(stderr, "frontline: %s: %s\n", done.label.UTF8String, done.error.localizedDescription.UTF8String);
    }
    const uint64_t took = (uint64_t)((done.GPUEndTime - done.GPUStartTime) * 1e9);
    part.fetch_add(took, std::memory_order_relaxed);
    PerfGpu(done.GPUStartTime, done.GPUEndTime);
    return took;
}

void Keep(id<MTLAllocation> what) {
    [g_residency addAllocation:what];
    g_residencyChanged = true;
}

void Drop(id<MTLAllocation> what) {
    if (what != nil) {
        g_letGo.push_back({FrameNumber(), what});
    }
}

void LetGoOfOld() {
    // (Two frames at most are on their way.)
    const uint32_t now = FrameNumber();
    size_t kept = 0;
    for (LetGo& old : g_letGo) {
        if (now - old.frame > 3) {
            [g_residency removeAllocation:old.what];
            g_residencyChanged = true;
        } else {
            g_letGo[kept++] = old;
        }
    }
    g_letGo.resize(kept);
}

Structure NewStructure(NSUInteger size) {
    Structure s = [Device() newAccelerationStructureWithSize:size];
    Keep(s);
    return s;
}

MTLAccelerationStructureTriangleGeometryDescriptor* Triangles(id<MTLBuffer> positions, NSUInteger positionsAt,
                                                              id<MTLBuffer> indices, NSUInteger indicesAt,
                                                              uint32_t count) {
    MTLAccelerationStructureTriangleGeometryDescriptor* g =
        [MTLAccelerationStructureTriangleGeometryDescriptor descriptor];
    g.vertexBuffer = positions;
    g.vertexBufferOffset = positionsAt;
    g.vertexFormat = MTLAttributeFormatFloat3;
    g.vertexStride = 12;
    g.indexBuffer = indices;
    g.indexBufferOffset = indicesAt;
    g.indexType = MTLIndexTypeUInt32;
    g.triangleCount = count;
    g.opaque = YES;  // (each instance says for itself)
    return g;
}

Structure BuildLater(NSArray<MTLAccelerationStructureGeometryDescriptor*>* geometry, MTLAccelerationStructureUsage usage) {
    MTLPrimitiveAccelerationStructureDescriptor* what = [MTLPrimitiveAccelerationStructureDescriptor descriptor];
    what.geometryDescriptors = geometry;
    what.usage = usage;
    const MTLAccelerationStructureSizes sizes = [Device() accelerationStructureSizesWithDescriptor:what];
    Structure into = NewStructure(sizes.accelerationStructureSize);
    g_builds.push_back({what, into, sizes.buildScratchBufferSize, false});
    return into;
}

void AddInstance(Structure structure, uint8_t kind, const float place[3][4], bool leaves = false) {
    g_instances.push_back(RayInstance(IdOf(structure), kind, place, (uint32_t)g_rows.size(), leaves));  // (its row comes next)
}

void ForgetMadeLevel() {
    for (LevelStructure& made : g_levelMade) {
        Drop(made.structure);
        Drop(made.indices);
    }
    g_levelMade.clear();
    g_levelMadeOf.clear();
}

// What rays ask of each triangle that may be a hole or is seen through.
id<MTLBuffer> LeavesOf(const std::vector<uint32_t>& indices) {
    const WorldVertex* const vertices = static_cast<const WorldVertex*>(g_levelVertices.contents);
    id<MTLBuffer> buffer = [Device() newBufferWithLength:indices.size() / 3 * sizeof(RayLeaf)
                                                 options:MTLResourceStorageModeShared];
    RayLeaf* to = static_cast<RayLeaf*>(buffer.contents);
    for (size_t i = 0; i < indices.size(); i += 3, to++) {
        for (int c = 0; c < 3; c++) {
            const WorldVertex& v = vertices[indices[i + c]];
            std::memcpy(to->st[c], v.st, sizeof(v.st));
            to->alpha[c] = v.color[3];
        }
        to->chunk = vertices[indices[i]].chunk;
    }
    return buffer;
}

void MakeLevel() {
    ForgetMadeLevel();
    g_levelMadeOf = g_levelShown;
    std::vector<uint32_t> all;
    for (uint8_t kind = 0; kind < kRayKinds; kind++) {
        all.clear();
        for (const LevelPiece& piece : g_level) {
            if (piece.kind == kind && std::find(g_levelShown.begin(), g_levelShown.end(), piece.owner) != g_levelShown.end()) {
                all.insert(all.end(), piece.indices.begin(), piece.indices.end());
            }
        }
        if (all.empty()) {
            continue;
        }
        id<MTLBuffer> indices = [Device() newBufferWithBytes:all.data() length:all.size() * 4 options:MTLResourceStorageModeShared];
        Keep(indices);
        const uint32_t triangles = (uint32_t)(all.size() / 3);
        MTLAccelerationStructureTriangleGeometryDescriptor* geometry = Triangles(g_levelPositions, 0, indices, 0, triangles);
        if ((kind & (kRayHoles | kRayBlended)) != 0) {
            geometry.primitiveDataBuffer = LeavesOf(all);
            geometry.primitiveDataStride = geometry.primitiveDataElementSize = sizeof(RayLeaf);
        }
        g_levelMade.push_back({kind, triangles, BuildLater(@[ geometry ], MTLAccelerationStructureUsagePreferFastIntersection),
                               indices});
    }
}

void AddLevel() {
    // FRONTLINE_RAYS_WITHOUT=<n>: without the n-th compartment there is, to see the
    // check fail.
    static const char* const without = std::getenv("FRONTLINE_RAYS_WITHOUT");
    const size_t out = without != nullptr ? (size_t)std::atoi(without) : ~(size_t)0;
    const void* const leftOut = out < g_levelShown.size() ? g_levelShown[out] : nullptr;
    if (leftOut != nullptr) {
        g_levelShown.erase(g_levelShown.begin() + (ptrdiff_t)out);
    }
    if (g_levelShown != g_levelMadeOf) {
        MakeLevel();
    }
    for (const LevelStructure& made : g_levelMade) {
        AddInstance(made.structure, made.kind, g_camera, (made.kind & (kRayHoles | kRayBlended)) != 0);
        RayRow row = {};
        row.positions = g_levelPositions.gpuAddress;
        row.vertices = g_levelVertices.gpuAddress;
        row.indices = made.indices.gpuAddress;
        row.what = kRayOfLevel;
        row.flags = (made.kind & kRayBlended) != 0 ? kRaySeenThrough : 0;
        g_rows.push_back(row);
        g_counts.triangles += made.triangles;
    }
}

void AddProps(const RayThings& things, uint32_t firstObject) {
    for (const RayPiece& piece : *things.pieces) {
        const RayMesh& m = piece.mesh;
        Structure __strong& structure = g_props[m.number];
        if (structure == nil) {
            structure = BuildLater(@[ Triangles(m.positions, m.firstVertex * 12ull, m.indices, m.firstIndex * 4ull, m.numIndices / 3) ],
                                   MTLAccelerationStructureUsageNone);
        }
        const SceneObject& object = (*things.objects)[piece.object];
        AddInstance(structure, piece.kind | (things.blended ? kRayBlended : 0),
                    reinterpret_cast<const float(*)[4]>(&(*things.transforms)[object.transform * 12ull]));
        RayRow row = {};
        row.positions = m.positions.gpuAddress + m.firstVertex * 12ull;
        row.vertices = m.vertices.gpuAddress + m.firstVertex * sizeof(RigidVertex);
        row.indices = m.indices.gpuAddress + m.firstIndex * 4ull;
        row.what = kRayOfProp;
        row.material = (uint32_t)g_materials.size();
        row.object = firstObject + piece.object;
        row.flags = (piece.vertexColors ? kRayHasColors : 0) |
                    (things.blended || (piece.kind & kRayBlended) != 0 ? kRaySeenThrough : 0);
        g_rows.push_back(row);
        g_materials.push_back(piece.material);
        g_counts.triangles += m.numIndices / 3;
    }
    g_counts.props += things.pieces->size();
}

uint64_t Mix(uint64_t hash, uint64_t word) {
    hash = (hash ^ word) * 0x9E3779B97F4A7C15ull;
    return hash ^ hash >> 29;
}

void AddCharacters(const RayThings& things, uint32_t firstObject) {
    // Each one's pieces, which are in the order of their textures.
    const std::vector<RayPiece>& pieces = *things.pieces;
    static std::vector<std::pair<uint32_t, uint32_t>> order;  // the object, and the piece
    order.clear();
    for (uint32_t i = 0; i < pieces.size(); i++) {
        order.push_back({pieces[i].object, i});
    }
    std::sort(order.begin(), order.end());
    uint32_t bonesAt = 0, blendedAt = 0;
    id<MTLBuffer> bones = nil, blended = nil;
    for (size_t from = 0, to; from < order.size(); from = to) {
        const uint32_t object = order[from].first;
        uint64_t shape = 0xcbf29ce484222325ull;
        uint32_t vertices = 0, triangles = 0;
        for (to = from; to < order.size() && order[to].first == object; to++) {
            const RayMesh& m = pieces[order[to].second].mesh;
            shape = Mix(shape, (uint64_t)m.number << 32 | m.numIndices);
            vertices += m.numVertices;
            triangles += m.numIndices / 3;
        }
        Character& c = g_characters[(*things.keys)[object]];
        const bool same = c.structure != nil && c.shape == shape;
        const bool still = same && c.pose == (*things.poses)[object];
        if (!same) {
            if (c.numVertices != vertices) {
                Drop(c.skinned);
                c.skinned = [Device() newBufferWithLength:vertices * 24ull options:MTLResourceStorageModePrivate];
                Keep(c.skinned);
                c.numVertices = vertices;
            }
            Drop(c.structure);
            c.structure = nil;
            c.size = 0;
        }
        c.shape = shape;
        c.pose = (*things.poses)[object];
        c.seen = FrameNumber();
        const SceneObject& o = (*things.objects)[object];
        const uint32_t firstRow = (uint32_t)g_rows.size();
        uint8_t kind = 0;
        NSMutableArray<MTLAccelerationStructureGeometryDescriptor*>* geometry = still ? nil : [NSMutableArray array];
        if (!still && bones == nil) {
            bones = Upload(things.transforms->data(), (uint32_t)(things.transforms->size() * 4), &bonesAt);
            if (!things.blendedVertices->empty()) {
                blended = Upload(things.blendedVertices->data(), (uint32_t)(things.blendedVertices->size() * 2), &blendedAt);
            }
        }
        // (The instance comes before its rows.)
        const size_t instance = g_instances.size();
        g_instances.push_back({});
        uint32_t first = 0;
        for (size_t i = from; i < to; i++) {
            const RayPiece& piece = pieces[order[i].second];
            const RayMesh& m = piece.mesh;
            kind |= piece.kind & kRayHoles;
            const uint64_t positions = c.skinned.gpuAddress + first * 12ull;
            const uint64_t normals = c.skinned.gpuAddress + (vertices + first) * 12ull;
            RayRow row = {};
            row.positions = positions;
            row.normals = normals;
            row.vertices = m.vertices.gpuAddress + m.firstVertex * sizeof(SkinVertex);
            row.indices = m.indices.gpuAddress + m.firstIndex * 4ull;
            row.what = kRayOfCharacter;
            row.material = (uint32_t)g_materials.size();
            row.object = firstObject + object;
            g_rows.push_back(row);
            g_materials.push_back(piece.material);
            if (!still && bones != nil) {
                RaySkinJob job = {};
                job.vertices = row.vertices;
                const uint32_t firstBlended = (*things.blendedFrom)[object];
                job.blended = firstBlended != ~0u && blended != nil
                                  ? blended.gpuAddress + blendedAt + firstBlended * sizeof(BlendedVertex)
                                  : 0;
                job.bones = bones.gpuAddress + bonesAt + o.transform * 48ull;
                job.positions = positions;
                job.normals = normals;
                job.count = m.numVertices;
                g_skins.push_back({m.vertices, c.skinned, job});
                [geometry addObject:Triangles(c.skinned, first * 12ull, m.indices, m.firstIndex * 4ull, m.numIndices / 3)];
            }
            first += m.numVertices;
        }
        if (!still) {
            MTLPrimitiveAccelerationStructureDescriptor* what = [MTLPrimitiveAccelerationStructureDescriptor descriptor];
            what.geometryDescriptors = geometry;
            // (Fitted to the new pose, which takes a third of the time of making it
            // again. But that gets looser the more he moves.)
            const bool refit = c.structure != nil && ++c.refits < kMostRefits;
            c.refits = refit ? c.refits : 0;
            what.usage = MTLAccelerationStructureUsageRefit;
            const MTLAccelerationStructureSizes sizes = [Device() accelerationStructureSizesWithDescriptor:what];
            if (c.structure == nil || c.size < sizes.accelerationStructureSize) {
                Drop(c.structure);
                c.structure = NewStructure(sizes.accelerationStructureSize);
                c.size = sizes.accelerationStructureSize;
            }
            g_builds.push_back({what, c.structure, refit ? sizes.refitScratchBufferSize : sizes.buildScratchBufferSize, refit});
            g_counts.posed++;
            g_counts.vertices += vertices;
        }
        // Its place, with its rows' first number.
        AddInstance(c.structure, kind, reinterpret_cast<const float(*)[4]>(&(*things.places)[object * 12ull]));
        g_instances[instance] = g_instances.back();
        g_instances.pop_back();
        g_instances[instance].userID = firstRow;
        g_counts.characters++;
        g_counts.triangles += triangles;
    }
}

void ForgetTheGone() {
    for (auto at = g_characters.begin(); at != g_characters.end();) {
        if (FrameNumber() - at->second.seen > 120) {
            Drop(at->second.structure);
            Drop(at->second.skinned);
            at = g_characters.erase(at);
        } else {
            ++at;
        }
    }
}

template <class Row>
id<MTLBuffer> UploadRows(const std::vector<Row>& rows, uint32_t* at) {
    static const Row none = {};
    return rows.empty() ? Upload(&none, sizeof(Row), at) : Upload(rows.data(), (uint32_t)(rows.size() * sizeof(Row)), at);
}

NSUInteger Aligned(NSUInteger size) { return (size + 255) & ~NSUInteger(255); }

// Makes the frame's scene of what was collected, in a command buffer of its own that
// goes before the frame's.
bool MakeScene() {
    id<MTLCommandBuffer> commands = [Queue() commandBuffer];
    commands.label = @"rays' scene";
    if (!g_skins.empty()) {
        id<MTLComputeCommandEncoder> e = [commands computeCommandEncoderWithDispatchType:MTLDispatchTypeConcurrent];
        [e waitForFence:g_used];
        id<MTLComputePipelineState> skin = SceneKernel(@"rays_skin");
        [e setComputePipelineState:skin];
        for (const Skin& s : g_skins) {
            [e setBytes:&s.job length:sizeof(s.job) atIndex:0];
            [e dispatchThreads:MTLSizeMake(s.job.count, 1, 1)
                threadsPerThreadgroup:MTLSizeMake(skin.threadExecutionWidth, 1, 1)];
        }
        [e updateFence:g_made];
        [e endEncoding];
    }
    MTLInstanceAccelerationStructureDescriptor* all = [MTLInstanceAccelerationStructureDescriptor descriptor];
    all.usage = MTLAccelerationStructureUsagePreferFastBuild;
    all.instanceDescriptorType = MTLAccelerationStructureInstanceDescriptorTypeIndirect;
    all.instanceDescriptorStride = sizeof(MTLIndirectAccelerationStructureInstanceDescriptor);
    all.instanceCount = g_instances.size();
    g_framePlaced = UploadRows(g_instances, &g_placedAt);
    all.instanceDescriptorBuffer = g_framePlaced;
    all.instanceDescriptorBufferOffset = g_placedAt;
    g_frameRows = UploadRows(g_rows, &g_rowsAt);
    g_frameObjects = UploadRows(g_objects, &g_objectsAt);
    g_frameMaterials = UploadRows(g_materials, &g_materialsAt);
    if (g_framePlaced == nil || g_frameRows == nil || g_frameObjects == nil || g_frameMaterials == nil) {
        return false;
    }
    const MTLAccelerationStructureSizes sizes = [Device() accelerationStructureSizesWithDescriptor:all];
    if (g_scene == nil || g_sceneRoom < sizes.accelerationStructureSize) {
        Drop(g_scene);
        g_sceneRoom = sizes.accelerationStructureSize * 3 / 2;
        g_scene = NewStructure(g_sceneRoom);
    }
    // Every build has its own part of the scratch memory: they may run at once.
    NSUInteger scratch = 0;
    for (const Build& b : g_builds) {
        scratch += Aligned(b.scratch);
    }
    scratch = std::max(scratch, Aligned(sizes.buildScratchBufferSize));
    id<MTLBuffer> room = g_scratch;
    if (room.length < scratch) {
        room = [Device() newBufferWithLength:scratch options:MTLResourceStorageModePrivate];
        if (scratch <= 16u << 20) {  // (a level's first is much more than any later frame's)
            g_scratch = room;
        }
    }
    if (!g_builds.empty()) {
        id<MTLAccelerationStructureCommandEncoder> e = [commands accelerationStructureCommandEncoder];
        [e waitForFence:g_used];
        [e waitForFence:g_made];
        NSUInteger at = 0;
        for (const Build& b : g_builds) {
            if (b.refit) {
                [e refitAccelerationStructure:b.into descriptor:b.what destination:nil scratchBuffer:room scratchBufferOffset:at];
            } else {
                [e buildAccelerationStructure:b.into descriptor:b.what scratchBuffer:room scratchBufferOffset:at];
            }
            at += Aligned(b.scratch);
        }
        [e updateFence:g_made];
        [e endEncoding];
    }
    id<MTLAccelerationStructureCommandEncoder> e = [commands accelerationStructureCommandEncoder];
    [e waitForFence:g_used];
    [e waitForFence:g_made];
    [e buildAccelerationStructure:g_scene descriptor:all scratchBuffer:room scratchBufferOffset:0];
    [e updateFence:g_made];
    [e endEncoding];
    [commands addCompletedHandler:^(id<MTLCommandBuffer> done) {
        Took(done, g_counts.gpu);
    }];
    RayMemorySettled();
    [commands commit];
    return true;
}

// Before the first of all.
void Start() {
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSError* error = nil;
        MTLResidencySetDescriptor* desc = [MTLResidencySetDescriptor new];
        desc.label = @"rays";
        g_residency = [Device() newResidencySetWithDescriptor:desc error:&error];
        if (g_residency == nil) {
            std::fprintf(stderr, "frontline: rays: %s\n", error.localizedDescription.UTF8String);
            std::abort();
        }
        [Queue() addResidencySet:g_residency];
        g_made = [Device() newFence];
        g_used = [Device() newFence];
        const char* rays = std::getenv("FRONTLINE_RAYS");
        g_alternate = rays != nullptr && std::strcmp(rays, "alternate") == 0;
        const uint64_t start = NowNanos();
        MakeRayKernels(@[ @"rays_lights", @"rays_lights_hand", @"rays_water", @"rays_shine", @"rays_around" ]);
        if (g_perf.on) {
            std::fprintf(stderr, "[perf] rays: kernels made in %.0f ms\n", (double)(NowNanos() - start) * 1e-6);
        }
    });
}

RayCheckUniforms UniformsFor(const float proj[8], const float rect[4], bool differences) {
    RayCheckUniforms u = {};
    std::memcpy(u.proj, proj, sizeof(u.proj));
    std::memcpy(u.rect, rect, sizeof(u.rect));
    u.differences = differences ? 1 : 0;
    return u;
}

}  // namespace

bool RaysOn() { return RayTracing() && !g_hidden && !(g_alternate && g_otherSecond); }
void SetRaysHidden(bool hidden) { g_hidden = hidden; }

bool InRayView() { return g_inView; }

bool RaysReady() { return g_ready && g_readyFrame == FrameNumber(); }

void BeginRayView(const float view[3][4]) {
    Start();
    StartCommands();
    g_counts.cpu -= g_perf.on ? NowNanos() : 0;
    g_inView = true;
    g_ready = false;
    std::memcpy(g_camera, view, sizeof(g_camera));
    g_levelShown.clear();
    g_instances.clear();
    g_rows.clear();
    g_objects.clear();
    g_materials.clear();
    g_builds.clear();
    g_skins.clear();
    LetGoOfOld();
}

void EndRayView() {
    g_inView = false;
    AddLevel();
    ForgetTheGone();
    g_counts.frames++;
    g_counts.instances += g_instances.size();
    g_counts.built += g_builds.size();
    if (!g_instances.empty()) {
        g_ready = MakeScene();
        g_readyFrame = FrameNumber();
    }
    g_counts.cpu += g_perf.on ? NowNanos() : 0;
    // (Descriptors hold their buffers.)
    g_builds.clear();
    g_skins.clear();
}

void ClearRayLevel() {
    ForgetMadeLevel();
    g_level.clear();
}

void AddRayLevel(const void* owner, uint8_t kind, const std::vector<uint32_t>& indices) {
    if (!indices.empty()) {
        g_level.push_back({owner, kind, indices});
    }
}

void SetRayLevelVertices(id<MTLBuffer> positions, id<MTLBuffer> vertices) {
    Start();
    if (positions == g_levelPositions && vertices == g_levelVertices) {
        return;
    }
    Drop(g_levelPositions);
    Drop(g_levelVertices);
    g_levelPositions = positions;
    g_levelVertices = vertices;
    Keep(positions);
    Keep(vertices);
}

void SetRayLevelMaterials(const std::vector<SceneMaterial>& materials) {
    Start();
    Drop(g_levelMaterials);
    static const SceneMaterial none = {};
    g_levelMaterials = [Device() newBufferWithBytes:materials.empty() ? &none : materials.data()
                                             length:std::max<size_t>(materials.size(), 1) * sizeof(SceneMaterial)
                                            options:MTLResourceStorageModeShared];
    Keep(g_levelMaterials);
}

void ShowRayLevel(const void* owner) { g_levelShown.push_back(owner); }

void AddRayThings(const RayThings& things) {
    const uint32_t firstObject = (uint32_t)g_objects.size();
    g_objects.insert(g_objects.end(), things.objects->begin(), things.objects->end());
    if (things.skinned) {
        AddCharacters(things, firstObject);
    } else {
        AddProps(things, firstObject);
    }
}

void ForgetRayMesh(uint32_t number) {
    if (const auto at = g_props.find(number); at != g_props.end()) {
        Drop(at->second);
        g_props.erase(at);
    }
}

void RayMemory(id<MTLBuffer> buffer) {
    if (RayTracingSupported() && buffer != nil) {
        Start();
        Keep(buffer);
    }
}

void LetGoRayMemory(id<MTLBuffer> buffer) {
    if (RayTracingSupported()) {
        Drop(buffer);
    }
}

void RayMemorySettled() {
    if (g_residencyChanged) {
        [g_residency commit];
        g_residencyChanged = false;
    }
}

void RaysPassBegan(id<MTLRenderCommandEncoder> encoder) {
    if (RaysReady()) {
        [encoder waitForFence:g_made beforeStages:MTLRenderStageFragment];
    }
}

void RaysPassEnds(id<MTLRenderCommandEncoder> encoder) {
    if (RaysReady()) {
        [encoder updateFence:g_used afterStages:MTLRenderStageFragment];
    }
}

void NoteRayView(const float camera[3][4]) {
    g_sceneFog = g_view;
    std::memcpy(g_sceneCamera, camera, sizeof(g_sceneCamera));
}

id<MTLBuffer> RaySceneFor(const float camera[3][4], uint32_t* offset) {
    RaySceneUniforms u = {};
    u.scene = IdOf(g_scene)._impl;
    u.rows = g_frameRows.gpuAddress + g_rowsAt;
    u.objects = g_frameObjects.gpuAddress + g_objectsAt;
    u.materials = g_frameMaterials.gpuAddress + g_materialsAt;
    u.levelMaterials = g_levelMaterials.gpuAddress;
    u.placed = g_framePlaced.gpuAddress + g_placedAt;
    Between(camera, g_camera, u.toRays);
    std::memcpy(u.fogColor, g_view.fogColor, sizeof(u.fogColor));
    std::memcpy(u.fog, g_view.fog, sizeof(u.fog));
    u.depth[0] = 1.0f - g_view.projection[5];
    u.depth[1] = g_view.projection[6];
    u.far = g_view.far > 0.0f ? g_view.far : 4000.0f;
    u.fogType = g_view.fogType;
    u.tint = g_worldTint.load(std::memory_order_relaxed);
    u.numLights = g_numLights;
    std::memcpy(u.lights, g_lights, sizeof(g_lights));
    return Upload(&u, sizeof(u), offset);
}

// How far from a light it's still worth asking whether it's in the way: past that it adds
// less than anyone sees (scene_shader.cpp world_fragment and ObjectLit).
static float WorthAsking(const NativePointLight& l) {
    const float bright = std::max({l.color[0], l.color[1], l.color[2]});
    float most = 0.0f;
    for (int i = 1; i <= 64; i++) {
        const float at = (float)i / 64.0f * kLightReach;  // in radii
        const float far = at / kLightReach, left = 1.0f - far * far * far * far;
        const float level = left * left / (1.0f + 6.0f * at * at), object = std::max(1.0f - at * at, 0.0f);
        if (bright * std::max(level, object) > 0.012f) {
            most = at;
        }
    }
    return most * l.radius;
}

void TraceLights(const float camera[3][4], const NativePointLight* lights, int count) {
    MTLViewport viewport;
    MTLScissorRect scissor;
    if (!InOtherView()) {
        g_numLights = RaysReady() ? (uint32_t)count : 0;
        float to[3][4];
        Between(camera, g_camera, to);
        for (uint32_t i = 0; i < g_numLights; i++) {
            const NativePointLight& l = lights[i];
            for (int r = 0; r < 3; r++) {
                g_lights[i][0][r] = to[r][0] * l.pos[0] + to[r][1] * l.pos[1] + to[r][2] * l.pos[2] + to[r][3];
                g_lights[i][1][r] = l.color[r];
            }
            g_lights[i][0][3] = l.radius;
        }
    }
    if (count == 0 || InOtherView() || !RaysReady() || g_view.projection[0] != 0.0f || !ViewRect(&viewport, &scissor)) {
        return;
    }
    const uint32_t width = (g_picture.width + 1) / 2, height = (g_picture.height + 1) / 2;
    if (g_places == nil || g_places.width != width || g_places.height != height) {
        MTLTextureDescriptor* desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRG32Uint
                                                                                        width:width
                                                                                       height:height
                                                                                    mipmapped:NO];
        desc.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
        desc.storageMode = MTLStorageModePrivate;
        g_places = [Device() newTextureWithDescriptor:desc];
        desc.pixelFormat = MTLPixelFormatRGBA32Uint;
        g_placesEven = [Device() newTextureWithDescriptor:desc];
        g_onHand = [Device() newBufferWithLength:8 options:MTLResourceStorageModePrivate];
    }
    RayLightsUniforms u = {};
    std::memcpy(u.proj, g_view.projection, sizeof(g_view.projection));
    const float rect[4] = {(float)viewport.originX, (float)viewport.originY, (float)viewport.width, (float)viewport.height};
    std::memcpy(u.rect, rect, sizeof(rect));
    u.count = (uint32_t)count;
    for (int i = 0; i < count; i++) {
        const NativePointLight& l = lights[i];
        const float at[4] = {l.pos[0], l.pos[1], l.pos[2], l.size};
        std::memcpy(u.lights[i].at, at, sizeof(at));
        u.lights[i].reach = WorthAsking(l);
        u.big += l.size >= kSoftLight ? 1 : 0;
    }
    uint32_t at;
    id<MTLBuffer> scene = RaySceneFor(camera, &at);
    if (scene == nil) {
        return;
    }
    // (Before the frame's own commands, as the scene was made.)
    id<MTLCommandBuffer> commands = [Queue() commandBuffer];
    commands.label = @"rays to lights";
    id<MTLComputeCommandEncoder> e = [commands computeCommandEncoder];
    [e waitForFence:g_made];
    [e setBuffer:scene offset:at atIndex:0];
    [e setBytes:&u length:sizeof(u) atIndex:1];
    SetRayKernel(e, @"rays_lights");
    [e setTexture:g_places atIndex:0];
    [e dispatchThreads:MTLSizeMake(width, height, 1) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)];
    SetRayKernel(e, @"rays_lights_hand");
    [e setBuffer:g_onHand offset:0 atIndex:2];
    [e dispatchThreads:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(1, 1, 1)];
    [e setComputePipelineState:SceneKernel(@"rays_lights_even")];
    [e setTexture:g_placesEven atIndex:1];
    [e dispatchThreads:MTLSizeMake(width, height, 1) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)];
    [e updateFence:g_used];
    [e endEncoding];
    [commands addCompletedHandler:^(id<MTLCommandBuffer> done) {
        const uint64_t took = Took(done, g_counts.lights);
        if (took > g_counts.lightsMost.load(std::memory_order_relaxed)) {  // (they finish one by one)
            g_counts.lightsMost.store(took, std::memory_order_relaxed);
        }
    }];
    RayMemorySettled();
    [commands commit];
    g_placesFrame = FrameNumber();
}

id<MTLTexture> LightPlaces() { return g_placesFrame == FrameNumber() && !InOtherView() ? g_placesEven : nil; }
id<MTLBuffer> LightsOnHand() { return g_onHand; }

static id<MTLBuffer> SceneAsDrawn(const float camera[3][4], uint32_t* offset);

// Has a mirror's textures the picture's size, halved.
static void MakeMirror(Mirror& m, MTLPixelFormat aheads, MTLPixelFormat shows) {
    const uint32_t width = (g_picture.width + 1) / 2, height = (g_picture.height + 1) / 2;
    if (m.face != nil && m.face.width == width && m.face.height == height) {
        return;
    }
    const auto make = [&](MTLPixelFormat format, MTLTextureUsage usage, bool smaller) {
        MTLTextureDescriptor* desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                                                        width:width
                                                                                       height:height
                                                                                    mipmapped:smaller];
        desc.usage = usage;
        desc.storageMode = MTLStorageModePrivate;
        return [Device() newTextureWithDescriptor:desc];
    };
    constexpr MTLTextureUsage kDrawn = MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget;
    constexpr MTLTextureUsage kWritten = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
    m.face = make(MTLPixelFormatRGBA16Float, kDrawn, false);
    m.ahead = make(aheads, kDrawn, false);
    m.depth = make(MTLPixelFormatDepth32Float, MTLTextureUsageRenderTarget, false);
    m.out[0] = make(MTLPixelFormatRGBA16Float, kWritten, true);
    m.out[1] = make(shows, kWritten, true);
}

// Begins the pass that draws how it lies, for what's drawn through `view` and g_view.
// (Its commands go before the frame's own, as the scene was made.)
static void BeginMirror(Mirror& m, const float view[3][4], NSString* label) {
    MTLViewport viewport;
    MTLScissorRect scissor;
    ViewRect(&viewport, &scissor);
    m.uniforms = {};
    std::memcpy(m.uniforms.view, view, sizeof(m.uniforms.view));
    std::memcpy(m.uniforms.proj, g_view.projection, sizeof(g_view.projection));
    const double rect[4] = {viewport.originX, viewport.originY, viewport.width, viewport.height};
    for (int i = 0; i < 4; i++) {
        m.uniforms.rect[i] = (float)rect[i] * 0.5f;
    }
    m.scene = RaySceneFor(view, &m.sceneAt);
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = m.face;
    pass.colorAttachments[1].texture = m.ahead;
    for (int i = 0; i < 2; i++) {
        pass.colorAttachments[i].loadAction = MTLLoadActionClear;
        pass.colorAttachments[i].clearColor = MTLClearColorMake(0, 0, 0, 0);
        pass.colorAttachments[i].storeAction = MTLStoreActionStore;
    }
    pass.depthAttachment.texture = m.depth;
    pass.depthAttachment.loadAction = MTLLoadActionClear;
    pass.depthAttachment.clearDepth = 1.0;
    pass.depthAttachment.storeAction = MTLStoreActionDontCare;
    m.commands = [Queue() commandBuffer];
    m.commands.label = label;
    m.pass = [m.commands renderCommandEncoderWithDescriptor:pass];
}

// Ends it, and traces.
static void EndMirror(Mirror& m, NSString* kernel, std::atomic<uint64_t>* took) {
    [m.pass endEncoding];
    m.pass = nil;
    id<MTLComputeCommandEncoder> e = [m.commands computeCommandEncoder];
    [e waitForFence:g_made];
    SetRayKernel(e, kernel);
    [e setBuffer:m.scene offset:m.sceneAt atIndex:0];
    [e setBytes:&m.uniforms length:sizeof(m.uniforms) atIndex:1];
    const uint32_t tint = g_skyTint.load(std::memory_order_relaxed);
    [e setBytes:&tint length:sizeof(tint) atIndex:2];
    [e setTexture:m.face atIndex:0];
    [e setTexture:m.ahead atIndex:1];
    [e setTexture:m.out[0] atIndex:2];
    [e setTexture:m.out[1] atIndex:3];
    [e setTexture:SkyToReflect(SkyCube()) atIndex:4];
    [e dispatchThreads:MTLSizeMake(m.face.width, m.face.height, 1) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)];
    [e updateFence:g_used];
    [e endEncoding];
    id<MTLBlitCommandEncoder> blit = [m.commands blitCommandEncoder];
    [blit generateMipmapsForTexture:m.out[0]];
    [blit generateMipmapsForTexture:m.out[1]];
    [blit endEncoding];
    [m.commands addCompletedHandler:^(id<MTLCommandBuffer> done) {
        Took(done, *took);
    }];
    RayMemorySettled();
    [m.commands commit];
    m.commands = nil;
}

void HalfView(id<MTLRenderCommandEncoder> e, const MTLViewport& viewport, const MTLScissorRect& scissor) {
    const NSUInteger right = scissor.x + scissor.width, bottom = scissor.y + scissor.height;
    [e setDepthStencilState:DepthState(true, true)];
    [e setViewport:(MTLViewport){viewport.originX * 0.5, viewport.originY * 0.5, viewport.width * 0.5, viewport.height * 0.5,
                                 viewport.znear, viewport.zfar}];
    [e setScissorRect:(MTLScissorRect){scissor.x / 2, scissor.y / 2, (right + 1) / 2 - scissor.x / 2,
                                       (bottom + 1) / 2 - scissor.y / 2}];
}

id<MTLRenderCommandEncoder> BeginWaterMirror(const float view[3][4]) {
    if (!RaysReady() || InOtherView() || g_view.projection[0] != 0.0f) {
        return nil;
    }
    MakeMirror(g_water, MTLPixelFormatR32Float, MTLPixelFormatRG16Float);
    BeginMirror(g_water, view, @"rays from the water");
    return g_water.pass;
}

void EndWaterMirror() { EndMirror(g_water, @"rays_water", &g_counts.water); }

id<MTLRenderCommandEncoder> ShinePass(const float view[3][4]) {
    MTLViewport viewport;
    MTLScissorRect scissor;
    if (g_shine.pass != nil) {
        return g_shine.pass;
    }
    if (!RaysReady() || InOtherView() || g_view.projection[0] != 0.0f || !ViewRect(&viewport, &scissor)) {
        return nil;
    }
    MakeMirror(g_shine, MTLPixelFormatRG32Float, MTLPixelFormatRGBA16Float);
    BeginMirror(g_shine, view, @"rays from what shines");
    return g_shine.pass;
}

uint32_t MirrorAround(const float view[3][4], const float eye[3], float size, float least, uint64_t id) {
    const bool hand = id == kInHand;
    if (!RaysReady() || InOtherView() || g_view.projection[0] != 0.0f) {
        return 0;
    }
    Around& a = hand ? g_aroundHand : g_around;
    const float away = std::sqrt(eye[0] * eye[0] + eye[1] * eye[1] + eye[2] * eye[2]);
    // (Those far off do it less and less, so none is seen to stop.)
    const float far = away / std::max(size, 1e-3f);
    const uint32_t much = hand ? 255 : (uint32_t)(std::clamp(4.0f - 4.0f * far / g_aroundFar, 0.0f, 1.0f) * 255.0f);
    float to[3][4], place[3];
    Between(view, g_camera, to);
    for (int r = 0; r < 3; r++) {
        place[r] = to[r][0] * eye[0] + to[r][1] * eye[1] + to[r][2] * eye[2] + to[r][3];
    }
    for (uint32_t i = 0; i < a.count; i++) {  // (another piece of the same)
        float* const p = a.u.all[i].place;
        const float x = p[0] - place[0], y = p[1] - place[1], z = p[2] - place[2];
        if (hand || (a.ids[i] == id && x * x + y * y + z * z < 0.5f * 0.5f)) {
            p[3] = std::max(p[3], least);
            return (i + 1) | much << 16;
        }
    }
    if (!hand && far < kAroundFar) {
        g_aroundAway.push_back(far);
    }
    if (much == 0 || a.count == a.most) {
        return 0;
    }
    a.ids[a.count] = id;
    auto& at = a.u.all[a.count++];
    std::copy(place, place + 3, at.place);
    at.place[3] = least;
    at.ahead[0] = std::max(-eye[2], 0.0f);
    at.ahead[1] = std::max(away, 1e-3f);
    return a.count | much << 16;
}

id<MTLTexture> MirroredAround(bool hand) {
    Around& a = hand ? g_aroundHand : g_around;
    if (a.cubes == nil) {
        MTLTextureDescriptor* desc = [[MTLTextureDescriptor alloc] init];
        desc.textureType = MTLTextureTypeCubeArray;
        desc.pixelFormat = MTLPixelFormatRGBA16Float;
        desc.width = desc.height = a.size;
        desc.arrayLength = a.most;
        desc.mipmapLevelCount = (NSUInteger)std::log2(a.size) - 1;  // (down to 4 x 4)
        desc.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
        desc.storageMode = MTLStorageModePrivate;
        a.cubes = [Device() newTextureWithDescriptor:desc];
        for (NSUInteger level = 0; level < desc.mipmapLevelCount; level++) {
            const auto view = [&](MTLTextureType type) {
                return [a.cubes newTextureViewWithPixelFormat:desc.pixelFormat
                                                  textureType:type
                                                       levels:NSMakeRange(level, 1)
                                                       slices:NSMakeRange(0, a.most * 6)];
            };
            a.flat.push_back(view(MTLTextureType2DArray));
            a.smaller.push_back(view(MTLTextureTypeCubeArray));
        }
    }
    return a.cubes;
}

// Traces what was asked for.
static void TraceAround() {
    // (More than there's room for: next time only as far as there is.)
    float far = kAroundFar;
    if (g_aroundAway.size() > kMostAround) {
        std::nth_element(g_aroundAway.begin(), g_aroundAway.begin() + kMostAround, g_aroundAway.end());
        far = g_aroundAway[kMostAround];
    }
    g_aroundFar = std::min(far, g_aroundFar * 1.02f + 0.01f);
    g_aroundAway.clear();
    if (g_aroundHand.count + g_around.count == 0) {
        return;
    }
    g_counts.around += g_aroundHand.count + g_around.count;
    uint32_t sceneAt;
    id<MTLBuffer> scene = SceneAsDrawn(g_camera, &sceneAt);
    if (scene == nil) {
        g_aroundHand.count = g_around.count = 0;
        return;
    }
    id<MTLCommandBuffer> commands = [Queue() commandBuffer];
    commands.label = @"rays around what shines";
    id<MTLComputeCommandEncoder> e = [commands computeCommandEncoder];
    [e waitForFence:g_made];
    const uint32_t tint = g_skyTint.load(std::memory_order_relaxed);
    for (Around* a : {&g_aroundHand, &g_around}) {
        if (a->count == 0) {
            continue;
        }
        MirroredAround(a == &g_aroundHand);
        std::memcpy(a->u.turn, g_camera, sizeof(a->u.turn));
        uint32_t at;
        id<MTLBuffer> uniforms = Upload(&a->u, sizeof(a->u), &at);
        const auto run = [&](uint32_t size) {
            [e dispatchThreads:MTLSizeMake(size, size, a->count * 6) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)];
        };
        SetRayKernel(e, @"rays_around");
        [e setBuffer:scene offset:sceneAt atIndex:0];
        [e setBuffer:uniforms offset:at atIndex:1];
        [e setBytes:&tint length:sizeof(tint) atIndex:2];
        [e setTexture:a->flat[0] atIndex:0];
        [e setTexture:SkyToReflect(SkyCube()) atIndex:1];
        run(a->size);
        [e setComputePipelineState:SceneKernel(@"rays_around_smaller")];
        for (size_t level = 1; level < a->flat.size(); level++) {
            [e setTexture:a->smaller[level - 1] atIndex:0];
            [e setTexture:a->flat[level] atIndex:1];
            run(a->size >> level);
        }
        a->count = 0;
    }
    [e updateFence:g_used];
    [e endEncoding];
    [commands addCompletedHandler:^(id<MTLCommandBuffer> done) {
        Took(done, g_counts.shine);
    }];
    RayMemorySettled();
    [commands commit];
}

// What the camera sees at places in the picture (shine.h): for each, the material's texture.
struct RaySeenAt {
    uint64_t texture;  // its id on the GPU, or 0
    float st[2];
};
struct {
    id<MTLCommandBuffer> commands;
    id<MTLBuffer> answer;
} g_pointing;

static id<MTLCommandBuffer> LookAt(const std::vector<float>& places, id<MTLBuffer> __strong* answers) {
    uint32_t sceneAt, placesAt;
    id<MTLBuffer> scene = SceneAsDrawn(g_sceneCamera, &sceneAt);
    id<MTLBuffer> from = Upload(places.data(), (uint32_t)(places.size() * sizeof(float)), &placesAt);
    if (scene == nil || from == nil) {
        return nil;
    }
    const NSUInteger count = places.size() / 2;
    *answers = [Device() newBufferWithLength:count * sizeof(RaySeenAt) options:MTLResourceStorageModeShared];
    id<MTLCommandBuffer> commands = [Queue() commandBuffer];
    commands.label = @"rays to what's seen";
    id<MTLComputeCommandEncoder> e = [commands computeCommandEncoder];
    [e waitForFence:g_made];
    [e setComputePipelineState:SceneKernel(@"rays_seen")];
    [e setBuffer:scene offset:sceneAt atIndex:0];
    [e setBytes:g_sceneFog.projection length:sizeof(g_sceneFog.projection) atIndex:1];
    [e setBuffer:from offset:placesAt atIndex:2];
    [e setBuffer:*answers offset:0 atIndex:3];
    [e dispatchThreads:MTLSizeMake(count, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)];
    [e updateFence:g_used];
    [e endEncoding];
    RayMemorySettled();
    [commands commit];
    return commands;
}

// FRONTLINE_SHINE_SEEN: says what the picture shows, once the camera rests.
static void SaySeen() {
    static float said[3][4], last[3][4];
    const bool rests = std::memcmp(last, g_sceneCamera, sizeof(last)) == 0;
    std::memcpy(last, g_sceneCamera, sizeof(last));
    if (!rests || std::memcmp(said, g_sceneCamera, sizeof(said)) == 0) {
        return;
    }
    std::memcpy(said, g_sceneCamera, sizeof(said));
    constexpr int kAcross = 160, kDown = 90;
    std::vector<float> places;
    for (int i = 0; i < kAcross * kDown; i++) {
        places.push_back(((float)(i % kAcross) + 0.5f) / kAcross);
        places.push_back(((float)(i / kAcross) + 0.5f) / kDown);
    }
    id<MTLBuffer> answers;
    id<MTLCommandBuffer> commands = LookAt(places, &answers);
    [commands waitUntilCompleted];
    if (commands == nil) {
        return;
    }
    const RaySeenAt* seen = static_cast<const RaySeenAt*>(answers.contents);
    std::map<uint64_t, std::vector<int>> by;
    for (int i = 0; i < kAcross * kDown; i++) {
        if (seen[i].texture != 0) {
            by[seen[i].texture].push_back(i);
        }
    }
    std::string line = "[seen] " + std::to_string(kAcross * kDown);
    for (const auto& [id, at] : by) {
        Surface s;
        if (!SurfaceOf(id, &s)) {
            continue;
        }
        static std::set<uint64_t> written;
        static const char* const folder = std::getenv("FRONTLINE_SHINE_SEEN");
        if (std::strchr(folder, '/') != nullptr && written.insert(s.key).second) {
            char path[1024];
            std::snprintf(path, sizeof(path), "%s/%016llx.ppm", folder, s.key);
            if (FILE* f = std::fopen(path, "wb")) {
                const std::vector<uint8_t> rgba = PixelsOf(id);
                std::fprintf(f, "P6\n%u %u\n255\n", s.width, s.height);
                for (size_t i = 0; i < rgba.size(); i += 4) {
                    std::fwrite(&rgba[i], 1, 3, f);
                }
                std::fclose(f);
            }
        }
        // (The place nearest the middle of all, which may itself be off it.)
        float x = 0.0f, y = 0.0f;
        for (const int i : at) {
            x += places[(size_t)i * 2] / (float)at.size();
            y += places[(size_t)i * 2 + 1] / (float)at.size();
        }
        const int middle = *std::min_element(at.begin(), at.end(), [&](int a, int b) {
            return std::hypot(places[(size_t)a * 2] - x, places[(size_t)a * 2 + 1] - y) <
                   std::hypot(places[(size_t)b * 2] - x, places[(size_t)b * 2 + 1] - y);
        });
        char text[96];
        std::snprintf(text, sizeof(text), " %016llx:%zu:%ux%u:%.3f:%.3f", s.key, at.size(), s.width, s.height,
                      (double)places[(size_t)middle * 2], (double)places[(size_t)middle * 2 + 1]);
        line += text;
    }
    std::fprintf(stderr, "%s\n", line.c_str());
}

static void SeeSurfaces() {
    static const bool say = std::getenv("FRONTLINE_SHINE_SEEN") != nullptr;
    if (g_pointing.commands != nil && g_pointing.commands.status >= MTLCommandBufferStatusCompleted) {
        const RaySeenAt seen = *static_cast<const RaySeenAt*>(g_pointing.answer.contents);
        Surface surface;
        const bool any = seen.texture != 0 && SurfaceOf(seen.texture, &surface);
        NotePointed(any ? &surface : nullptr, seen.st);
        g_pointing.commands = nil;
    }
    if (!RaysReady() || g_sceneFog.projection[0] != 0.0f) {
        return;
    }
    float at[2];
    if (g_pointing.commands == nil && PointAsked(at)) {
        g_pointing.commands = LookAt({at[0], at[1]}, &g_pointing.answer);
    }
    if (say) {
        SaySeen();
    }
}

void EndShine() {
    TraceAround();
    SeeSurfaces();
    if (g_shine.pass != nil) {
        EndMirror(g_shine, @"rays_shine", &g_counts.shine);
    }
}

id<MTLTexture> MirroredInShine(int which) { return g_shine.out[which]; }

id<MTLTexture> MirroredInWater(int which) { return g_water.out[which]; }

// RaySceneFor with the level's fog: the frame's last has none.
static id<MTLBuffer> SceneAsDrawn(const float camera[3][4], uint32_t* offset) {
    const View now = g_view;
    g_view = g_sceneFog;
    id<MTLBuffer> scene = RaySceneFor(camera, offset);
    g_view = now;
    return scene;
}

bool RaysShown() {
    static const bool shown = [] {
        const char *view = std::getenv("FRONTLINE_SCENE_VIEW"), *check = std::getenv("FRONTLINE_RAYS_CHECK");
        return (view != nullptr && (std::strcmp(view, "rays") == 0 || std::strcmp(view, "raydiff") == 0)) ||
               (check != nullptr && std::atoi(check) != 0);
    }();
    return shown;
}

void CheckRays(id<MTLTexture> picture, id<MTLTexture> depth, const float camera[3][4], const float proj[8],
               const float rect[4]) {
    static const bool check = std::getenv("FRONTLINE_RAYS_CHECK") != nullptr;
    if (!check || !RaysReady() || proj[0] != 0.0f) {
        return;
    }
    uint32_t at;
    id<MTLBuffer> scene = SceneAsDrawn(camera, &at);
    id<MTLBuffer> counts = [Device() newBufferWithLength:5 * 4 options:MTLResourceStorageModeShared];
    if (scene == nil) {
        return;
    }
    const RayCheckUniforms u = UniformsFor(proj, rect, false);
    id<MTLComputeCommandEncoder> e = [g_picture.commands computeCommandEncoder];
    [e waitForFence:g_made];
    SetRayKernel(e, @"rays_check");
    [e setBuffer:scene offset:at atIndex:0];
    [e setBytes:&u length:sizeof(u) atIndex:1];
    [e setBuffer:counts offset:0 atIndex:2];
    [e setTexture:picture atIndex:0];
    [e setTexture:depth atIndex:1];
    [e dispatchThreads:MTLSizeMake(picture.width, picture.height, 1) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)];
    [e updateFence:g_used];
    [e endEncoding];
    static uint64_t sum[5];  // (the completion handlers')
    static uint32_t frames;
    [g_picture.commands addCompletedHandler:^(id<MTLCommandBuffer>) {
        const uint32_t* c = static_cast<const uint32_t*>(counts.contents);
        for (int i = 0; i < 5; i++) {
            sum[i] += c[i];
        }
        if (++frames % 60 == 0) {
            const double all = (double)std::max<uint64_t>(sum[1] + sum[2] + sum[3] + sum[4], 1);
            std::fprintf(stderr,
                         "[rays] check %u: of %.0f pixels a frame %.2f%% the same, %.3f%% nearer, %.3f%% farther, "
                         "%.2f%% another color\n",
                         frames, all / 60, sum[1] * 100.0 / all, sum[2] * 100.0 / all, sum[3] * 100.0 / all,
                         sum[4] * 100.0 / all);
            std::fill(std::begin(sum), std::end(sum), 0ull);
        }
    }];
}

void ShowRays(id<MTLTexture> target, id<MTLTexture> picture, id<MTLTexture> depth, bool differences,
              const float camera[3][4], const float proj[8], const float rect[4]) {
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = target;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> e = [g_picture.commands renderCommandEncoderWithDescriptor:pass];
    uint32_t at;
    id<MTLBuffer> scene = RaysReady() && proj[0] == 0.0f ? SceneAsDrawn(camera, &at) : nil;
    if (scene != nil) {
        RaysPassBegan(e);
        const RayCheckUniforms u = UniformsFor(proj, rect, differences);
        SetRayCover(e, @"rays_show");
        [e setFragmentBuffer:scene offset:at atIndex:0];
        [e setFragmentBytes:&u length:sizeof(u) atIndex:1];
        [e setFragmentTexture:picture atIndex:0];
        [e setFragmentTexture:depth atIndex:1];
        [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        RaysPassEnds(e);
    }
    [e endEncoding];
}

void RaysSecond() {
    auto& c = g_counts;
    if (c.frames != 0) {
        const double n = (double)c.frames;
        std::fprintf(stderr,
                     "[perf] rays: scene in %.2f ms on the game thread, %.2f on the GPU | %.0f placed: %zu of the level, "
                     "%.0f props, %.0f characters (%.1f posed, %.0f vertices) | %.0fk triangles | %.1f built | %.0f MB | "
                     "lights %.2f ms, at most %.2f | water %.2f ms | shine %.2f ms, %.1f around\n",
                     (double)c.cpu / n * 1e-6, (double)c.gpu.exchange(0) / n * 1e-6, c.instances / n, g_levelMade.size(),
                     c.props / n, c.characters / n, c.posed / n, c.vertices / n, c.triangles / n / 1000, c.built / n,
                     (double)g_residency.allocatedSize / 1048576.0, (double)c.lights.exchange(0) / n * 1e-6,
                     (double)c.lightsMost.exchange(0) * 1e-6, (double)c.water.exchange(0) / n * 1e-6,
                     (double)c.shine.exchange(0) / n * 1e-6, (double)c.around / n);
    }
    c.frames = c.instances = c.props = c.characters = c.posed = c.vertices = c.triangles = c.built = c.cpu = c.around = 0;
    g_otherSecond = !g_otherSecond;
}

void ResetRays() {
    if (g_residency == nil) {
        return;
    }
    ClearRayLevel();
    for (auto& [number, structure] : g_props) {
        Drop(structure);
    }
    g_props.clear();
    for (auto& [key, c] : g_characters) {
        Drop(c.structure);
        Drop(c.skinned);
    }
    g_characters.clear();
    Drop(g_scene);
    Drop(g_levelPositions);
    Drop(g_levelVertices);
    Drop(g_levelMaterials);
    g_scene = nil;
    g_levelPositions = g_levelVertices = g_levelMaterials = nil;
    g_frameRows = g_frameObjects = g_frameMaterials = nil;
    g_ready = g_inView = false;
    g_placesFrame = ~0u;
    for (const LetGo& old : g_letGo) {  // (the GPU is done)
        [g_residency removeAllocation:old.what];
    }
    g_letGo.clear();
    [g_residency commit];
    g_residencyChanged = false;
}

void RaysRewound() {
    for (auto& [key, c] : g_characters) {
        c.pose = 0;
    }
}

}  // namespace frontline::render

extern "C" void NativeRaysHide(int what) {
    frontline::render::SetRaysHidden(what == NATIVE_RAYS_ALL);
    frontline::render::SetShineHidden(what == NATIVE_RAYS_SHINE);
}

bool frontline::RayTracingSupported() {
    static const bool supported = [] {
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        return [device supportsFamily:MTLGPUFamilyApple9] && device.supportsRaytracingFromRender;
    }();
    return supported;
}
