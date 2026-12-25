// The scene as rays are traced through it (ROADMAP GR1): what's solid or
// see-through in the level around the player, in structures the GPU searches for
// what a ray meets first, and what each triangle in them looks like.
//
// - The level: a structure for each kind of surface, over all the compartments that
//   show. Made at the first frame, and again if others show (world.mm).
// - Props: a structure for each mesh, made when it's first near.
// - Characters: their bodies are put in this frame's pose by the GPU, and their
//   structures fitted to it. One that hasn't moved keeps the last's. Faces are at
//   rest.
// The game draws props and characters once more for it, which collects them
// (frontline/scene.h NATIVE_VIEW_RAYS; objects.mm). Then all of it is one
// structure of placed ones, made anew each frame.
//
// Not in it: the weapon in hand, stickers, particles, and the disc's water where
// the GPU draws another.
//
// Rays are in the space of that view: the world's axes, as an eye would have them
// (x right, y up, z back), with the camera in the middle.
//
// Only on chips that trace in hardware (M3 and later).
//
// Development:
// - FRONTLINE_RAYS=0|1 over the setting; =alternate makes the scene only every other
//   second of FRONTLINE_PERF's.
// - FRONTLINE_SCENE_VIEW=rays draws the whole picture by rays from the camera, with
//   none of the sky, effects or weapon; =raydiff paints where that isn't what the
//   picture has at a pixel: red, the rays meet something nearer; blue, farther or
//   nothing; yellow, the same place in another color.
// - FRONTLINE_RAYS_CHECK=1: a line each second with how many pixels agree.
//   FRONTLINE_RAYS_WITHOUT=<n> leaves a compartment out, which must make it fail.
#pragma once

#ifdef __OBJC__
#import <Metal/Metal.h>

#include <cstdint>
#include <vector>

#include "frame.h"
#include "frontline/scene.h"
#include "scene_shader.h"

namespace frontline::render {

// How a surface meets a ray.
enum : uint8_t {
    kRayCull = 1,     // only its front is there
    kRayHoles = 2,    // where its texture is clear, it isn't
    kRayBlended = 4,  // it's seen through
    kRayKinds = 8,
};

// Whether frames get a scene to trace through.
bool RaysOn();
void SetRaysHidden(bool hidden);  // (to compare: they don't)
// Whether the frame being drawn has its own.
bool RaysReady();

// The rays' view (outputs.mm NativeViewBegin): between these the props and
// characters drawn go to the rays, and its end makes the scene.
void BeginRayView(const float view[3][4]);
void EndRayView();
bool InRayView();

// The level (world.mm). `owner`: the compartment. Its pieces are kept until it's
// cleared; `materials`: by chunk, asked for again whenever one changes.
void ClearRayLevel();
void AddRayLevel(const void* owner, uint8_t kind, const std::vector<uint32_t>& indices);  // into these:
void SetRayLevelVertices(id<MTLBuffer> positions, id<MTLBuffer> vertices);
void SetRayLevelMaterials(const std::vector<SceneMaterial>& materials);
void ShowRayLevel(const void* owner);  // this frame

// A prop's or character's mesh where its block has it (objects.mm).
struct RayMesh {
    uint32_t number;
    id<MTLBuffer> positions, vertices, indices;  // (positions: a prop's)
    uint32_t firstVertex, numVertices, firstIndex, numIndices;
};
struct RayPiece {
    RayMesh mesh;
    uint32_t object;
    SceneMaterial material;
    uint8_t kind;
    bool vertexColors;
};
// The things of a pass, in the rays' space.
struct RayThings {
    bool skinned, blended;
    const std::vector<SceneObject>* objects;  // `transform`: a prop's place, or its first bone's
    const std::vector<float>* transforms;     // 3 x 4 each; bones relative to their object
    const std::vector<float>* places;         // (characters) 3 x 4 for each object
    const std::vector<uint32_t>* blendedFrom;  // for each object the first of its blended vertices, or ~0
    const std::vector<short>* blendedVertices;
    const std::vector<uint64_t>* poses;  // a hash of its bones and blended vertices
    const std::vector<uint64_t>* keys;   // who it is
    const std::vector<RayPiece>* pieces;
};
void AddRayThings(const RayThings& things);
// A mesh is gone, and its number may be another's.
void ForgetRayMesh(uint32_t number);

// Keeps memory where the shaders can reach it by address (frame.mm's, the
// meshes'), until it's released: LetGo, which waits for the GPU to be done.
void RayMemory(id<MTLBuffer> buffer);
void LetGoRayMemory(id<MTLBuffer> buffer);
void RayMemorySettled();  // before a command buffer that uses it goes

// A pass that traces waits for the scene, and the next scene for it.
void RaysPassBegan(id<MTLRenderCommandEncoder> encoder);
void RaysPassEnds(id<MTLRenderCommandEncoder> encoder);

// What the shaders read (rays_shader.cpp RayScene), for what's drawn through
// `camera` (3 rows of 4) with g_view's fog: uploaded, and the offset of it.
id<MTLBuffer> RaySceneFor(const float camera[3][4], uint32_t* offset);

// Which of the scene's lights reach what's seen (rays_shader.cpp rays_lights): worked
// out as the frame begins, if there are any and it has a scene to trace in. Then
// LightPlaces has the answers, for every second pixel each way, and LightsOnHand
// those for the weapon in hand; until the next frame. nil if there are none.
constexpr float kSoftLight = 0.6f;  // lights this big have soft shadows (the shader's too)
constexpr float kLightReach = NATIVE_LIGHT_REACH;
void TraceLights(const float camera[3][4], const NativePointLight* lights, int count);
id<MTLTexture> LightPlaces();
id<MTLBuffer> LightsOnHand();

// What the water mirrors (rays_shader.cpp rays_water), drawn through `view` (3 rows of
// 4) and g_view. Begin gives a pass of half the picture's size, for how the water's
// surface lies (Target::kWater: its normal along x and y, how much that differs within
// a pixel, and 1; how far ahead it is), or nil if this frame has no scene to trace in.
// End traces. Then MirroredInWater has the two answers, as the kernel says, with smaller
// ones after them.
id<MTLRenderCommandEncoder> BeginWaterMirror(const float view[3][4]);
void EndWaterMirror();
id<MTLTexture> MirroredInWater(int which);

// What shines and mirrors what's around it (shine_file.h), but for the water. As the frame
// is drawn, each pass draws those things here too: a pass of half the picture's size, for
// how they lie (Target::kShine: scene_shader.cpp ShineLies), begun when first asked for
// (nil: they don't mirror now). `view`: the camera. As the frame's own commands go, the
// rays are traced, before them (EndShine): what's drawn reads MirroredInShine's two then.
id<MTLRenderCommandEncoder> ShinePass(const float view[3][4]);
void EndShine();
id<MTLTexture> MirroredInShine(int which);

// What the weapon in hand and other small things mirror: all of what's around them, as seen
// from one place, in a cube (rays_shader.cpp rays_around). It's looked up by the way each of
// the picture's pixels faces, so it's as fine as the picture. MirrorAround asks for one,
// to be traced with what shines (EndShine), and says which it is, for SceneRecord::around: 0
// if there's none to be had. `eye`: the middle of it or of a piece, seen through `view`, and its
// size; `least`: how near to that is still itself; `id`: which it is (its pieces share
// one), or kInHand. Then MirroredAround has them.
constexpr uint64_t kInHand = ~0ull;
uint32_t MirrorAround(const float view[3][4], const float eye[3], float size, float least, uint64_t id);
id<MTLTexture> MirroredAround(bool hand);

// Sets such a pass to draw what the picture has in this part of it, nearest first.
void HalfView(id<MTLRenderCommandEncoder> e, const MTLViewport& viewport, const MTLScissorRect& scissor);

// FRONTLINE_RAYS_CHECK, and the two views. The level is drawn through g_view and `camera` now:
void NoteRayView(const float camera[3][4]);
bool RaysShown();  // whether they need the picture's depth
void CheckRays(id<MTLTexture> picture, id<MTLTexture> depth, const float camera[3][4], const float proj[8],
               const float rect[4]);
void ShowRays(id<MTLTexture> target, id<MTLTexture> picture, id<MTLTexture> depth, bool differences,
              const float camera[3][4], const float proj[8], const float rect[4]);

void RaysSecond();   // FRONTLINE_PERF's
void ResetRays();    // rebooting, with the GPU done
void RaysRewound();  // memory is as it was before

extern const char kRaysShaderSource[];

// What the shaders read, laid out as they declare it. Addresses are the GPU's.
enum : uint32_t { kRayOfLevel, kRayOfProp, kRayOfCharacter };
enum : uint32_t { kRayHasColors = 1, kRaySeenThrough = 2 };
struct RayRow {  // what one structure's triangles are
    uint64_t positions, normals, vertices, indices;  // (normals: a character's; the others' vertices have them)
    uint32_t what, material, object, flags;  // (kRayHasColors, kRaySeenThrough)
};
static_assert(sizeof(RayRow) == 48);
struct RaySceneUniforms {
    uint64_t scene;  // the structure's id
    uint64_t rows, objects, materials, levelMaterials, placed;  // (placed: the instances themselves)
    float toRays[3][4];  // from the camera's eye space
    float fogColor[4];
    float fog[4];       // as the picture's (frame.h View),
    float depth[2];     // by the depth something ahead has there: the first, and the second over how far
    uint32_t fogType, tint;
    float far;  // nothing is drawn from farther ahead
    uint32_t numLights, pad2[2];
    float lights[NATIVE_MAX_POINT_LIGHTS][2][4];  // where each is, how far it reaches; its color
};
static_assert(sizeof(RaySceneUniforms) == 160 + 32 * NATIVE_MAX_POINT_LIGHTS);
// Kept in the level's structures with each triangle that may be a hole or is seen through.
struct RayLeaf {
    float st[3][2];
    uint8_t alpha[3], pad;
    uint32_t chunk;
};
static_assert(sizeof(RayLeaf) == 32);
static_assert(sizeof(MTLIndirectAccelerationStructureInstanceDescriptor) == 72);  // (the shader's RayPlaced)
struct RayWaterUniforms {
    float view[3][4], proj[8], rect[4];
};
struct RaySkinJob {
    uint64_t vertices, blended, bones, positions, normals;
    uint32_t count, pad;
};
static_assert(sizeof(RaySkinJob) == 48);
struct RayLightsUniforms {
    float proj[8];
    float rect[4];  // the viewport, in the picture's pixels
    uint32_t count, big, pad[2];
    struct {
        float at[4];  // in eye space; its size
        float reach, pad[3];
    } lights[NATIVE_MAX_POINT_LIGHTS];
};
static_assert(sizeof(RayLightsUniforms) == 64 + 32 * NATIVE_MAX_POINT_LIGHTS);
// A structure's place in the scene: 3 rows of 4, from its space to the rays'. `row`:
// its first RayRow.
// `leaves`: its triangles have a RayLeaf each.
inline MTLIndirectAccelerationStructureInstanceDescriptor RayInstance(MTLResourceID structure, uint8_t kind,
                                                                      const float place[3][4], uint32_t row,
                                                                      bool leaves = false) {
    MTLIndirectAccelerationStructureInstanceDescriptor to = {};
    for (int c = 0; c < 4; c++) {
        to.transformationMatrix.columns[c] = MTLPackedFloat3Make(place[0][c], place[1][c], place[2][c]);
    }
    const float(*m)[4] = place;
    const float det = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
                      m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
    uint32_t options = (kind & (kRayHoles | kRayBlended)) != 0 ? MTLAccelerationStructureInstanceOptionNonOpaque
                                                               : MTLAccelerationStructureInstanceOptionOpaque;
    options |= (kind & kRayCull) == 0 ? MTLAccelerationStructureInstanceOptionDisableTriangleCulling : 0;
    // (Which side is the front goes by its own space, where a mirrored one's is the other.)
    options |= det < 0.0f ? MTLAccelerationStructureInstanceOptionTriangleFrontFacingWindingCounterClockwise : 0;
    to.options = (MTLAccelerationStructureInstanceOptions)options;
    to.mask = (kind & kRayBlended) != 0 ? 2 : 1;
    to.userID = row | ((kind & kRayBlended) != 0 ? 1u << 30 : 0) | (leaves ? 1u << 31 : 0);  // (the shader's RowOf)
    to.accelerationStructureID = structure;
    return to;
}
struct RayCheckUniforms {
    float proj[8];
    float rect[4];
    uint32_t differences, pad[3];
};

// A kernel that traces, and the tables of the functions its searches ask about what may
// have holes (rays_hole, rays_leaf).
struct RayPipeline {
    id<MTLComputePipelineState> state;
    id<MTLIntersectionFunctionTable> holes, leaves;
    void Set(id<MTLComputeCommandEncoder> e) const {
        [e setComputePipelineState:state];
        [e setIntersectionFunctionTable:holes atBufferIndex:5];
        [e setIntersectionFunctionTable:leaves atBufferIndex:6];
    }
};
inline RayPipeline MakeRayPipeline(id<MTLDevice> device, id<MTLLibrary> library, NSString* name, NSError** error) {
    RayPipeline p = {};
    id<MTLFunction> hole = [library newFunctionWithName:@"rays_hole"], leaf = [library newFunctionWithName:@"rays_leaf"];
    MTLComputePipelineDescriptor* desc = [MTLComputePipelineDescriptor new];
    desc.computeFunction = [library newFunctionWithName:name];
    if (desc.computeFunction == nil || hole == nil || leaf == nil) {
        return p;
    }
    desc.linkedFunctions = [MTLLinkedFunctions linkedFunctions];
    desc.linkedFunctions.functions = @[ hole, leaf ];
    p.state = [device newComputePipelineStateWithDescriptor:desc options:MTLPipelineOptionNone reflection:nil error:error];
    const auto table = [&](id<MTLFunction> function) {
        MTLIntersectionFunctionTableDescriptor* one = [MTLIntersectionFunctionTableDescriptor new];
        one.functionCount = 1;
        id<MTLIntersectionFunctionTable> made = [p.state newIntersectionFunctionTableWithDescriptor:one];
        [made setFunction:[p.state functionHandleWithFunction:function] atIndex:0];
        return made;
    };
    if (p.state != nil) {
        p.holes = table(hole);
        p.leaves = table(leaf);
    }
    return p;
}

}  // namespace frontline::render
#endif
