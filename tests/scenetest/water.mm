// The water's map, its settings file, and that its shaders compile with the scene's.

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <cmath>
#include <vector>

#include "frontline/scene.h"
#include "render/scene_shader.h"
#include "render/water.h"
#include "render/hdr.h"
#include "render/water_waves.h"
#include "scenetest.h"
#include "water_file.h"

using namespace frontline;
using namespace frontline::render;

namespace {

// A flat or sloping rectangle, its height given at x0 and x1.
void Quad(std::vector<WaterTriangle>& to, float x0, float y0, float x1, float y1, float z0, float z1) {
    to.push_back({{{x0, y0, z0}, {x1, y0, z1}, {x1, y1, z1}}});
    to.push_back({{{x0, y0, z0}, {x1, y1, z1}, {x0, y1, z0}}});
}

void TestMap() {
    std::printf("the water's map\n");
    // Water from x 0 to 40 at height 10. Its bed rises from 6 at x 20 to 12 at
    // 50, so the shore is at x 40; from 0 to 20 the disc has none. A pier stands over it.
    std::vector<WaterTriangle> water, level;
    Quad(water, 0, 0, 40, 30, 10, 10);
    Quad(level, 20, 0, 50, 30, 6, 12);
    Quad(level, 50, -40, 90, 70, 12, 13);  // (land big enough to have a shore)
    Quad(level, 5, 10, 15, 12, 14, 14);
    WaterMap map;
    EXPECT(MakeWaterMap(level, water, {}, {10.0f, 6.0f, 0.1f}, &map), "none made");
    if (map.cells.empty()) {
        return;
    }
    const float cell = map.cell;
    const auto near = [](float a, float b, float by) { return std::fabs(a - b) <= by; };
    const WaterMap::Cell &open = map.At(30, 15), &pier = map.At(10, 11), &none = map.At(18, 15), &land = map.At(44, 15);
    EXPECT(near(open.depth, 2.0f, cell) && near(open.shore, 10.0f, cell), "depth %f, shore %f", open.depth, open.shore);
    EXPECT(open.inside > 0.0f && near(open.inside, 15.0f, 2 * cell), "inside by %f", open.inside);
    EXPECT(pier.inside > 0.0f && near(pier.shore, 30.0f, 2 * cell), "a pier isn't land: shore %f", pier.shore);
    EXPECT(near(none.depth, none.shore * 0.1f, 1e-3f) && none.depth > 1.0f, "without a bed: %f", none.depth);
    // It goes on under the shore, but no farther than `reach`, and only there.
    EXPECT(land.inside > 0.0f && land.depth < 0.0f && near(land.shore, -4.0f, cell), "land: inside %f, depth %f, shore %f",
           land.inside, land.depth, land.shore);
    EXPECT(near(map.At(46, 15).inside, 0.0f, 2 * cell), "the end of its reach: %f", map.At(46, 15).inside);
    EXPECT(map.At(48, 15).inside < 0.0f && map.At(-1, 15).inside < 0.0f && map.At(30, -1).inside < 0.0f, "past its edges");

    // A post on the shelf, and a wreck: they stand in it, and the shore is still the land's.
    std::vector<WaterTriangle> more = level;
    Quad(more, 34, 14, 35, 15, 11, 11);
    Quad(more, 24, 3, 30, 9, 9.5f, 11);
    EXPECT(MakeWaterMap(more, water, {}, {10.0f, 6.0f, 0.1f}, &map), "none made");
    const WaterMap::Cell &post = map.At(34.5f, 14.5f), &wreck = map.At(28, 6), &sand = map.At(41, 20);
    EXPECT(post.depth == kBeside && near(post.shore, 5.5f, 2 * cell), "a post: depth %f, shore %f", post.depth, post.shore);
    EXPECT(wreck.depth == kBeside && near(wreck.shore, 12.0f, 2 * cell), "a wreck: depth %f, shore %f", wreck.depth, wreck.shore);
    EXPECT(sand.depth < 0.0f, "the shore's own slope: %f", sand.depth);

    // A box adds water where the level had only meshes.
    std::vector<WaterTriangle> bare;
    EXPECT(MakeWaterMap(bare, water, {{40, 0, 60, 30}}, {10.0f, 0.0f, 0.1f}, &map) && map.At(50, 15).inside > 0.0f,
           "a box");

    // A quay on one side and a beach on the other: the surf is the beach's.
    std::vector<WaterTriangle> dock, sides;
    Quad(dock, 0, 0, 60, 60, 10, 10);
    Quad(sides, 60, 0, 100, 60, 12, 12);
    Quad(sides, -40, 0, 20, 60, 16, 8);
    EXPECT(MakeWaterMap(sides, dock, {}, {10.0f, 2.0f, 0.1f}, &map) && near(map.At(55, 30).shore, 50.0f, 1.0f) &&
               map.At(55, 30).depth > 0.1f, "a quay: shore %f, depth %f", map.At(55, 30).shore, map.At(55, 30).depth);

    // Two canals, one 4 higher, with a wall between them: each has its own height
    // and depth, and so has the ground beside it.
    std::vector<WaterTriangle> canals, town;
    Quad(canals, 0, 0, 20, 30, 10, 10);
    Quad(canals, 30, 0, 50, 30, 14, 14);
    Quad(town, 0, 0, 20, 30, 7, 7);
    Quad(town, 20, 0, 30, 30, 15, 15);
    Quad(town, 30, 0, 50, 30, 13, 13);
    EXPECT(MakeWaterMap(town, canals, {}, {10.0f, 2.0f, 0.1f}, &map), "none made");
    const WaterMap::Cell &low = map.At(10, 15), &high = map.At(40, 15), &lowSide = map.At(21, 15), &highSide = map.At(29, 15);
    EXPECT(low.over == 0.0f && high.over == 4.0f && lowSide.over == 0.0f && highSide.over == 4.0f, "heights %f %f %f %f",
           low.over, high.over, lowSide.over, highSide.over);
    EXPECT(near(low.depth, 3.0f, 1e-3f) && near(high.depth, 1.0f, 1e-3f), "depths %f, %f", low.depth, high.depth);

    EXPECT(!MakeWaterMap(level, bare, {{0, 0, 9, 9}}, {10.0f, 0.0f, 0.1f}, &map), "none without the disc's");
}

void TestFlat() {
    std::printf("the disc's water left out, its walls kept\n");
    // As 6_1's strips have them: the sheet, then the wall that goes down from it.
    const float a[3] = {0, 0, -22.7f}, b[3] = {5, 0, -22.7f}, c[3] = {0, 5, -22.72f}, down[3] = {5, 0, -35.0f};
    EXPECT(FlatAt(a, b, c, -22.7f, 0.1f), "the sheet");
    EXPECT(!FlatAt(a, b, down, -22.7f, 0.1f), "the wall");
    EXPECT(!FlatAt(a, b, c, -22.4f, 0.1f), "another height");
    const auto at = [](float z) { return WaterTriangle{{{0, 0, z}, {5, 0, z}, {0, 5, z}}}; };
    float height = 0.0f;
    EXPECT(HeightOf(at(8.6f), 4.0f, {8.5f}, 0.25f, &height) && height == 8.5f, "the other height");
    EXPECT(HeightOf(at(4.1f), 4.0f, {4.15f}, 0.25f, &height) && height == 4.15f, "the nearer one");
    EXPECT(!HeightOf(at(6.0f), 4.0f, {8.5f}, 0.25f, &height), "between them");
}

void TestFile() {
    std::printf("the water's file\n");
    const std::string text = R"({
  "format": "frontline-water", "version": 1,
  "default": {"reach": 4.5},
  "stages": {
    "6_1": {"level": -22.7, "deep": [0.1, 0.2, 0.3], "materials": ["opaque 167", "13: alpha 4"],
            "hide": ["wavesurf"], "calm": ["boat1", "boat2"], "height": 0.9, "area": [[-38.4, -142, 150.4, -112]], "also": [-20.5, 3]},
    "1_2": "6_1", "1_4": "original"
  }
})";
    water::File file, again;
    std::string error, from;
    EXPECT(water::Parse(text, file, error), "%s", error.c_str());
    const std::string first = water::Format(file);
    EXPECT(water::Parse(first, again, error), "%s", error.c_str());
    EXPECT(water::Format(again) == first, "not the same again:\n%s", first.c_str());
    const water::Entry* entry = water::EntryFor(again, "1_2.night", &from);
    EXPECT(entry != nullptr && from == "6_1", "by its day's, by another's: %s", from.c_str());
    EXPECT(water::EntryFor(again, "1_4", &from) == nullptr && water::EntryFor(again, "3_1", &from) == nullptr, "the disc's");
    if (entry != nullptr) {
        const Water w = water::WaterOf(again, *entry);
        EXPECT(w.level == -22.7f && w.reach == 4.5f && w.deep[2] == 0.3f && w.tolerance == Water().tolerance, "its numbers");
        EXPECT((w.materials == std::vector<WaterMaterial>{NATIVE_WATER_MATERIAL(-1, 0, 167), NATIVE_WATER_MATERIAL(13, 1, 4)}),
               "its materials");
        EXPECT(w.hide.size() == 1 && w.calm.size() == 2 && w.sea.height == 0.9f && w.area.size() == 1 && w.area[0].y1 == -112.0f &&
                   (w.also == std::vector<float>{-20.5f, 3.0f}),
               "its lists");
    }
    for (const char* bad : {R"("levle": 1)", R"("level": "a")", R"("level": [1, 2])", R"("materials": ["glass 3"])",
                            R"("materials": ["opaque"])", R"("materials": ["-1: opaque 3"])", R"("area": [[1, 2, 3]])",
                            R"("hide": "wavesurf")", R"("also": ["low"])", R"("level": null)"}) {
        error.clear();
        EXPECT(!water::Parse(std::string(R"({"stages": {"6_1": {)") + bad + "}}}", file, error) && !error.empty(), "%s", bad);
    }
}

void TestShaders() {
    std::printf("the water's shaders\n");
    NSError* error = nil;
    id<MTLLibrary> library =
        [MTLCreateSystemDefaultDevice() newLibraryWithSource:[NSString stringWithFormat:@"%s%s%s", kHdrShaderSource, kSceneShaderSource, kWaterShaderSource]
                                                     options:nil
                                                       error:&error];
    EXPECT(library != nil, "%s", error.localizedDescription.UTF8String);
}

// The waves as the GPU adds them up, against adding them one by one, and as high
// as they're asked to be.
void TestWaves() {
    std::printf("the waves\n");
    const Sea sea = {.height = 0.8f, .length = 12.0f, .wind = 70.0f, .chop = 0.9f};
    const std::vector<Wave> waves = WavesFor(sea);
    constexpr size_t kN = kWaveSize, kSquare = kN * kN;
    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    NSError* error = nil;
    id<MTLLibrary> library = [device newLibraryWithSource:[NSString stringWithUTF8String:kWaveShaderSource]
                                                  options:nil
                                                    error:&error];
    EXPECT(library != nil, "%s", error.localizedDescription.UTF8String);
    if (library == nil) {
        return;
    }
    for (NSString* name in @[ @"wave_surface", @"water_foam", @"water_sky" ]) {
        EXPECT([device newComputePipelineStateWithFunction:[library newFunctionWithName:name] error:&error] != nil, "%s",
               error.localizedDescription.UTF8String);
    }
    id<MTLComputePipelineState> move = [device newComputePipelineStateWithFunction:[library newFunctionWithName:@"wave_move"]
                                                                             error:&error];
    id<MTLComputePipelineState> add = [device newComputePipelineStateWithFunction:[library newFunctionWithName:@"wave_add"]
                                                                            error:&error];
    EXPECT(move != nil && add != nil, "%s", error.localizedDescription.UTF8String);
    WaveUniforms u = {.time = 37.25f, .step = 0.0f, .chop = sea.chop, .foam = 0.0f};
    for (uint32_t s = 0; s < kWaveSquares; s++) {
        u.side[s] = WaveSquare(sea, s);
    }
    id<MTLBuffer> from = [device newBufferWithBytes:waves.data() length:waves.size() * sizeof(Wave) options:0];
    id<MTLBuffer> data = [device newBufferWithLength:2 * kWaveSquares * kSquare * 16 options:0];
    const std::vector<float> turns = WaveTurns();
    id<MTLBuffer> table = [device newBufferWithBytes:turns.data() length:turns.size() * 4 options:0];
    id<MTLCommandBuffer> commands = [[device newCommandQueue] commandBuffer];
    id<MTLComputeCommandEncoder> e = [commands computeCommandEncoder];
    [e setComputePipelineState:move];
    [e setBuffer:from offset:0 atIndex:0];
    [e setBuffer:data offset:0 atIndex:1];
    [e setBytes:&u length:sizeof(u) atIndex:2];
    [e dispatchThreads:MTLSizeMake(kN, kN, kWaveSquares) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)];
    [e setComputePipelineState:add];
    [e setBuffer:data offset:0 atIndex:0];
    [e setBuffer:table offset:0 atIndex:2];
    [e setThreadgroupMemoryLength:kN * 16 atIndex:0];
    [e setThreadgroupMemoryLength:kN * 16 atIndex:1];
    for (uint32_t stride : {1u, kWaveSize}) {
        [e setBytes:&stride length:sizeof(stride) atIndex:1];
        [e dispatchThreadgroups:MTLSizeMake(kN, 2 * kWaveSquares, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)];
    }
    [e endEncoding];
    [commands commit];
    [commands waitUntilCompleted];
    const float(*const got)[4] = static_cast<const float(*)[4]>(data.contents);
    double worst = 0.0, energy = 0.0;
    for (uint32_t s = 0; s < kWaveSquares; s++) {
        double squared = 0.0;
        for (size_t i = 0; i < kSquare; i++) {
            const double z = (double)got[s * kSquare + i][2];
            squared += z * z;
        }
        energy += squared / (double)kSquare;
        for (const size_t place : {(size_t)0, (size_t)5 * kN + 201, (size_t)130 * kN + 77}) {
            const double unit = 2.0 * M_PI / (double)u.side[s];
            double height = 0.0, movedX = 0.0, slopeY = 0.0;
            for (size_t i = 0; i < kSquare; i++) {
                const int nx = (int)(i % kN) - (i % kN >= kN / 2 ? (int)kN : 0), ny = (int)(i / kN) - (i / kN >= kN / 2 ? (int)kN : 0);
                if (nx == 0 && ny == 0) {
                    continue;
                }
                const double kx = nx * unit, ky = ny * unit, k = std::sqrt(kx * kx + ky * ky);
                const double turns = std::round(std::sqrt(9.81 * k * (1.0 + k * k / (370.0 * 370.0))) / (2.0 * M_PI) *
                                                (double)kWavePeriod) / (double)kWavePeriod;
                const double phase = 2.0 * M_PI * turns * (double)u.time;
                const Wave& w = waves[s * kSquare + i];
                const double c = std::cos(phase), n = std::sin(phase);
                // there * e^-i phase + back * e^i phase
                const double re = (double)w.there[0] * c + (double)w.there[1] * n + (double)w.back[0] * c - (double)w.back[1] * n;
                const double im = (double)w.there[1] * c - (double)w.there[0] * n + (double)w.back[1] * c + (double)w.back[0] * n;
                const double at = 2.0 * M_PI * (nx * (double)(place % kN) + ny * (double)(place / kN)) / (double)kN;
                const double real = re * std::cos(at) - im * std::sin(at), imaginary = re * std::sin(at) + im * std::cos(at);
                height += real;
                movedX += -imaginary * kx / k;
                slopeY += -imaginary * ky;
            }
            const float* a = got[s * kSquare + place];
            const float* b = got[(s + kWaveSquares) * kSquare + place];
            worst = std::max({worst, std::fabs(height - (double)a[2]), std::fabs(movedX - (double)a[0]),
                              std::fabs(slopeY - (double)b[1])});
        }
    }
    EXPECT(worst < 1e-3, "off by %g", worst);
    // (At one moment, waves that meet their opposites may add up to a little more or less.)
    const double height = 4.0 * std::sqrt(energy);
    EXPECT(std::fabs(height - (double)sea.height) < 0.12 * (double)sea.height, "%g high, not %g", height, (double)sea.height);
    std::printf("  the worst %g off, %.3f high\n", worst, height);
}

}  // namespace

void TestWater() {
    TestMap();
    TestFlat();
    TestFile();
    TestShaders();
    TestWaves();
}
