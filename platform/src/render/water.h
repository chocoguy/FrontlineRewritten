// The sea and rivers, drawn by the GPU (ROADMAP GR10): one surface instead of
// the disc's sheets of still, tiled texture and its looped surf.
//
// A stage's settings (water_file.h) say which of the disc's materials are its
// water, and at what height. The level's triangles that lie flat there are left
// out (world.mm), as are the surf's meshes (game/render/StaticMesh.cpp), and a
// map of the water is made from the level (water_map.h). A frame draws a grid
// around the camera at the water's height, cut to that map and moved by the
// waves (water_waves.h). It reflects the sky the GPU drew (sky.h), or without
// one the fog's color.
//
// Without settings, with the Water setting on Original, or if there's none of
// that water in the level, the disc's is drawn.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "water_map.h"
#include "water_waves.h"

namespace frontline::render {

// One of the disc's materials: its number, in the compartment that has it. As
// the game names them (frontline/scene.h NATIVE_WATER_MATERIAL).
using WaterMaterial = uint32_t;

// A stage's water. Colors are as they're shown; z is up; lengths in the level's units.
struct Water {
    float level = 0.0f;      // its height at rest
    std::vector<float> also;  // other heights some of it stands at: another canal, a pool
    float tolerance = 0.1f;  // how far from one of them the disc's may lie
    float reach = 6.0f;      // how far it goes on under the shore, past the disc's edge
    float slope = 0.08f;     // how fast it deepens from the shore, where the disc has no bed
    Sea sea;
    float shallow[3] = {0.2f, 0.27f, 0.29f}, deep[3] = {0.16f, 0.22f, 0.24f};
    float crest[3] = {0.16f, 0.24f, 0.24f};  // the light that comes through the waves
    float reflect = 1.0f;                    // how bright the sky is in it
    float around = 1.5f;                     // and what stands around it (with ray tracing)
    float mirrored = 0.0f;                   // over 0: the disc hangs lights under it, to look mirrored; they're to show
    float whitecaps = 0.6f;                  // 0 none; about 1 a storm
    float foam[3] = {0.7f, 0.74f, 0.75f};    // its color
    float murk = 1.2f;                       // how much of what's under it a unit of it hides
    float surf = 0.0f;                       // the breakers' height; 0 for none
    float surfLength = 11.0f;                // from one to the next
    float wash = 0.3f;                       // how high they run up the shore
    std::vector<WaterMaterial> materials;
    std::vector<std::string> hide;  // meshes to leave out, by their files' names without the ending
    std::vector<std::string> calm;  // boats: dry inside, and the waves lower by them
    std::vector<WaterBox> area;     // where only such meshes were
};

// The stage's water from now on (null: the disc's), the game thread's.
void SetWater(const Water* water, const char* stage);

// Whether the disc's is left out: there are settings, and the level has some.
bool WaterOn();

// For the editor, on the display thread. Has the game show another water (null:
// the disc's) from its next frame on; the map is made again only if where the
// water is has changed (SamePlace).
void PreviewWater(const Water* water, const char* stage);
bool SamePlace(const Water& a, const Water& b);
// How often SetWater was called, to tell when the game has set its own again.
uint32_t WatersSet();
// How many of the disc's triangles the water replaces: 0 if there are none at its
// height, -1 before they've been looked for.
int WaterReplaces();
// Shows the disc's, for comparing.
void SetWaterHidden(bool hidden);
bool WaterHidden();

// Between two frames, the game thread's: takes what the editor asked for.
void TakeWaterPreview();

// For world.mm, as it puts the level's meshes together: the settings (null:
// none), and the level's triangles in return, to make the map of. False if
// there's no water in it.
const Water* WaterSettings();
bool MakeWater(const std::vector<WaterTriangle>& level, const std::vector<WaterTriangle>& water);

// The settings changed: the level's triangles are gone through again (world.mm).
void WaterChanged();

// Rebooting.
void ResetWater();

// The shaders, compiled with the scene's (scene_gpu.mm).
extern const char kWaterShaderSource[];

// What they read, laid out as they declare it.
struct WaterUniforms {
    float view[3][4];
    float proj[8];
    float fog[4], fogColor[4];
    float map[4];     // its corner, and one over its size
    float eye[4];     // the camera; the water's level
    float shallow[4], deep[4];
    float crest[4];   // and how much sky it reflects
    float foam[4];    // and how much there is
    float side[4];    // the waves' squares'; the highest waves
    float wind[4];    // the way it blows; the time; whether there's a sky
    float surf[4];    // the breakers' height and length, how many have come in, how high they run up
    float extra[4];   // how much it hides; how bright what stands around it is in it
    uint32_t tint, skyTint;  // as the level's and the sky's
    uint32_t boats, pad;
    float boat[16][2][4];  // its middle, and which way it lies; half its width and length, its speed
};
static_assert(sizeof(WaterUniforms) == 800);
// A ring of the grid: its middle, its cells' size, and how many from it to the edge.
struct WaterRing {
    float middle[2], cell, span;
};

}  // namespace frontline::render
