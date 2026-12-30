// The scene renderer's shaders (scene_shader.cpp) and what they read, laid out
// as the shaders declare it.
#pragma once

#include <cstdint>

namespace frontline::render {

extern const char kSceneShaderSource[];
extern const char kSurfaceShaderSource[];  // after it and the rays'

// A row of a pass's material table.
struct SceneMaterial {
    uint64_t texture, sampler;  // GPU resource ids
    uint32_t textured;
    uint32_t bright;  // (what's flat) NATIVE_BRIGHT_*
    // With ray tracing, what mirrors (shine_file.h): how much of it each place of the
    // texture has, as a texture's id; the share straight on and glancing, the blur, and
    // how much of its own color goes for it.
    uint64_t mask;
    float share, rim, blur, cover;
};
static_assert(sizeof(SceneMaterial) == 48);

// The level: positions in one buffer (3 floats a vertex), the rest in another.
struct WorldVertex {
    int8_t nrm[3];  // 64ths
    uint8_t pad;
    uint8_t color[4];
    float st[2];
    uint32_t chunk;  // its number (WorldUniforms' records)
};
static_assert(sizeof(WorldVertex) == 20);

struct WorldLight {
    float color[4];
    float pos[4];  // eye space; and which it is of the scene's (SceneLightAt)
    float dir[4];  // and how far it reaches, with ray tracing
    float a[4];    // and 1 if it's a shot's or a blast's
    float k[4];
};

// A chunk's lights.
struct WorldLights {
    WorldLight lights[8];  // NATIVE_MAX_WALL_LIGHTS
    uint32_t count, pad[3];
};

struct WorldUniforms {
    float view[3][4];
    float proj[8];  // type, then the 6 terms (GXGetProjectionv)
    float fog[4];   // a, B mantissa, c, B shift (GXSetFog)
    float fogColor[4];
    uint32_t tint;  // RGBA8, 128 = 1.0; 0 for none (tint.h)
    uint32_t pad[3];
};

// Buffers. A record says what a chunk is drawn with this frame: its material
// in the low half, its lights in the high half.
enum : uint32_t {
    kWorldPositions,
    kWorldVertices,
    kWorldUniforms,
    kWorldRecords,
    kWorldMaterials,
    kWorldLights,
};

// The blob shadows (world.mm): the level's vertices again. Its draw's instance
// number is the shadow's.
struct SceneShadow {
    float across[2][4], down[4];
    float fade, scorch, pad[2];
};
static_assert(sizeof(SceneShadow) == 64);

struct ShadowUniforms {
    float view[3][4];
    float proj[8];
    float fog[4];
};

// Buffers. A record is a chunk's material's row; the blob is the first.
enum : uint32_t {
    kShadowPositions,
    kShadowVertices,
    kShadowUniforms,
    kShadowRecords,
    kShadowMaterials,
    kShadowShadows,
};

// Props, characters and the weapon in hand (objects.mm). A prop's vertices:
// positions in one buffer (3 floats a vertex), these in another.
struct RigidVertex {
    int8_t nrm[3];  // 64ths
    uint8_t pad;
    uint8_t color[4];
    float st[2];
};
static_assert(sizeof(RigidVertex) == 16);

// A character's, all in one buffer: 16384ths, each vertex moved by one bone.
struct SkinVertex {
    int16_t pos[3];
    int16_t nrm[3];
    int16_t st[2];
    uint8_t bone;
    uint8_t stShift;  // `st` is this many times doubled (a sticker's, which go far past the picture)
    uint8_t pad[2];
};
static_assert(sizeof(SkinVertex) == 20);

// A face's vertex as blended this frame, instead of its mesh's.
struct BlendedVertex {
    int16_t pos[3];
    int16_t nrm[3];
};
static_assert(sizeof(BlendedVertex) == 12);

// A thing in the scene as this view draws it.
struct SceneObject {
    float proj[8];           // type, then the 6 terms (GXGetProjectionv)
    float lightDir[3][4];    // toward the light (NativeObject says in which space)
    float lightColor[3][4];
    float ambient[4], material[4];
    uint32_t numLights;
    uint32_t transform;      // its first bone's matrix (a prop has one)
    uint32_t pad[2];
};
static_assert(sizeof(SceneObject) == 176);

// A piece of one, drawn as one instance: `instance_id` is its record's number.
struct SceneRecord {
    uint32_t object;
    uint32_t material;   // its row in the low half, kRecord* above
    uint32_t blended;    // added to a vertex's number: its BlendedVertex
    uint32_t around;     // what's around it, that it mirrors (rays.h MirrorAround), or 0
};
static_assert(sizeof(SceneRecord) == 16);
enum : uint32_t {
    kRecordVertexColors = 1u << 16,  // unlit: the vertices' colors, not the material's
    kRecordBlended = 1u << 17,       // positions and normals from the blended vertices
};

struct ObjectUniforms {
    float fog[4], fogColor[4];
    uint32_t numPoints, inHand, pad[2];  // (inHand: it's the weapon's)
    float points[16][2][4];  // the scene's point lights: eye-space position and radius; color
    float view[3][4];        // from the world to the eye
};

// Buffers.
enum : uint32_t {
    kObjectPositions,
    kObjectVertices,
    kObjectUniforms,
    kObjectRecords,
    kObjectMaterials,
    kObjectObjects,
    kObjectTransforms,
    kObjectBlended,
};

// A particle system as this view draws it (NativeEmitter says what the terms
// are). Its draw's instance number is its place in the buffer.
struct SceneEmitter {
    float place[3][4];
    float right[4], up[4], forward[4];
    float pos[4], posRange[4], vel[4], velRange[4], accel[4], emitterVel[4], emitterAccel[4];
    float start[4], startRange[4], end[4], endRange[4];
    float size[4];  // width and its range, height and its range
    float growth, angle, angleRange;
    uint32_t turning, rate, emission;  // (the first of its emissions)
    uint32_t material, kind;  // (an EffectKind)
    float look[4], tint[4];   // (effect_looks.h) size, light, cover, ground; tint, burst
    float height[4];          // how far a place in its space is above the ground: times this, and the last added
    float more[4];            // own, spray, how many of its own thickness one is; over (0 without HDR)
};
static_assert(sizeof(SceneEmitter) == 384);

struct ParticleUniforms {
    float proj[8];
    float fog[4], fogColor[4];
    float light[4];  // on smoke, 1 being a clear day's
    float dim[4];    // the disc's own colors at another time of day: by night, as the level's (tint.h)
    uint32_t divisor;  // the picture's pixels along a side of the buffer's, into that
    uint32_t haze;     // it's the one for thick haze, too small for its fine folds
    uint32_t pad[2];
};

// Buffers.
enum : uint32_t {
    kParticleEmitters,
    kParticleEmissions,  // NativeEmission
    kParticleUniforms,
    kParticleMaterials,
};

// Flat things (flat.mm), whose vertices are NativeCorners.
struct FlatUniforms {
    float view[3][4];
    float proj[8];
    float fog[4], fogColor[4];
    uint32_t tint;   // the sky's, as the level's
    float over;      // with HDR, how many times white what's bright is (or 0)
    uint32_t pad[2];
};

// Buffers.
enum : uint32_t {
    kFlatVertices,
    kFlatUniforms,
    kFlatMaterials,
    kSkyShine,
};

// What shines in the sky the GPU drew (sky.h).
struct SkyShine {
    float sun[4];    // the way to it, and its disk's radius (as an angle; 0: none)
    float over;      // with HDR, how many times white that is (or 0)
    uint32_t moon;   // it's the moon
    uint32_t pad[2];
};
static_assert(sizeof(SkyShine) == 32);

// Textures: a movie's planes (movie.mm).
enum : uint32_t {
    kMovieY,
    kMovieU,  // what a texel adds to the green and the blue
    kMovieV,  // to the red and the green
};

// The motion (outputs.h): a thing that moved, drawn as one instance for each of
// its pieces. `now` and `last`: its first bone's matrix in this frame's
// transforms and the last's; the same of a face's blended vertices, added to a
// vertex's number.
enum : uint32_t {
    kMotionOwn,     // by its own places, now and in the last frame
    kMotionCamera,  // it stood still, or is new: by the camera's
    kMotionNone,    // it goes with the camera
};
struct MotionThing {
    float proj[8], lastProj[8];
    uint32_t now, last;
    uint32_t blended, lastBlended;  // ~0: none
    uint32_t view, id, how, pad;
};
static_assert(sizeof(MotionThing) == 96);

// Buffers.
enum : uint32_t {
    kMotionPositions,
    kMotionVertices,
    kMotionThings,
    kMotionViews,
    kMotionNow,
    kMotionLast,
    kMotionBlended,
    kMotionLastBlended,
};

// Which lights reach the weapon in hand (rays.h), and what's seen: a texture.
constexpr uint32_t kObjectHand = 10, kSurfaceSeen = 0;
// What shines mirrors (rays.h MirroredInShine): two textures, from
constexpr uint32_t kSurfaceMirrored = 1;
// And what's around what's small (rays.h MirroredAround).
constexpr uint32_t kSurfaceAround = 3;

// Function constants.
enum : uint32_t {
    kConstantBlended,
    kConstantCoverage,
    kConstantLit,
    kConstantBicubic,
    kConstantFog,
    kConstantCorrected,
    kConstantSkinned,
    kConstantIds,
    kConstantRays,
    kConstantShine,
    kConstantAround,
    kConstantHdr,
    kConstant1999,
};

}  // namespace frontline::render
