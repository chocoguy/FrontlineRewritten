// The sea and rivers (water.h).

#include "water.h"

#import <Metal/Metal.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "frontline/scene.h"
#include "outputs.h"
#include "perf.h"
#include "rays.h"
#include "scene_gpu.h"
#include "sky.h"
#include "tint.h"
#undef BOOL

namespace frontline::render {
namespace {

bool g_set;  // the stage has settings
Water g_water;
std::string g_stage;
bool g_made;  // and water: its map
bool g_hide;  // the editor shows the disc's to compare, this frame

// What the editor asked for last, till the game thread takes it.
std::mutex g_askedLock;
struct {
    bool any, drawn;
    Water water;
    std::string stage;
} g_asked;
std::atomic<uint32_t> g_watersSet;
std::atomic<int> g_replaces;
std::atomic<bool> g_compare;
WaterMap g_map;
id<MTLTexture> g_mapTexture;

// The game's meshes by name, numbered from 1, for those to leave out.
std::vector<std::string> g_names;
std::vector<bool> g_hidden, g_calm;

double g_time;  // the game's, in seconds

// The fog there was with the camera well under water. The game changes it as the
// camera goes through the surface, but not in the same frame.
float g_fogBelow[4];
bool g_haveFogBelow;
constexpr float kThrough = 0.1f;  // this near the surface, the fog says which side it's on

// The boats drawn since the water last was, as their hulls lie in it, and those
// of the last time the game moved, for how fast they go.
constexpr uint32_t kMostBoats = 16;
struct Boat {
    float middle[2], way[2], half[2], speed;
};
std::vector<Boat> g_boats, g_boatsBefore;
float g_step;  // the last tick's length
// A landing craft's hull leans in towards the water, most at the bow.
constexpr float kHullSide = 0.25f, kHullBow = 1.0f, kHullStern = 0.3f;

// The grid: squares of cells around the camera, each twice as big as the one
// before, which leaves a hole in its middle. The hole can be off the middle by
// a cell each way, as each square moves by two of its own cells.
constexpr uint32_t kHalf = 32;  // cells from a square's middle to its edge (a multiple of 4)
constexpr float kFinestCell = 0.125f;
constexpr int kMostRings = 12;
constexpr uint32_t kTiles = 8;  // a side: what's in view is told by tiles of a square's cells
struct {
    id<MTLBuffer> indices;
    uint32_t first[5][kTiles * kTiles + 1];  // each tile's, with the hole at x + 2 * y, and without one
} g_grid;

// Where there's water, for leaving out the tiles that have none: how many of
// the map's blocks of kBlock cells, from its corner to each, have some.
constexpr uint32_t kBlock = 8;
std::vector<uint32_t> g_wetTo;
uint32_t g_blocksX, g_blocksY;
float g_lowest, g_highest;  // how it stands over the level

void MakeGrid() {
    if (g_grid.indices != nil) {
        return;
    }
    std::vector<uint32_t> indices;
    constexpr int kAcross = 2 * kHalf + 1, kHole = kHalf / 2;
    for (int kind = 0; kind < 5; kind++) {
        const int holeX = (int)kHalf - kHole + (kind & 1), holeY = (int)kHalf - kHole + (kind >> 1 & 1);
        constexpr int kSide = (kAcross - 1) / (int)kTiles;
        for (int tile = 0; tile < (int)(kTiles * kTiles); tile++) {
            g_grid.first[kind][tile] = (uint32_t)indices.size();
            const int fromX = tile % (int)kTiles * kSide, fromY = tile / (int)kTiles * kSide;
            for (int y = fromY; y < fromY + kSide; y++) {
                for (int x = fromX; x < fromX + kSide; x++) {
                    if (kind < 4 && x >= holeX && x < holeX + 2 * kHole && y >= holeY && y < holeY + 2 * kHole) {
                        continue;
                    }
                    const uint32_t v = (uint32_t)(y * kAcross + x);
                    for (uint32_t corner : {v, v + 1, v + kAcross, v + kAcross, v + 1, v + kAcross + 1}) {
                        indices.push_back(corner);
                    }
                }
            }
        }
        g_grid.first[kind][kTiles * kTiles] = (uint32_t)indices.size();
    }
    g_grid.indices = [Device() newBufferWithBytes:indices.data()
                                           length:indices.size() * 4
                                          options:MTLResourceStorageModeShared];
}

void MakeMapTexture() {
    MTLTextureDescriptor* desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float
                                                                                    width:g_map.width
                                                                                   height:g_map.height
                                                                                mipmapped:NO];
    desc.usage = MTLTextureUsageShaderRead;
    desc.storageMode = MTLStorageModeShared;
    g_mapTexture = [Device() newTextureWithDescriptor:desc];
    std::vector<__fp16> texels(g_map.cells.size() * 4);
    for (size_t i = 0; i < g_map.cells.size(); i++) {
        const WaterMap::Cell& c = g_map.cells[i];
        const float values[4] = {c.inside, c.depth, c.shore, c.over};
        for (size_t v = 0; v < 4; v++) {
            texels[i * 4 + v] = (__fp16)std::clamp(values[v], -10000.0f, 10000.0f);
        }
    }
    [g_mapTexture replaceRegion:MTLRegionMake2D(0, 0, g_map.width, g_map.height)
                    mipmapLevel:0
                      withBytes:texels.data()
                    bytesPerRow:g_map.width * 8];
}

void CountWet() {
    g_blocksX = (g_map.width + kBlock - 1) / kBlock;
    g_blocksY = (g_map.height + kBlock - 1) / kBlock;
    g_wetTo.assign((size_t)(g_blocksX + 1) * (g_blocksY + 1), 0);
    g_lowest = g_highest = 0.0f;
    std::vector<uint8_t> wet((size_t)g_blocksX * g_blocksY);
    for (uint32_t y = 0; y < g_map.height; y++) {
        for (uint32_t x = 0; x < g_map.width; x++) {
            const WaterMap::Cell& c = g_map.cells[(size_t)y * g_map.width + x];
            // (The shader reads between the cells' middles.)
            if (c.inside > -2.0f * g_map.cell) {
                wet[(size_t)(y / kBlock) * g_blocksX + x / kBlock] = 1;
                g_lowest = std::min(g_lowest, c.over);
                g_highest = std::max(g_highest, c.over);
            }
        }
    }
    const size_t across = g_blocksX + 1;
    for (size_t y = 0; y < g_blocksY; y++) {
        for (size_t x = 0; x < g_blocksX; x++) {
            g_wetTo[(y + 1) * across + x + 1] = wet[y * g_blocksX + x] + g_wetTo[y * across + x + 1] +
                                               g_wetTo[(y + 1) * across + x] - g_wetTo[y * across + x];
        }
    }
}

// Whether there's water between two corners.
bool AnyWet(const float lo[2], const float hi[2]) {
    const float size = g_map.cell * (float)kBlock;
    const auto block = [&](float v, float corner, uint32_t count) {
        return (size_t)std::clamp(std::floor((v - corner) / size), 0.0f, (float)count);
    };
    const size_t x0 = block(lo[0], g_map.x, g_blocksX), x1 = block(hi[0] + size, g_map.x, g_blocksX);
    const size_t y0 = block(lo[1], g_map.y, g_blocksY), y1 = block(hi[1] + size, g_map.y, g_blocksY);
    const size_t across = g_blocksX + 1;
    return x1 > x0 && y1 > y0 &&
           g_wetTo[y1 * across + x1] + g_wetTo[y0 * across + x0] != g_wetTo[y0 * across + x1] + g_wetTo[y1 * across + x0];
}

// Whether some of a box may be in view: not all of it past one of its sides. As
// the shader's Placed has it.
bool InView(const WaterUniforms& u, const float lo[3], const float hi[3]) {
    int past[5] = {};
    for (int corner = 0; corner < 8; corner++) {
        const float at[3] = {corner & 1 ? hi[0] : lo[0], corner & 2 ? hi[1] : lo[1], corner & 4 ? hi[2] : lo[2]};
        float eye[3];
        for (int r = 0; r < 3; r++) {
            eye[r] = u.view[r][0] * at[0] + u.view[r][1] * at[1] + u.view[r][2] * at[2] + u.view[r][3];
        }
        const bool flat = u.proj[0] != 0.0f;
        const float w = flat ? 1.0f : -eye[2];
        const float x = u.proj[1] * eye[0] + u.proj[2] * (flat ? 1.0f : eye[2]);
        const float y = u.proj[3] * eye[1] + u.proj[4] * (flat ? 1.0f : eye[2]);
        past[0] += x < -w;
        past[1] += x > w;
        past[2] += y < -w;
        past[3] += y > w;
        past[4] += w <= 0.0f;
    }
    return std::find(past, past + 5, 8) == past + 5;
}

void Look(size_t name) {
    const auto in = [&](const std::vector<std::string>& names) {
        return g_set && std::find(names.begin(), names.end(), g_names[name]) != names.end();
    };
    g_hidden[name] = in(g_water.hide);
    g_calm[name] = in(g_water.calm);
}

// The rings around `eye`, from the inside out: the hole each has, and itself.
struct Ring {
    WaterRing ring;
    int kind;
};
int Rings(const float eye[2], Ring* rings) {
    float farthest = 0.0f;
    for (int corner = 0; corner < 4; corner++) {
        const float x = g_map.x + (corner & 1 ? (float)g_map.width * g_map.cell : 0.0f) - eye[0];
        const float y = g_map.y + (corner & 2 ? (float)g_map.height * g_map.cell : 0.0f) - eye[1];
        farthest = std::max({farthest, std::fabs(x), std::fabs(y)});
    }
    float cell = kFinestCell;
    int count = 0;
    while (count < kMostRings) {
        WaterRing r = {{0, 0}, cell, (float)kHalf};
        int hole = 0;
        for (int c = 0; c < 2; c++) {
            r.middle[c] = std::floor(eye[c] / (2.0f * cell)) * 2.0f * cell;
            if (count > 0 && rings[count - 1].ring.middle[c] > r.middle[c] + 0.5f * cell) {
                hole |= 1 << c;
            }
        }
        rings[count] = {r, count == 0 ? 4 : hole};
        count++;
        if (cell * (float)(kHalf - 2) >= farthest) {
            break;
        }
        cell *= 2.0f;
    }
    return count;
}

// Draws it through a pass, whose pipeline and depth test are set.
void DrawGrid(id<MTLRenderCommandEncoder> e, const WaterUniforms& u) {
    // (As the camera comes up through it, the water is nearer than the near plane.)
    [e setDepthClipMode:MTLDepthClipModeClamp];
    // (Seen from above, the waves' far sides are hidden, and not worth shading.)
    [e setFrontFacingWinding:MTLWindingCounterClockwise];
    [e setCullMode:u.eye[2] > u.eye[3] ? MTLCullModeBack : MTLCullModeNone];
    [e setVertexBytes:&u length:sizeof(u) atIndex:0];
    [e setFragmentBytes:&u length:sizeof(u) atIndex:0];
    [e setVertexTexture:g_mapTexture atIndex:0];
    [e setVertexTexture:WavesMoved() atIndex:1];
    [e setFragmentTexture:g_mapTexture atIndex:0];
    [e setFragmentTexture:WavesMoved() atIndex:1];
    [e setFragmentTexture:WavesSlope() atIndex:2];
    [e setFragmentTexture:FoamPattern() atIndex:3];
    Ring rings[kMostRings];
    const int count = Rings(u.eye, rings);
    // (The highest waves are about twice the highest third's.)
    const float most = 2.0f * g_water.sea.height * std::max(g_water.sea.chop, 1.0f) + 2.0f * (g_water.surf + g_water.wash) + 0.2f;
    for (int i = 0; i < count; i++) {
        const WaterRing& ring = rings[i].ring;
        const uint32_t* const first = g_grid.first[rings[i].kind];
        [e setVertexBytes:&ring length:sizeof(WaterRing) atIndex:1];
        // The tiles with water in view, those after one another at once.
        const auto shows = [&](uint32_t tile) {
            const float side = 2.0f * ring.span / (float)kTiles * ring.cell;
            float lo[3], hi[3];
            for (int c = 0; c < 2; c++) {
                const uint32_t n = c == 0 ? tile % kTiles : tile / kTiles;
                // (Its corners slide by up to a cell, and the waves move them.)
                lo[c] = ring.middle[c] - ring.span * ring.cell + (float)n * side - ring.cell - most;
                hi[c] = lo[c] + side + 2.0f * (ring.cell + most);
            }
            if (first[tile] == first[tile + 1] || !AnyWet(lo, hi)) {
                return false;
            }
            lo[2] = u.eye[3] + g_lowest - most;
            hi[2] = u.eye[3] + g_highest + most;
            return InView(u, lo, hi);
        };
        for (uint32_t tile = 0; tile < kTiles * kTiles; tile++) {
            const uint32_t from = tile;
            while (tile < kTiles * kTiles && shows(tile)) {
                tile++;
            }
            if (const uint32_t indices = first[tile] - first[from]; indices != 0) {
                [e drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                              indexCount:indices
                               indexType:MTLIndexTypeUInt32
                             indexBuffer:g_grid.indices
                       indexBufferOffset:first[from] * 4];
                PerfDrew(indices / 3);
            }
        }
    }
}

// What stands around it, mirrored in it, by rays: whether there's an answer.
bool TraceMirror(const float view[3][4], const WaterUniforms& u, const MTLViewport& viewport, const MTLScissorRect& scissor) {
    if (u.eye[2] < u.eye[3]) {
        return false;  // (from below)
    }
    id<MTLRenderCommandEncoder> e = BeginWaterMirror(view);
    if (e == nil) {
        return false;
    }
    [e setRenderPipelineState:ScenePipeline({.blend = Blend::kReplace, .target = Target::kWater}, @"water_vertex", @"water_lies")];
    HalfView(e, viewport, scissor);
    DrawGrid(e, u);
    EndWaterMirror();
    return true;
}

}  // namespace

void SetWater(const Water* water, const char* stage) {
    g_watersSet++;
    {
        std::lock_guard lock(g_askedLock);
        g_asked.any = false;
    }
    g_set = water != nullptr;
    g_water = water != nullptr ? *water : Water();
    g_stage = stage;
    g_made = false;
    g_replaces = -1;
    g_mapTexture = nil;
    for (size_t i = 0; i < g_names.size(); i++) {
        Look(i);
    }
    if (g_set) {
        SetSea(g_water.sea, true);
    }
    WaterChanged();
}

bool WaterOn() { return g_set && g_made && !g_hide; }

void PreviewWater(const Water* water, const char* stage) {
    std::lock_guard lock(g_askedLock);
    g_asked.any = true;
    g_asked.drawn = water != nullptr;
    g_asked.water = water != nullptr ? *water : Water();
    g_asked.stage = stage;
}

bool SamePlace(const Water& a, const Water& b) {
    return a.level == b.level && a.also == b.also && a.tolerance == b.tolerance && a.reach == b.reach && a.slope == b.slope &&
           a.materials == b.materials && a.area.size() == b.area.size() &&
           std::equal(a.area.begin(), a.area.end(), b.area.begin(), [](const WaterBox& p, const WaterBox& q) {
               return p.x0 == q.x0 && p.y0 == q.y0 && p.x1 == q.x1 && p.y1 == q.y1;
           });
}

uint32_t WatersSet() { return g_watersSet; }
int WaterReplaces() { return g_replaces; }
void SetWaterHidden(bool hidden) { g_compare = hidden; }
bool WaterHidden() { return g_compare; }

void TakeWaterPreview() {
    g_hide = g_compare;
    std::lock_guard lock(g_askedLock);
    if (!g_asked.any || g_asked.stage != g_stage) {
        return;  // (or it was for the stage before)
    }
    g_asked.any = false;
    const bool place = g_asked.drawn && (!g_set || !SamePlace(g_asked.water, g_water));
    if (g_asked.drawn && std::memcmp(&g_asked.water.sea, &g_water.sea, sizeof(Sea)) != 0) {
        SetSea(g_asked.water.sea, false);
    }
    g_set = g_asked.drawn;
    if (g_set) {
        g_water = g_asked.water;
    }
    for (size_t i = 0; i < g_names.size(); i++) {
        Look(i);
    }
    if (place) {
        g_made = false;
        g_replaces = -1;
        WaterChanged();
    }
}

const Water* WaterSettings() { return g_set ? &g_water : nullptr; }

bool MakeWater(const std::vector<WaterTriangle>& level, const std::vector<WaterTriangle>& water) {
    if (!WavesReady()) {
        g_made = false;
        g_replaces = 0;
        return false;  // (and it's been said why)
    }
    const uint64_t start = NowNanos();
    g_made = MakeWaterMap(level, water, g_water.area, {g_water.level, g_water.reach, g_water.slope}, &g_map);
    if (!g_made) {
        g_replaces = 0;
        std::fprintf(stderr, "frontline: water %s: none of its materials at %.2f; the original\n", g_stage.c_str(),
                     (double)g_water.level);
        return false;
    }
    MakeMapTexture();
    CountWet();
    g_replaces = (int)water.size();
    std::fprintf(stderr, "frontline: water %s: %zu triangles replaced, a map of %u x %u in %.0f ms\n", g_stage.c_str(),
                 water.size(), g_map.width, g_map.height, (double)(NowNanos() - start) * 1e-6);
    return true;
}

void ResetWater() {
    g_set = g_made = false;
    g_mapTexture = nil;
    g_map = {};
    g_names.clear();
    g_hidden.clear();
    g_calm.clear();
    g_boats.clear();
    g_boatsBefore.clear();
    g_haveFogBelow = false;
    g_time = 0.0;
    ResetWaves();
}

}  // namespace frontline::render

using namespace frontline::render;

extern "C" unsigned NativeWaterMesh(const char* file) {
    std::string name = file != nullptr ? file : "";
    name = name.substr(0, name.find('.'));
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return std::tolower(c); });
    size_t at = (size_t)(std::find(g_names.begin(), g_names.end(), name) - g_names.begin());
    if (at == g_names.size()) {
        g_names.push_back(name);
        g_hidden.push_back(false);
        g_calm.push_back(false);
        Look(at);
    }
    return (unsigned)at + 1;
}

extern "C" int NativeWaterHides(unsigned mesh) {
    return mesh != 0 && mesh <= g_hidden.size() && g_hidden[mesh - 1] && WaterOn();
}

extern "C" void NativeWaterHide(int hide) { SetWaterHidden(hide != 0); }

extern "C" void NativeWaterTick(float seconds) {
    g_time += (double)seconds;
    g_step = seconds;
    g_boatsBefore = g_boats;
    g_boats.clear();
}

extern "C" void NativeWaterBoat(unsigned mesh, const float world[4][4], const float box[4][4]) {
    if (mesh == 0 || mesh > g_calm.size() || !g_calm[mesh - 1] || InOtherView() || g_boats.size() >= kMostBoats ||
        !WaterOn()) {
        return;
    }
    // Its longest way that lies flat is its length, the other its width.
    float axes[3][3], middle[3];
    int along = -1, across = -1;
    for (int c = 0; c < 3; c++) {
        middle[c] = box[3][0] * world[0][c] + box[3][1] * world[1][c] + box[3][2] * world[2][c] + world[3][c];
        for (int a = 0; a < 3; a++) {
            axes[a][c] = box[a][0] * world[0][c] + box[a][1] * world[1][c] + box[a][2] * world[2][c];
        }
    }
    float up = 0.0f;
    for (int a = 0; a < 3; a++) {
        up += std::fabs(axes[a][2]) * box[a][3];
        if (std::fabs(axes[a][2]) < 0.7f) {
            if (along < 0 || box[a][3] > box[along][3]) {
                across = along;
                along = a;
            } else {
                across = a;
            }
        }
    }
    // (Not one that has sunk, or stands on the shore.)
    if (along < 0 || across < 0 || middle[2] + up < g_water.level + 0.3f || middle[2] - up > g_water.level) {
        return;
    }
    const float* way = axes[along];
    // (Its bow is where its own y goes.)
    const float ahead = way[0] * world[1][0] + way[1] * world[1][1] < 0.0f ? -1.0f : 1.0f;
    const float length = std::hypot(way[0], way[1]) * ahead;
    Boat boat = {{middle[0], middle[1]}, {way[0] / length, way[1] / length}, {box[across][3], box[along][3]}, 0.0f};
    for (int c = 0; c < 2; c++) {
        boat.middle[c] -= boat.way[c] * (kHullBow - kHullStern) * 0.5f;
    }
    boat.half[0] = std::max(boat.half[0] - kHullSide, 0.1f);
    boat.half[1] = std::max(boat.half[1] - (kHullBow + kHullStern) * 0.5f, 0.1f);
    for (const Boat& b : g_boatsBefore) {
        const float moved = std::hypot(boat.middle[0] - b.middle[0], boat.middle[1] - b.middle[1]);
        if (moved < 1.0f && g_step > 0.0f) {
            boat.speed = moved / g_step;
        }
    }
    for (const Boat& b : g_boats) {
        if (std::hypot(boat.middle[0] - b.middle[0], boat.middle[1] - b.middle[1]) < 0.5f) {
            return;  // (the same one, in another view or frame)
        }
    }
    g_boats.push_back(boat);
}

extern "C" void NativeWaterDraw(const float view[3][4]) {
    MTLViewport viewport = {};
    MTLScissorRect scissor = {};
    if (!WaterOn() || InOtherView() || !ViewRect(&viewport, &scissor)) {
        return;
    }
    const uint64_t start = PartStart();
    MakeGrid();
    WaterUniforms u = {};
    std::memcpy(u.view, view, sizeof(u.view));
    std::memcpy(u.proj, g_view.projection, sizeof(g_view.projection));
    std::memcpy(u.fog, g_view.fog, sizeof(u.fog));
    std::memcpy(u.fogColor, g_view.fogColor, sizeof(u.fogColor));
    u.map[0] = g_map.x;
    u.map[1] = g_map.y;
    u.map[2] = 1.0f / ((float)g_map.width * g_map.cell);
    u.map[3] = 1.0f / ((float)g_map.height * g_map.cell);
    for (int c = 0; c < 3; c++) {
        u.eye[c] = -(view[0][c] * view[0][3] + view[1][c] * view[1][3] + view[2][c] * view[2][3]);
        u.shallow[c] = g_water.shallow[c];
        u.deep[c] = g_water.deep[c];
        u.crest[c] = g_water.crest[c];
        u.foam[c] = g_water.foam[c];
        u.side[c] = WaveSquare(g_water.sea, (uint32_t)c);
    }
    u.eye[3] = g_water.level;
    const float over = u.eye[2] - g_water.level;
    if (over < -kThrough) {
        std::memcpy(g_fogBelow, g_view.fogColor, sizeof(g_fogBelow));
        g_haveFogBelow = true;
    } else if (over < kThrough && g_haveFogBelow) {
        const bool below = std::memcmp(g_fogBelow, g_view.fogColor, sizeof(g_fogBelow)) == 0;
        if (below != (over < 0.0f)) {
            u.eye[3] = u.eye[2] + (below ? 0.005f : -0.005f);
        }
    }
    u.crest[3] = g_water.reflect;
    u.foam[3] = g_water.whitecaps > 0.0f ? 1.0f : 0.0f;
    u.side[3] = g_water.sea.height;  // (some reach that far over the level)
    const float wind = g_water.sea.wind * 3.14159265f / 180.0f;
    u.wind[0] = std::cos(wind);
    u.wind[1] = std::sin(wind);
    u.wind[2] = (float)std::fmod(g_time, 3600.0);
    u.surf[0] = g_water.surf;
    u.surf[1] = std::max(g_water.surfLength, 1.0f);
    // (They go about as fast as breakers of their length do in the shallows.)
    u.surf[2] = (float)std::fmod(g_time * 2.3 / (double)u.surf[1], 4096.0);
    u.surf[3] = g_water.surf > 0.0f ? g_water.wash : 0.0f;
    u.extra[0] = g_water.murk;
    u.extra[1] = g_water.around;
    u.tint = g_worldTint.load(std::memory_order_relaxed);
    u.skyTint = g_skyTint.load(std::memory_order_relaxed);
    u.boats = (uint32_t)g_boats.size();
    for (size_t b = 0; b < g_boats.size(); b++) {
        const Boat& boat = g_boats[b];
        const float values[2][4] = {{boat.middle[0], boat.middle[1], boat.way[0], boat.way[1]}, {boat.half[0], boat.half[1], boat.speed}};
        std::memcpy(u.boat[b], values, sizeof(values));
    }
    AdvanceWaves(g_time, g_water.whitecaps);
    id<MTLTexture> sky = SkyToReflect(SkyCube());
    u.wind[3] = sky != nil ? 1.0f : 0.0f;
    const bool rays = TraceMirror(view, u, viewport, scissor);
    PipelineKey key;
    key.blend = Blend::kAlpha;
    key.fog = g_view.fogType;
    key.rays = rays;
    id<MTLRenderCommandEncoder> e = OpenPicture(For::kScene);
    [e setRenderPipelineState:ScenePipeline(key, @"water_vertex", @"water_fragment")];
    // (What's blended comes later: with nothing kept, what's under it too. The rays
    // mirror the lamps themselves.)
    [e setDepthStencilState:DepthState(true, rays || g_water.mirrored <= 0.0f)];
    // (The wash lies on the sand.)
    [e setDepthBias:-4.0f slopeScale:-1.0f clamp:0.0f];
    [e setViewport:viewport];
    [e setScissorRect:scissor];
    [e setFragmentTexture:sky atIndex:4];
    if (rays) {
        [e setFragmentTexture:MirroredInWater(0) atIndex:5];
        [e setFragmentTexture:MirroredInWater(1) atIndex:6];
    }
    DrawGrid(e, u);
    [e setFrontFacingWinding:MTLWindingClockwise];
    [e setDepthClipMode:MTLDepthClipModeClip];
    [e setDepthBias:0.0f slopeScale:0.0f clamp:0.0f];
    PartEnd(NATIVE_PART_WATER, start);
}
