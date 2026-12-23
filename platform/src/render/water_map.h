// A stage's water seen from above: where it is, how deep, and how far from the
// shore. Made on the CPU from the level's triangles. Plain math, checked by
// tests/scenetest.
#pragma once

#include <cstdint>
#include <vector>

namespace frontline::render {

struct WaterTriangle {
    float p[3][3];
};

struct WaterBox {
    float x0, y0, x1, y1;
};

// `level`: the main one, that depths and heights are told from.
struct WaterMapSettings {
    float level, reach, slope;
};

struct WaterMap {
    float x = 0, y = 0;  // its corner
    float cell = 0;      // a cell's size
    uint32_t width = 0, height = 0;
    // For each cell, rows of growing y:
    struct Cell {
        float inside;  // how far it is inside the water's edge (negative: outside)
        float depth;   // of the bed below the level (negative: the shore above it), within kDeepest
        float shore;   // how far the beach is (negative, on land: how far the water). Not rocks: kSmallest; nor quays: kSteep
        float over;    // how much higher than the level its water stands
    };
    std::vector<Cell> cells;
    const Cell& At(float px, float py) const;  // the nearest
};

constexpr float kDeepest = 20.0f;
constexpr float kSmallest = 1500.0f;  // land smaller than this has no shore of its own (square units): a wreck
// What rises faster than this stands in the water, which goes up to it as deep
// as kBeside: an obstacle, a wall.
constexpr float kSteep = 0.7f, kBeside = 0.3f;

// Whether a triangle lies flat at the water's height.
bool FlatAt(const float a[3], const float b[3], const float c[3], float level, float tolerance);

// The height among `level` and `also` that a triangle lies flat at, within
// `tolerance`: the nearest. False if it's at none.
bool HeightOf(const WaterTriangle& t, float level, const std::vector<float>& also, float tolerance, float* height);

// `water`: the triangles it replaces, each at the height the water is to have
// there; `level`: all the others; `area`: where else there's water, at the main
// level. False if there's none.
bool MakeWaterMap(const std::vector<WaterTriangle>& level, const std::vector<WaterTriangle>& water,
                  const std::vector<WaterBox>& area, const WaterMapSettings& settings, WaterMap* map);

}  // namespace frontline::render
