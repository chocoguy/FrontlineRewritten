// The sea and rivers (water.h).

#include "water.h"

#import <Metal/Metal.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "frontline/scene.h"
#include "outputs.h"
#include "perf.h"
#include "scene_gpu.h"
#include "tint.h"
#undef BOOL

namespace frontline::render {
namespace {

bool g_set;  // the stage has settings
Water g_water;
std::string g_stage;
bool g_made;  // and water: its map
WaterMap g_map;
id<MTLTexture> g_mapTexture;

// The game's meshes by name, numbered from 1, for those to leave out.
std::vector<std::string> g_names;
std::vector<bool> g_hidden;

// The grid: squares of cells around the camera, each twice as big as the one
// before, which leaves a hole in its middle. The hole can be off the middle by
// a cell each way, as each square moves by two of its own cells.
constexpr uint32_t kHalf = 64;  // cells from a square's middle to its edge (a multiple of 4)
constexpr float kFinestCell = 0.125f;
constexpr int kMostRings = 12;
struct {
    id<MTLBuffer> indices;
    uint32_t first[5], count[5];  // with the hole at x + 2 * y, and without one
} g_grid;

void MakeGrid() {
    if (g_grid.indices != nil) {
        return;
    }
    std::vector<uint32_t> indices;
    constexpr int kAcross = 2 * kHalf + 1, kHole = kHalf / 2;
    for (int kind = 0; kind < 5; kind++) {
        g_grid.first[kind] = (uint32_t)indices.size();
        const int holeX = (int)kHalf - kHole + (kind & 1), holeY = (int)kHalf - kHole + (kind >> 1 & 1);
        for (int y = 0; y < kAcross - 1; y++) {
            for (int x = 0; x < kAcross - 1; x++) {
                if (kind < 4 && x >= holeX && x < holeX + 2 * kHole && y >= holeY && y < holeY + 2 * kHole) {
                    continue;
                }
                const uint32_t v = (uint32_t)(y * kAcross + x);
                for (uint32_t corner : {v, v + 1, v + kAcross, v + kAcross, v + 1, v + kAcross + 1}) {
                    indices.push_back(corner);
                }
            }
        }
        g_grid.count[kind] = (uint32_t)indices.size() - g_grid.first[kind];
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
        const float values[4] = {c.inside, c.depth, c.shore, c.unused};
        for (size_t v = 0; v < 4; v++) {
            texels[i * 4 + v] = (__fp16)std::clamp(values[v], -10000.0f, 10000.0f);
        }
    }
    [g_mapTexture replaceRegion:MTLRegionMake2D(0, 0, g_map.width, g_map.height)
                    mipmapLevel:0
                      withBytes:texels.data()
                    bytesPerRow:g_map.width * 8];
}

void Hide(size_t name) {
    const auto& hide = g_water.hide;
    g_hidden[name] = g_set && std::find(hide.begin(), hide.end(), g_names[name]) != hide.end();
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

}  // namespace

void SetWater(const Water* water, const char* stage) {
    g_set = water != nullptr;
    g_water = water != nullptr ? *water : Water();
    g_stage = stage;
    g_made = false;
    g_mapTexture = nil;
    for (size_t i = 0; i < g_names.size(); i++) {
        Hide(i);
    }
    WaterChanged();
}

bool WaterOn() { return g_set && g_made; }

const Water* WaterSettings() { return g_set ? &g_water : nullptr; }

bool MakeWater(const std::vector<WaterTriangle>& level, const std::vector<WaterTriangle>& water) {
    const uint64_t start = NowNanos();
    g_made = MakeWaterMap(level, water, g_water.area, {g_water.level, g_water.reach, g_water.slope}, &g_map);
    if (!g_made) {
        std::fprintf(stderr, "frontline: water %s: none of its materials at %.2f; the original\n", g_stage.c_str(),
                     (double)g_water.level);
        return false;
    }
    MakeMapTexture();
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
        Hide(at);
    }
    return (unsigned)at + 1;
}

extern "C" int NativeWaterHides(unsigned mesh) {
    return mesh != 0 && mesh <= g_hidden.size() && g_hidden[mesh - 1] && WaterOn();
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
    }
    u.eye[3] = g_water.level;
    u.tint = g_worldTint.load(std::memory_order_relaxed);
    PipelineKey key;
    key.blend = Blend::kAlpha;
    key.fog = g_view.fogType;
    id<MTLRenderCommandEncoder> e = OpenPicture(For::kScene);
    [e setRenderPipelineState:ScenePipeline(key, @"water_vertex", @"water_fragment")];
    [e setDepthStencilState:DepthState(true, true)];
    [e setCullMode:MTLCullModeNone];
    [e setViewport:viewport];
    [e setScissorRect:scissor];
    [e setVertexBytes:&u length:sizeof(u) atIndex:0];
    [e setFragmentBytes:&u length:sizeof(u) atIndex:0];
    [e setFragmentTexture:g_mapTexture atIndex:0];
    Ring rings[kMostRings];
    const int count = Rings(u.eye, rings);
    for (int i = 0; i < count; i++) {
        const int kind = rings[i].kind;
        [e setVertexBytes:&rings[i].ring length:sizeof(WaterRing) atIndex:1];
        [e drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                      indexCount:g_grid.count[kind]
                       indexType:MTLIndexTypeUInt32
                     indexBuffer:g_grid.indices
               indexBufferOffset:g_grid.first[kind] * 4];
        PerfDrew(g_grid.count[kind] / 3);
    }
    PartEnd(NATIVE_PART_WATER, start);
}
