// What the game draws with: each frame described as a scene, which the
// renderer (platform/src/render/) draws. The design is
// docs/architecture/0006-renderer.md.
#ifndef _NATIVE_SCENE_H_
#define _NATIVE_SCENE_H_

#ifdef __cplusplus
extern "C" {
#endif

// The parts of a frame, for how each is drawn and what each costs.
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
    NATIVE_PART_FLASH,       // 2D drawn before the weapon in hand (its muzzle flash)
    NATIVE_PART_2D,          // the HUD, text, fades and menus
    NATIVE_PART_MOVIES,
    NATIVE_PART_WATER,
    NATIVE_PART_COUNT,
};

// A texture as the disc has it: its texels in memory, in one of the console's
// formats, and a palette for the indexed ones. Set up by NativeTextureInit.
enum {
    NATIVE_TEXTURE_RGB565 = 4,
    NATIVE_TEXTURE_RGBA8 = 6,
    NATIVE_TEXTURE_C4 = 8,  // indexed, by 4 bits or 8
    NATIVE_TEXTURE_C8 = 9,
    NATIVE_TEXTURE_CMPR = 14,
};
enum { NATIVE_PALETTE_IA8, NATIVE_PALETTE_RGB565, NATIVE_PALETTE_RGB5A3 };
typedef struct {
    unsigned texels, palette;  // 32-bit addresses (0: none)
    // When its texels were said to be there to stay (NativeTextureMade), as a
    // count of such calls; 0: they may change at any time.
    unsigned made;
    unsigned short width, height, paletteCount;
    unsigned char format, paletteFormat;
    unsigned char repeatS, repeatT;  // else clamped
    unsigned char levels;            // smaller ones after the first, in memory
    unsigned char mask;              // NativeTextureMask
} NativeTexture;
void NativeTextureInit(NativeTexture* texture, const void* texels, int width, int height, int format, int repeatS,
                       int repeatT);
// `count`: how many entries it has (the palette record's width).
void NativeTexturePalette(NativeTexture* texture, const void* entries, int format, int count);
// `levels` smaller ones follow the first (no more than its size has).
void NativeTextureLevels(NativeTexture* texture, int levels);
// It's only a mask to project: clamped, and where it's drawn smaller than it
// is, the nearest texel of the first level.
void NativeTextureMask(NativeTexture* texture);
// `texture` was just made, and its texels and palette won't change until
// another is made over the same memory. The renderer then reads them once, at
// its first draw, instead of checking them every frame.
// FRONTLINE_TEXCHECK=1 finds textures that change all the same.
void NativeTextureMade(NativeTexture* texture);
// How much of a texture that stays (NativeTextureMade) there is to see, across and
// down, in its middle: less than all of it for one of our own pictures
// (content/hud), which are fitted into the texture they stand for. 1 for others.
void NativePictureSeen(const NativeTexture* texture, float* across, float* down);
// Writes the 64 bytes of a 4 x 4 RGBA8 texture that's drawn as the picture `name` of
// content/hud/overrides.json ("RifleShell"), for screens without the disc's own. 0 if
// there's no such picture.
int NativePictureNamed(const char* name, void* texels);

// The view: what everything after it is drawn through. Places and sizes are in
// the console's pixels, 640 x 448 (or wider, for widescreen).
void NativeSetViewport(float left, float top, float width, float height);
void NativeSetScissor(unsigned left, unsigned top, unsigned width, unsigned height);
void NativeSetProjection(const float projection[4][4], int orthographic);  // (a CMatrix)
// The projection now, as its seven terms, and putting it back.
void NativeGetProjection(float terms[7]);
void NativeRestoreProjection(const float terms[7]);
// The fog, by a pixel's depth as the console's: linear from `start` to `end`
// away, or thickening by the distance or its square.
enum { NATIVE_FOG_NONE = 0, NATIVE_FOG_LINEAR = 2, NATIVE_FOG_EXP = 4, NATIVE_FOG_EXP2 = 5 };
void NativeSetFog(int type, float start, float end, float nearZ, float farZ, const unsigned char color[3]);

// Another view of the scene, for the light to be worked out from: what's drawn
// between Begin and End is seen from there, and only the depth of what's solid
// is kept. The game draws it, before the frame's own view, if it's wanted.
enum {
    NATIVE_VIEW_KEY_LIGHT,  // from the level's strongest light, around the player
    // Everything solid around the player, for rays to be traced through
    // (platform/src/render/rays.h). It's never drawn: its eye space, the camera's
    // place and the world's axes, is the rays'.
    NATIVE_VIEW_RAYS,
};
int NativeViewWanted(int which);
// (3 rows of 4 into its eye space; and a CMatrix, orthographic.)
void NativeViewBegin(int which, const float view[3][4], const float projection[4][4]);
void NativeViewEnd(void);

// The frame. Its size in the console's pixels:
void NativeSetFrameSize(unsigned width, unsigned height);
// The picture is finished: it goes to the display as the frame buffer
// `address` (vi.h), and the next one starts from it, or cleared to `clearColor`
// (RGB) if it isn't NULL. The depth is always cleared.
void NativeShowFrame(void* address, const unsigned char* clearColor);
// Hands what's drawn so far to the GPU, and waits for the frame before.
void NativeFrameDone(void);

// The level. A compartment's strips become one mesh as it loads, known by
// `owner`; each strip gets a number, written to `chunks`, that it's drawn by.
typedef struct {
    // For each of its `count` vertices, the indices of its position, normal,
    // color and coordinate, big-endian (NULL: there's nothing to draw).
    const void* indices;
    int count;
    int wide;       // 16-bit indices, not 8-bit
    int triangles;  // (a prop's) three vertices each, not a strip
    const void *positions, *normals, *colors, *texCoords;
    unsigned material;  // (the level's) NATIVE_WATER_MATERIAL
    // (The level's, for the rays) what it's drawn with, as NativeWorldMaterial
    // and NativeWorldBegin have it.
    const NativeTexture* texture;
    int cull, blended;
} NativeStrip;
// Which of the level's materials a strip has, to tell the water's by:
// `compartment` -1 for the shared one's.
#define NATIVE_WATER_MATERIAL(compartment, alpha, number) \
    ((unsigned)((compartment) + 1) << 20 | (unsigned)((alpha) != 0) << 16 | (unsigned)(number))
void NativeWorldLoad(const void* owner, const NativeStrip* strips, int count, unsigned* chunks);
void NativeWorldFree(const void* owner);
// For the rays' view, which doesn't draw the level: the compartment loaded as
// `owner` shows; and what a chunk that swaps textures is drawn with now.
void NativeRaysShown(const void* owner);
void NativeRaysChunk(unsigned chunk, const NativeTexture* texture, int cull, int blended);
// A light on the level, in eye space. Its brightness falls off by the angle
// from `dir` and by the distance: each is a polynomial's three terms.
typedef struct {
    unsigned char color[4];
    float pos[3], dir[3], angle[3], distance[3];
} NativeLight;
// With ray tracing a light on the level ends at this many times its radius. (Without, it
// goes on as far as the chunks do that are within its radius.)
#define NATIVE_LIGHT_REACH 1.5f
enum { NATIVE_MAX_WALL_LIGHTS = 8 };
// Drawing it: Begin, then the chunks in order, each with the material and
// lights set last (at most NATIVE_MAX_WALL_LIGHTS), and End draws them. `cull`: whether only
// their front shows.
void NativeWorldBegin(const float view[3][4], int blended);
void NativeWorldMaterial(const NativeTexture* texture, int cull);  // NULL: untextured
void NativeWorldLights(const NativeLight* const* lights, int count);
void NativeWorldChunk(unsigned chunk);
void NativeWorldEnd(void);

// The blob shadows: the level's chunks drawn again over themselves, darkened by
// `blob`, a soft disk projected onto them (game/render/BlobShadows.cpp). Begin,
// then each shadow with the chunks it reaches, and End draws them. So are the marks of shells
// (game/render/ScorchMarks.cpp), which need no `blob` (it can be NULL).
typedef struct {
    // A place in the world, times these, is a place in the blob: across it, and
    // down the shadow's slab, 0 to 1.
    float across[2][4], down[4];
    float fade;  // 0 to 1
    float scorch;  // 0: the blob. Otherwise a burst shell's mark, not its picture, each number another
} NativeShadow;
void NativeShadowsBegin(const float view[3][4], const NativeTexture* blob);
void NativeShadowAdd(const NativeShadow* shadow);
// The texture's alpha says where the chunk is solid (NULL: all of it).
void NativeShadowChunk(unsigned chunk, const NativeTexture* texture, int cull);
void NativeShadowsEnd(void);

// What has a place of its own in the level: props, characters, the weapon in
// hand. A piece of one (a prop's chunk, a character's part) becomes a mesh as
// its file loads, drawn by the number returned (0: there's nothing to draw).
// It's kept until another is made from the same data.
unsigned NativePropLoad(const NativeStrip* piece);
typedef struct {
    const void* list;            // as in the file: strips and triangles of matrix slots and 16-bit indices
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
    const float (*projection)[4];  // its own (a CMatrix), or NULL: the view's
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
// the material set last, and End draws them.
void NativeObjectsBegin(int part, const float view[3][4], int blended);
int NativeObjectAdd(const NativeObject* object);  // the number to draw it by, until End
// `vertexColors`: unlit, in the colors its vertices have.
void NativeObjectMaterial(const NativeTexture* texture, int cull, int vertexColors);
void NativeObjectPiece(unsigned mesh, int object);
void NativeObjectsEnd(void);

// Corrected lighting (NativeCorrectedLighting): the scene's dynamic point
// lights this frame, in eye space, which light characters and props per pixel
// instead of the strongest one being folded into a directional slot. Colors
// 0..1; up to NATIVE_MAX_POINT_LIGHTS.
enum { NATIVE_MAX_POINT_LIGHTS = 16 };
typedef struct {
    float pos[3];
    float radius;
    float color[3];
    float size;  // what's nearer to its middle doesn't shade it (with ray tracing)
    int flash;   // a shot's or a blast's: with HDR what it lights up can be brighter than white
} NativePointLight;
// `view`: the camera they'll be drawn through, with the projection and viewport set.
void NativeSceneLights(const float view[3][4], const NativePointLight* lights, int count);

// The solid scene is drawn, and what's see-through comes next: where ambient
// occlusion goes over it.
void NativeSolidDone(void);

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
    const NativeTexture* texture;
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
    unsigned effect;  // which of the disc's it is (platform/src/render/effect_looks.h)
    float floor;      // the ground's height under it, or NATIVE_NO_FLOOR
} NativeEmitter;
#define NATIVE_NO_FLOOR -1e9f
int NativeEffectNeedsFloor(unsigned effect);  // whether that's used
// An effect's id by its name on the disc ("GrenadeSmoke").
unsigned NativeEffectId(const char* name);
// One of the effects the stage has, for the tools that show their names.
void NativeEffectNamed(const char* name);
// Shows the disc's effects and flashes from the next frame on, to compare
// (developer only).
void NativeEffectsHide(int hide);
// Drawing them: Begin, then the systems far to near, and End.
void NativeEmittersBegin(const float view[3][4]);
void NativeEmitterAdd(const NativeEmitter* emitter);
// The light where the player is, for the smoke that's ours, until it's called
// again: what falls on a thing from all round. (The disc's is as bright anywhere.)
void NativeSmokeLight(const float light[3]);
void NativeEmittersEnd(void);

// What's flat and made anew each frame: the sky's faces, bullet holes, tracers,
// and everything on the screen (images, text, fades). How a part is blended and
// tested against the depth, the renderer knows.
typedef struct {
    float pos[3];
    unsigned char color[4];  // RGBA
    float st[2];
    unsigned material;  // (the renderer's)
} NativeCorner;
// Drawing them: Begin, then in the order they go on the screen each shape with
// the material set last, and End draws them.
void NativeFlatBegin(int part, const float view[3][4]);
enum {
    NATIVE_BRIGHT_ONCE,    // the texture times the color
    NATIVE_BRIGHT_TWICE,   // and all of it doubled: text
    NATIVE_BRIGHT_TRACER,  // the color doubled, and the alpha times four
};
void NativeFlatMaterial(const NativeTexture* texture, int bright);  // NULL: no texture
// The corners of the next shape, to be filled in at once: a polygon's in turn
// around it, or three for each of its `triangles`.
NativeCorner* NativeFlatShape(int corners, int triangles);
static inline void NativeCornerSet(NativeCorner* c, float x, float y, float z, unsigned rgba, float s, float t) {
    c->pos[0] = x, c->pos[1] = y, c->pos[2] = z;
    c->color[0] = (unsigned char)(rgba >> 24), c->color[1] = (unsigned char)(rgba >> 16);
    c->color[2] = (unsigned char)(rgba >> 8), c->color[3] = (unsigned char)rgba;
    c->st[0] = s, c->st[1] = t;
}
void NativeFlatEnd(void);
// What's flat between these two is on the screen, over everything: it's
// collected and drawn at the end, as few draws as it can be.
void NativeScreenBegin(void);
void NativeScreenEnd(void);

// The player's muzzle flash, drawn by the GPU (platform/src/render/flashes.h):
// whether this gun's is, by its weapon type, or the disc's picture is to be. It
// goes on the screen, under the weapon in hand.
typedef struct {
    int gun;
    float x, y, halfWidth, halfHeight;  // as large as the disc's
    float age;                          // frames since the shot
    float shot;                         // the shot's own number, 0 to 1
} NativeFlash;
int NativeFlashOurs(int gun);
float NativeFlashAhead(int gun);  // how far before the muzzle it is, in meters
void NativeFlashDraw(const NativeFlash* flash, const float view[3][4]);
// Everyone else's, and a mounted gun's: at its muzzle in the scene, among the
// particles of the view being drawn, which it's drawn with (NativeEmittersEnd).
typedef struct {
    int gun;
    float muzzle[3], barrel[3];  // where it is, and which way it points
    float age, shot;             // as above
} NativeShot;
void NativeShotAdd(const NativeShot* shot);
int NativeShotsWaiting(void);  // whether there are any, so the particles are to be drawn

// The sky the GPU draws instead of the disc's (platform/src/render/sky.h). The
// game hands over the disc's faces as it makes its sky box, in its order (NULL as
// that goes); the stage's settings after it start the drawing.
void NativeSkyFaces(const NativeTexture* const faces[6]);
// Whether the stage has one, waiting for it if it isn't finished. If not, the
// game draws its own.
int NativeSkyReady(void);
void NativeSkyDraw(const float view[3][4]);

// The water the GPU draws instead of the disc's (platform/src/render/water.h).
// The level's own is left out of NativeWorld* by itself. Whether the
// compartment loaded as `owner` had some, so that it's to be drawn:
int NativeWaterIn(const void* owner);
void NativeWaterDraw(const float view[3][4]);
// The meshes of the disc's surf: a number for the mesh from `file`, and whether
// that's to be left out.
unsigned NativeWaterMesh(const char* file);
int NativeWaterHides(unsigned mesh);
// A mesh that's drawn, at `world` (a CMatrix) with this box in its own space:
// three axes, their fourths half its size that way, and its middle. The waves
// are kept out of it if it's one of the stage's boats.
void NativeWaterBoat(unsigned mesh, const float world[4][4], const float box[4][4]);
// The game's time went on, in seconds, and the waves with it.
void NativeWaterTick(float seconds);
// Shows the disc's from the next frame on, to compare (developer only).
void NativeWaterHide(int hide);
// The same for ray tracing: nothing is traced; with NATIVE_RAYS_SHINE, glass and metal don't
// shine, and the rest is.
enum { NATIVE_RAYS_ALL = 1, NATIVE_RAYS_SHINE = 2 };
void NativeRaysHide(int what);

// A movie's picture: a plane of 8-bit brightnesses, and two of half its size
// each way for the blue and the red.
typedef struct {
    const unsigned char *y, *u, *v;
    int width, height;
    float x0, y0, x1, y1;  // where it goes
} NativeMovie;
// Draws it at once. `fresh`: the planes aren't the last one's.
void NativeMovieDraw(const NativeMovie* movie, const float view[3][4], int fresh);

// The frame on the screen, for tools: 1 and its pixels (RGBA8, top row first),
// or 0 if there's none yet. Without `rgba`, only its size.
int NativeReadFrame(unsigned char* rgba, int* width, int* height);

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
