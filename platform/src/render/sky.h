// The sky, drawn by the GPU (ROADMAP GR9): clouds marched through in three
// dimensions, the sun or the moon, and stars (sky_shader.cpp). It stands still,
// so it's drawn once, into a cube, while the stage loads; a frame only looks it
// up. The horizon and what's below it are the disc's.
//
// The game hands over the disc's six faces as it makes its sky box
// (frontline/scene.h NativeSkyFaces), then the stage's settings come
// (sky_file.h) and the drawing starts, on a thread and a GPU queue of its own.
// Without settings, or if anything fails, the game draws the disc's.
//
// FRONTLINE_SKY_DUMP=<folder>: each sky drawn, unrolled, as <stage>_new.ppm, and
// the disc's as <stage>_original.ppm (tools/sky_survey.py).
#pragma once

#ifdef __OBJC__
#import <Metal/Metal.h>
#endif

#include <cstdint>

namespace frontline::render {

// A stage's sky. Colors are in linear light; z is up; distances in km.
struct Sky {
    float sun[3] = {0.3f, 0.3f, 0.9f};  // the way to it, or to the moon
    float sunColor[3] = {6, 6, 5.5f};
    float glow = 0.3f;  // the air around it
    float disk = 0.5f;  // its radius, in degrees (the real ones are 0.27); 0 for none
    float moon = 0.0f;  // over 0, the disk is the moon's, this bright
    float zenith[3] = {0.03f, 0.1f, 0.27f}, horizon[3] = {0.24f, 0.34f, 0.46f};  // behind the clouds
    // What lights the clouds besides the sun, from above and from below.
    float ambientTop[3] = {0.26f, 0.32f, 0.41f}, ambientBottom[3] = {0.1f, 0.13f, 0.18f};
    float cover = 0.5f;    // 0 clear, 1 overcast
    float density = 40.0f;  // how much a km of cloud hides: 10 a thin sheet, 50 a solid heap
    float wear = 1.0f;      // how torn their edges are
    float base = 1.1f, top = 3.0f;  // the clouds' heights
    float scale = 4.2f;             // their size
    float haze = 30.0f;             // how far off they fade into the horizon
    float highCloud = 0.2f;         // thin streaks above them
    float stars = 0.0f;
    float exposure = 0.9f;
    // From the disc's horizon to this sky, in degrees above the horizon.
    float blend[2] = {0.3f, 3.8f};
    float seed = 0.0f;  // other clouds of the same kind
    float land[3] = {1, 1, 1};  // times the disc's horizon, for a sky at another time of day than its own
    // With HDR, how many times white the disk is (0: a sun's 4, a moon's 1.3). It isn't in
    // the cube: a frame makes it so (scene_shader.cpp SkyShone).
    float over = 0.0f;
};

// The stage's sky from now on (null: the disc's), the game thread's. The faces
// must have come.
void SetSky(const Sky* sky, const char* stage);

// The level editor's, from any thread: the same, from one of the next frames on.
// The sky before stays until the new one is drawn; if they come faster than that,
// only the last counts. `draft`: a small, quick one, for while a slider moves.
void PreviewSky(const Sky* sky, const char* stage, bool draft);
// Counts the skies set by the game: a stage's start or restart, which puts a
// preview away.
uint32_t SkiesSet();
// Shows the disc's instead for now, to compare.
void SetSkyHidden(bool hidden);
bool SkyHidden();

// Rebooting: one being drawn is given up.
void ResetSky();

#ifdef __OBJC__
// Starts compiling the shaders, in the background, as the device is made.
void CompileSky(id<MTLDevice> device);
// The stage's sky, or nil if the disc's is shown (or this one isn't drawn yet).
id<MTLTexture> SkyCube();
#endif
// The tint of the sky that's shown (tint.h): none for one the GPU drew.
uint32_t SkyTint();

// The shaders, and what they read, laid out as they declare it.
extern const char kSkyShaderSource[];

struct SkyUniforms {
    float sun[4], sunColor[4], zenith[4], horizon[4], ambientTop[4], ambientBottom[4];
    float shape[4];  // cover, density, base, top
    float misc[4];   // scale, haze, exposure, glow
    float extra[4];  // high cloud, stars, seed, the disk's radius
    float blend[4];  // the sines of its two heights, the moon's brightness, wear
    float land[4];   // rgb
};
static_assert(sizeof(SkyUniforms) == 176);
struct SkyTile {
    uint32_t face, x, y, size;  // size: the cube's
    uint32_t steps, samples, pad[2];
};

}  // namespace frontline::render
