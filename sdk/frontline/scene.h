// The game's side of the scene renderer (platform/src/render/, ROADMAP E2):
// the frame described as a scene, instead of GX calls. It replaces the GX
// path part by part; until a part is built, its render bin draws as before.
// The plan and its state: docs/port/renderer-plan.md.
#ifndef _NATIVE_SCENE_H_
#define _NATIVE_SCENE_H_

#ifdef __cplusplus
extern "C" {
#endif

// The parts of a frame, each moved over on its own.
enum {
    NATIVE_PART_SKY,
    NATIVE_PART_WORLD,       // the level's compartments
    NATIVE_PART_PROPS,       // static meshes
    NATIVE_PART_CHARACTERS,  // skinned meshes
    NATIVE_PART_WEAPON,      // the weapon in hand
    NATIVE_PART_SHADOWS,     // the blob shadows
    NATIVE_PART_DECALS,      // bullet holes
    NATIVE_PART_PARTICLES,
    NATIVE_PART_TRACERS,
    NATIVE_PART_FLASH,       // 2D drawn before the weapon (the muzzle flash)
    NATIVE_PART_2D,          // the HUD, text, fades and menus
    NATIVE_PART_MOVIES,
    NATIVE_PART_COUNT,
};

// Who draws `part` this frame: NATIVE_BY_SCENE, NATIVE_BY_OLD (its render
// bin, as before), or both, to be compared (FRONTLINE_RENDER=verify).
enum { NATIVE_BY_SCENE = 1, NATIVE_BY_OLD = 2 };
int NativePartBy(int part);
// While on, what the render bins draw is for the shown picture alone: the
// scene has drawn the same thing into the one it's compared with.
void NativeOldOnly(int on);

// The level. A compartment's strips become one mesh as it loads, known by
// `owner`; each strip gets a number, written to `chunks`, that it's drawn by.
typedef struct {
    const void* list;  // the strip's GX display list, set up; NULL: nothing
    const void *positions, *normals, *colors, *texCoords;
    int wide;  // 16-bit indices, not 8-bit
} NativeStrip;
void NativeWorldLoad(const void* owner, const NativeStrip* strips, int count, unsigned* chunks);
void NativeWorldFree(const void* owner);
// Drawing it: Begin, then the chunks in order, each with the material and
// lights set last (at most three GXLightObjs, in eye space), and End draws
// them. Its fog, blending and depth test are the GX state's for now. Begin
// returns 0 while the scene can't draw yet (its shaders are compiling).
int NativeWorldBegin(const float view[3][4], int blended);
void NativeWorldMaterial(const void* texObj, const void* tlutObj, unsigned cull);  // NULL: untextured, no palette
void NativeWorldLights(const void* const* lightObjs, int count);
void NativeWorldChunk(unsigned chunk);
void NativeWorldEnd(void);

// What has a place of its own in the level: props, characters, the weapon in
// hand. A piece of one (a prop's chunk, a character's part) becomes a mesh as
// its file loads, drawn by the number returned (0: there's nothing to draw).
// It's kept until another is made from a list at the same address.
unsigned NativePropLoad(const NativeStrip* piece);  // (a strip or triangles, as its list says)
typedef struct {
    const void* list;            // as in the file: GX draws of matrix slots and 16-bit indices
    unsigned size;               // bytes
    const unsigned char* bones;  // the bone in each matrix slot
    int numBones;
} NativeSkinList;
unsigned NativeSkinLoad(const NativeSkinList* lists, int count, const void* positions, const void* normals,
                        const void* texCoords);

// One of them as it's drawn this frame.
typedef struct {
    // Who it is, for as long as it's in the scene: a number no other thing has
    // had (CScene gives it to the node), and which part of it this is.
    unsigned id, slot;
    const float (*world)[4];       // its place (a CMatrix)
    const float (*projection)[4];  // its own (a CMatrix), or NULL: the one GX has
    const float (*bones)[3][4];    // relative to it; NULL: it has none (a prop)
    int numBones;
    const short (*blended)[6];  // this frame's positions and normals for the mesh's vertices, or NULL
    int numBlended;
    // Lit by up to three lights, in eye space (but under the original lighting
    // a prop's are in its own, as its normals are), over `ambient`, all times
    // `material`. With no lights, it's just `material`. RGBA.
    int numLights;
    float lightDir[3][3];
    unsigned char lightColor[3][4];
    unsigned char ambient[4], material[4];
} NativeObject;

// Drawing them: Begin, then in the order they go on the screen each piece with
// the material set last, and End draws them. The fog, blending and depth test
// are the GX state's for now. Begin returns 0 while the scene can't draw yet.
int NativeObjectsBegin(int part, const float view[3][4], int blended);
int NativeObjectAdd(const NativeObject* object);  // the number to draw it by, until End
// A NULL `texObj`: the texture and culling GX has. `vertexColors`: unlit, in
// the colors its vertices have.
void NativeObjectMaterial(const void* texObj, const void* tlutObj, unsigned cull, int vertexColors);
void NativeObjectPiece(unsigned mesh, int object);
void NativeObjectsEnd(void);

// The particles. The game keeps none: a system's are worked out each frame,
// from its seed and the time, by the GPU.
//
// Particles that came out at once. Each takes 11 random numbers from the
// original's generator, the first one the next after `seed`.
typedef struct {
    int seed;
    float t;           // how far through their lives they are, 0 to 1
    float age;         // in seconds
    float emitterAge;  // the system's when they came out
} NativeEmission;
// A system as it's drawn this frame, all in its own space. A range is what a
// random number from 0 to 1 scales.
enum { NATIVE_PARTICLES_ADD, NATIVE_PARTICLES_SUBTRACT, NATIVE_PARTICLES_BLEND };
typedef struct {
    const void *texObj, *tlutObj;  // (NULL tlutObj: no palette)
    int blend;
    const float (*world)[4];  // its place (a CMatrix)
    float right[3], up[3], forward[3];  // the camera's
    int turning;                        // whether the particles turn in the camera's plane
    int rate;                           // particles in an emission
    const NativeEmission* emissions;    // the oldest first, as they're drawn
    int numEmissions;
    float pos[3], posRange[3];  // where they come out
    float vel[3], velRange[3];
    float accel[3];
    float emitterVel[3], emitterAccel[3];
    float width, widthRange, height, heightRange;
    float growth;             // how much bigger they are when they die: 1 is twice
    float angle, angleRange;  // turned by when they die
    float start[4], startRange[4], end[4], endRange[4];  // color, 0 to 255
} NativeEmitter;
// Drawing them: Begin, then the systems far to near, and End. Between
// NativeParticles(1) and (0) (frontline/render.h). The fog and depth test are
// the GX state's for now. Begin returns 0 while the scene can't draw yet.
int NativeEmittersBegin(const float view[3][4]);
void NativeEmitterAdd(const NativeEmitter* emitter);
void NativeEmittersEnd(void);

// The GXTexObj `texObj` was just made, and its texels and palette won't change
// until another is made over the same memory. The renderer then reads them
// once, at its first draw, instead of checking them every frame. (The movies'
// textures are rewritten in place, so they never say so.)
// FRONTLINE_GX_TEXCHECK=1 finds textures that change all the same.
void NativeTextureMade(void* texObj);

// The render list links `bin` (a CRenderBin) now, or nothing (NULL).
// FRONTLINE_RENDER_TRACE=1 logs the order bins link in and the GX state each
// draws with (platform/src/gx/gx_trace.cpp).
void NativeLinkBin(const void* bin);

// What the game thread spends its time on, for FRONTLINE_PERF: from a call to
// the next, on the thread's own CPU clock. Returns what it was doing before.
enum {
    NATIVE_WORK_GAME,    // everything else
    NATIVE_WORK_SUBMIT,  // the draw half of GameLoop: culling, posing for the camera, queueing
    NATIVE_WORK_LINK,    // the render list handing what was queued to the renderer
    NATIVE_WORK_COUNT,
};
int NativeWork(int work);

#ifdef __cplusplus
}
#endif

#endif  // _NATIVE_SCENE_H_
