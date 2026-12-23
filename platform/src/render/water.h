// The sea and rivers, drawn by the GPU (ROADMAP GR10): one surface instead of
// the disc's sheets of still, tiled texture and its looped surf.
//
// A stage's settings (water_file.h) say which of the disc's materials are its
// water, and at what height. The level's triangles that lie flat there are left
// out (world.mm), as are the surf's meshes (game/render/StaticMesh.cpp), and a
// map of the water is made from the level (water_map.h). A frame draws a grid
// around the camera at the water's height, cut to that map.
//
// Without settings, with the Water setting on Original, or if there's none of
// that water in the level, the disc's is drawn.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "water_map.h"

namespace frontline::render {

// One of the disc's materials: its number, in the compartment that has it. As
// the game names them (frontline/scene.h NATIVE_WATER_MATERIAL).
using WaterMaterial = uint32_t;

// A stage's water. Colors are as they're shown; z is up; lengths in the level's units.
struct Water {
    float level = 0.0f;      // its height at rest
    float tolerance = 0.1f;  // how far from it the disc's may lie
    float reach = 6.0f;      // how far it goes on under the shore, past the disc's edge
    float slope = 0.08f;     // how fast it deepens from the shore, where the disc has no bed
    float shallow[3] = {0.2f, 0.27f, 0.29f}, deep[3] = {0.16f, 0.22f, 0.24f};
    std::vector<WaterMaterial> materials;
    std::vector<std::string> hide;  // meshes to leave out, by their files' names without the ending
    std::vector<WaterBox> area;     // where only such meshes were
};

// The stage's water from now on (null: the disc's), the game thread's.
void SetWater(const Water* water, const char* stage);

// Whether the disc's is left out: there are settings, and the level has some.
bool WaterOn();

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
    uint32_t tint;    // as the level's
    uint32_t pad[3];
};
static_assert(sizeof(WaterUniforms) == 192);
// A ring of the grid: its middle, its cells' size, and how many from it to the edge.
struct WaterRing {
    float middle[2], cell, span;
};

}  // namespace frontline::render
