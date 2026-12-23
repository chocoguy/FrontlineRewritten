// The map of a stage's water (water_map.h).

#include "water_map.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace frontline::render {
namespace {

constexpr float kFar = 1e6f;
constexpr float kFinest = 0.25f;      // a cell's size at the least
constexpr uint32_t kMostCells = 2048;  // a side
// What's this far over the water isn't its bed or its shore, unless there's
// nothing under it: a pier, a bridge.
constexpr float kOver = 1.5f;

// Calls `at(cell, z)` for the cells whose middles are in the triangle, seen from above.
template <typename F>
void Fill(const WaterTriangle& t, const WaterMap& map, F at) {
    const float(*p)[3] = t.p;
    const float ax = p[1][0] - p[0][0], ay = p[1][1] - p[0][1], bx = p[2][0] - p[0][0], by = p[2][1] - p[0][1];
    const float twice = ax * by - ay * bx;
    if (std::fabs(twice) < 1e-8f) {
        return;  // it stands upright
    }
    const auto bounds = [&](int axis, float from, uint32_t count, int* first, int* last) {
        const float lo = std::min({p[0][axis], p[1][axis], p[2][axis]}), hi = std::max({p[0][axis], p[1][axis], p[2][axis]});
        *first = std::max((int)std::ceil((lo - from) / map.cell - 0.5f), 0);
        *last = std::min((int)std::floor((hi - from) / map.cell - 0.5f), (int)count - 1);
    };
    int x0, x1, y0, y1;
    bounds(0, map.x, map.width, &x0, &x1);
    bounds(1, map.y, map.height, &y0, &y1);
    for (int y = y0; y <= y1; y++) {
        const float dy = map.y + ((float)y + 0.5f) * map.cell - p[0][1];
        for (int x = x0; x <= x1; x++) {
            const float dx = map.x + ((float)x + 0.5f) * map.cell - p[0][0];
            const float u = (dx * by - dy * bx) / twice, v = (ax * dy - ay * dx) / twice;
            if (u >= 0.0f && v >= 0.0f && u + v <= 1.0f) {
                at((size_t)y * map.width + (size_t)x, p[0][2] + u * (p[1][2] - p[0][2]) + v * (p[2][2] - p[0][2]));
            }
        }
    }
}

// Along one row or column: the lowest of the parabolas standing on each cell
// (Felzenszwalb and Huttenlocher's distance transform).
// `from`: the cell whose it is.
void Lowest(const std::vector<float>& f, size_t n, std::vector<float>& out, std::vector<int>& from, std::vector<int>& v,
            std::vector<float>& z) {
    int k = 0;
    v[0] = 0;
    z[0] = -std::numeric_limits<float>::infinity();
    z[1] = std::numeric_limits<float>::infinity();
    for (int q = 1; q < (int)n; q++) {
        const auto meets = [&](int r) {
            return ((f[(size_t)q] + (float)q * (float)q) - (f[(size_t)r] + (float)r * (float)r)) / (2.0f * (float)(q - r));
        };
        float s = meets(v[(size_t)k]);
        while (s <= z[(size_t)k]) {
            s = meets(v[(size_t)--k]);
        }
        v[(size_t)++k] = q;
        z[(size_t)k] = s;
        z[(size_t)k + 1] = std::numeric_limits<float>::infinity();
    }
    k = 0;
    for (int q = 0; q < (int)n; q++) {
        while (z[(size_t)k + 1] < (float)q) {
            k++;
        }
        const float d = (float)(q - v[(size_t)k]);
        out[(size_t)q] = d * d + f[(size_t)v[(size_t)k]];
        from[(size_t)q] = v[(size_t)k];
    }
}

// How far each cell is from the nearest one that's in `set`, in the level's
// units, and which that is.
std::vector<float> Distance(const std::vector<uint8_t>& set, const WaterMap& map, std::vector<uint32_t>* nearest = nullptr) {
    const size_t w = map.width, h = map.height, most = std::max(w, h);
    std::vector<float> d(w * h), f(most), out(most), z(most + 1);
    std::vector<int> v(most), from(most);
    std::vector<uint32_t> row(nearest != nullptr ? w * h : 0);  // of the nearest in its column
    for (size_t i = 0; i < w * h; i++) {
        d[i] = set[i] ? 0.0f : kFar;
    }
    for (size_t x = 0; x < w; x++) {
        for (size_t y = 0; y < h; y++) {
            f[y] = d[y * w + x];
        }
        Lowest(f, h, out, from, v, z);
        for (size_t y = 0; y < h; y++) {
            d[y * w + x] = out[y];
            if (nearest != nullptr) {
                row[y * w + x] = (uint32_t)from[y];
            }
        }
    }
    for (size_t y = 0; y < h; y++) {
        std::copy_n(d.begin() + (ptrdiff_t)(y * w), w, f.begin());
        Lowest(f, w, out, from, v, z);
        if (nearest != nullptr) {
            for (size_t x = 0; x < w; x++) {
                (*nearest)[y * w + x] = row[y * w + (size_t)from[x]] * (uint32_t)w + (uint32_t)from[x];
            }
        }
        for (size_t x = 0; x < w; x++) {
            d[y * w + x] = std::sqrt(out[x]) * map.cell;
        }
    }
    return d;
}

// Takes the pieces of `set` smaller than kSmallest out of it, but for those cut
// off by the map's edge.
void DropSmall(std::vector<uint8_t>& set, const WaterMap& map) {
    const size_t w = map.width, h = map.height, least = (size_t)(kSmallest / (map.cell * map.cell));
    std::vector<uint8_t> seen(set.size());
    std::vector<size_t> piece;
    for (size_t from = 0; from < set.size(); from++) {
        if (!set[from] || seen[from]) {
            continue;
        }
        piece.assign(1, from);
        seen[from] = 1;
        bool cut = false;
        for (size_t i = 0; i < piece.size(); i++) {
            const size_t at = piece[i], x = at % w, y = at / w;
            cut |= x == 0 || y == 0 || x == w - 1 || y == h - 1;
            const size_t beside[4] = {x > 0 ? at - 1 : at, x < w - 1 ? at + 1 : at, y > 0 ? at - w : at, y < h - 1 ? at + w : at};
            for (const size_t next : beside) {
                if (set[next] && !seen[next]) {
                    seen[next] = 1;
                    piece.push_back(next);
                }
            }
        }
        if (piece.size() < least && !cut) {
            for (const size_t at : piece) {
                set[at] = 0;
            }
        }
    }
}

// How far each is inside the edge of `set`; negative outside.
std::vector<float> Inside(const std::vector<uint8_t>& set, const WaterMap& map) {
    std::vector<uint8_t> rest(set.size());
    for (size_t i = 0; i < set.size(); i++) {
        rest[i] = !set[i];
    }
    std::vector<float> in = Distance(rest, map);
    const std::vector<float> out = Distance(set, map);
    for (size_t i = 0; i < in.size(); i++) {
        // (The edge is half a cell from the last cell's middle.)
        in[i] = set[i] ? in[i] - map.cell * 0.5f : map.cell * 0.5f - out[i];
    }
    return in;
}

}  // namespace

const WaterMap::Cell& WaterMap::At(float px, float py) const {
    const int cx = std::clamp((int)std::floor((px - x) / cell), 0, (int)width - 1);
    const int cy = std::clamp((int)std::floor((py - y) / cell), 0, (int)height - 1);
    return cells[(size_t)cy * width + (size_t)cx];
}

bool FlatAt(const float a[3], const float b[3], const float c[3], float level, float tolerance) {
    return std::fabs(a[2] - level) <= tolerance && std::fabs(b[2] - level) <= tolerance &&
           std::fabs(c[2] - level) <= tolerance;
}

bool HeightOf(const WaterTriangle& t, float level, const std::vector<float>& also, float tolerance, float* height) {
    bool any = false;
    const auto look = [&](float at) {
        if (FlatAt(t.p[0], t.p[1], t.p[2], at, tolerance) &&
            (!any || std::fabs(t.p[0][2] - at) < std::fabs(t.p[0][2] - *height))) {
            *height = at;
            any = true;
        }
    };
    look(level);
    for (const float at : also) {
        look(at);
    }
    return any;
}

bool MakeWaterMap(const std::vector<WaterTriangle>& level, const std::vector<WaterTriangle>& water,
                  const std::vector<WaterBox>& area, const WaterMapSettings& settings, WaterMap* map) {
    *map = {};
    if (water.empty()) {
        return false;
    }
    float lo[2] = {kFar, kFar}, hi[2] = {-kFar, -kFar};
    for (const WaterTriangle& t : water) {
        for (const float* p : t.p) {
            for (int c = 0; c < 2; c++) {
                lo[c] = std::min(lo[c], p[c]);
                hi[c] = std::max(hi[c], p[c]);
            }
        }
    }
    for (const WaterBox& b : area) {
        lo[0] = std::min(lo[0], b.x0), lo[1] = std::min(lo[1], b.y0);
        hi[0] = std::max(hi[0], b.x1), hi[1] = std::max(hi[1], b.y1);
    }
    const float margin = std::max(settings.reach, 0.0f) + 2.0f;
    const float size[2] = {hi[0] - lo[0] + 2 * margin, hi[1] - lo[1] + 2 * margin};
    map->x = lo[0] - margin;
    map->y = lo[1] - margin;
    map->cell = std::max(kFinest, std::max(size[0], size[1]) / (float)kMostCells);
    map->width = std::min((uint32_t)std::ceil(size[0] / map->cell), kMostCells);
    map->height = std::min((uint32_t)std::ceil(size[1] / map->cell), kMostCells);
    const size_t count = (size_t)map->width * map->height;

    std::vector<uint8_t> wet(count), land(count), covered(count);
    // How high the water stands: as at the nearest of the disc's.
    std::vector<float> high(count, settings.level);
    bool flat = true;
    for (const WaterTriangle& t : water) {
        flat &= t.p[0][2] == settings.level;
        Fill(t, *map, [&](size_t i, float) {
            wet[i] = 1;
            high[i] = t.p[0][2];
        });
    }
    for (const WaterBox& b : area) {
        for (const WaterTriangle& t : {WaterTriangle{{{b.x0, b.y0, 0}, {b.x1, b.y0, 0}, {b.x1, b.y1, 0}}},
                                       WaterTriangle{{{b.x0, b.y0, 0}, {b.x1, b.y1, 0}, {b.x0, b.y1, 0}}}}) {
            Fill(t, *map, [&](size_t i, float) { wet[i] = 1; });
        }
    }
    if (!flat) {
        std::vector<uint32_t> nearest(count);
        Distance(wet, *map, &nearest);
        const std::vector<float> own = high;
        for (size_t i = 0; i < count; i++) {
            high[i] = own[nearest[i]];
        }
    }
    std::vector<float> bed(count, -kFar);
    for (const WaterTriangle& t : level) {
        Fill(t, *map, [&](size_t i, float z) {
            if (z < high[i] + kOver) {
                bed[i] = std::max(bed[i], z);
            } else {
                covered[i] = 1;
            }
        });
    }
    for (size_t i = 0; i < count; i++) {
        land[i] = bed[i] > -kFar ? bed[i] >= high[i] : covered[i] && !wet[i];
    }
    std::vector<uint8_t> coast = land;
    DropSmall(coast, *map);
    std::vector<float> shore = Inside(coast, *map);
    // The disc's water stops where its shore begins; this one goes on under it.
    const std::vector<float> disc = Inside(wet, *map);
    for (size_t i = 0; i < count; i++) {
        wet[i] = wet[i] || (land[i] && -disc[i] < settings.reach);
    }
    const std::vector<float> inside = Inside(wet, *map);
    map->cells.resize(count);
    for (size_t i = 0; i < count; i++) {
        WaterMap::Cell& c = map->cells[i];
        c.inside = std::clamp(inside[i], -kFar, kFar);
        c.shore = std::clamp(-shore[i], -kFar, kFar);
        const float depth = bed[i] > -kFar ? high[i] - bed[i]
                            : land[i]      ? -kDeepest
                                           : std::max(c.shore, 0.0f) * settings.slope;
        c.depth = std::clamp(depth, -kDeepest, kDeepest);
        c.over = high[i] - settings.level;
    }
    const size_t w = map->width;
    std::vector<float> depths(count);
    for (size_t i = 0; i < count; i++) {
        depths[i] = map->cells[i].depth;
    }
    std::vector<uint8_t> beach(count);
    for (size_t i = 0; i < count; i++) {
        WaterMap::Cell& c = map->cells[i];
        bool stands = land[i] && !coast[i];
        const size_t beside[4] = {i % w > 0 ? i - 1 : i, i % w < w - 1 ? i + 1 : i, i >= w ? i - w : i, i + w < count ? i + w : i};
        for (const size_t next : beside) {
            const bool steep = std::fabs(depths[i] - depths[next]) > kSteep * map->cell;
            stands |= steep;
            beach[i] |= coast[i] && !coast[next] && !steep;
        }
        if (stands) {
            c.depth = std::max(c.depth, kBeside);
        }
    }
    // The surf runs in to where the land rises gently, not to a quay.
    shore = Distance(beach, *map);
    for (size_t i = 0; i < count; i++) {
        if (!coast[i]) {
            map->cells[i].shore = shore[i] - map->cell * 0.5f;
        }
    }
    return true;
}

}  // namespace frontline::render
