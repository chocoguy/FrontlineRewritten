// The water's map, its settings file, and that its shaders compile with the scene's.

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <cmath>
#include <vector>

#include "frontline/scene.h"
#include "render/scene_shader.h"
#include "render/water.h"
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

    // A box adds water where the level had only meshes.
    std::vector<WaterTriangle> bare;
    EXPECT(MakeWaterMap(bare, water, {{40, 0, 60, 30}}, {10.0f, 0.0f, 0.1f}, &map) && map.At(50, 15).inside > 0.0f,
           "a box");
    EXPECT(!MakeWaterMap(level, bare, {{0, 0, 9, 9}}, {10.0f, 0.0f, 0.1f}, &map), "none without the disc's");
}

void TestFlat() {
    std::printf("the disc's water left out, its walls kept\n");
    // As 6_1's strips have them: the sheet, then the wall that goes down from it.
    const float a[3] = {0, 0, -22.7f}, b[3] = {5, 0, -22.7f}, c[3] = {0, 5, -22.72f}, down[3] = {5, 0, -35.0f};
    EXPECT(FlatAt(a, b, c, -22.7f, 0.1f), "the sheet");
    EXPECT(!FlatAt(a, b, down, -22.7f, 0.1f), "the wall");
    EXPECT(!FlatAt(a, b, c, -22.4f, 0.1f), "another height");
}

void TestFile() {
    std::printf("the water's file\n");
    const std::string text = R"({
  "format": "frontline-water", "version": 1,
  "default": {"reach": 4.5},
  "stages": {
    "6_1": {"level": -22.7, "deep": [0.1, 0.2, 0.3], "materials": ["opaque 167", "13: alpha 4"],
            "hide": ["wavesurf"], "area": [[-38.4, -142, 150.4, -112]]},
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
        EXPECT(w.hide.size() == 1 && w.area.size() == 1 && w.area[0].y1 == -112.0f, "its lists");
    }
    for (const char* bad : {R"("levle": 1)", R"("level": "a")", R"("level": [1, 2])", R"("materials": ["glass 3"])",
                            R"("materials": ["opaque"])", R"("materials": ["-1: opaque 3"])", R"("area": [[1, 2, 3]])",
                            R"("hide": "wavesurf")", R"("level": null)"}) {
        error.clear();
        EXPECT(!water::Parse(std::string(R"({"stages": {"6_1": {)") + bad + "}}}", file, error) && !error.empty(), "%s", bad);
    }
}

void TestShaders() {
    std::printf("the water's shaders\n");
    NSError* error = nil;
    id<MTLLibrary> library =
        [MTLCreateSystemDefaultDevice() newLibraryWithSource:[NSString stringWithFormat:@"%s%s", kSceneShaderSource, kWaterShaderSource]
                                                     options:nil
                                                       error:&error];
    EXPECT(library != nil, "%s", error.localizedDescription.UTF8String);
}

}  // namespace

void TestWater() {
    TestMap();
    TestFlat();
    TestFile();
    TestShaders();
}
