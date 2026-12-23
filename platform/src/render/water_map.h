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
        float depth;   // of the bed below the level (negative: the land above it), within kDeepest
        float shore;   // how far the land is (negative, on land: how far the water)
        float unused;
    };
    std::vector<Cell> cells;
    const Cell& At(float px, float py) const;  // the nearest
};

constexpr float kDeepest = 20.0f;

// Whether a triangle lies flat at the water's height.
bool FlatAt(const float a[3], const float b[3], const float c[3], float level, float tolerance);

// `water`: the triangles it replaces; `level`: all the others; `area`: where else
// there's water. False if there's none.
bool MakeWaterMap(const std::vector<WaterTriangle>& level, const std::vector<WaterTriangle>& water,
                  const std::vector<WaterBox>& area, const WaterMapSettings& settings, WaterMap* map);

}  // namespace frontline::render
