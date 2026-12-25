// The muzzle flashes the GPU draws instead of the disc's (ROADMAP GR11): each
// shot's own shape, from noise, over the few frames it lasts (flash_shader.cpp).
// The game says where, how old and which shot (frontline/scene.h): the player's
// is on the screen (NativeFlash), the others in the scene (NativeShot).
#pragma once

#include <vector>

#include "frontline/scene.h"

namespace frontline::render {

// A kind of gun's flash. Lengths are in halves of its width.
struct FlashLook {
    float size = 1.0f;     // all of it, times the disc's: in the player's hands
    float world = 0.25f;   // half its width in meters: in anyone else's, or a mounted gun's
    float jet = 0.8f;      // how much longer than wide that is from the side
    float frames = 2.0f;   // how long it lasts, at 60 a second; the disc's is 5, the most
    float ahead = 0.12f;   // how far before the muzzle, in meters: the gun hides what's behind it
    float vary = 0.4f;     // how much weaker some shots' are, 0 to 1
    float core = 0.3f;     // the white-hot middle
    float ball = 0.55f;    // the burning gas around it
    float tongues = 5.0f;  // how many are thrown out of that, and how far past it
    float reach = 0.55f;
    float light = 1.0f;
    float smoke = 0.3f;  // what's left as it goes, 0 to 1
    float over = 4.0f;   // with HDR, how many times white its core is
    float tint[3] = {1.0f, 1.0f, 1.0f};
    std::vector<int> guns;  // whose it is, by weapon type; none: every other gun's
};

// All of them from now on (none: the disc's flash), the game thread's.
void SetFlashLooks(std::vector<FlashLook> looks);
// Has the game use these from its next frame on (the editor's, any thread).
void PreviewFlashLooks(std::vector<FlashLook> looks);
void TakeFlashLooksPreview();  // (the game thread, as it begins the particles)

// Laid out as the shader declares it.
struct FlashUniforms {
    float view[3][4];
    float proj[8];
    float at[4], shot[4], shape[4], look[4], tint[4];
};
static_assert(sizeof(FlashUniforms) == 160);

// One in the scene (NativeShot), as the shader declares it.
struct ShotUniforms {
    float proj[8];
    float at[4];     // its middle, as the camera sees it, and half its width
    float along[4];  // the barrel's way across the screen, how much it's seen from the side, and jet
    float shot[4], shape[4], look[4], tint[4];
    float fog[4], fogColor[4];
};
static_assert(sizeof(ShotUniforms) == 160);

// Works out how one is drawn. False if it's over, or behind the camera.
bool PlaceShot(const FlashLook& look, const NativeShot& shot, const float view[3][4], ShotUniforms* to);

// Those given for the view being drawn (NativeShotAdd), placed, far to near; none are left.
void TakeShots(const float view[3][4], std::vector<ShotUniforms>& to);

// The shaders, compiled after the scene's.
extern const char kNoiseShaderSource[], kFlashShaderSource[];  // (the noise first)

}  // namespace frontline::render
