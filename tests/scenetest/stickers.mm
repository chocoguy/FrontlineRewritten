// The stickers (frontline/stickers.h): laying a picture on a body, and the file
// that says who wears what.

#import <Foundation/Foundation.h>

#include <cmath>
#include <string>
#include <vector>

#include "frontline/ranks.h"
#include "render/geometry.h"
#include "scenetest.h"
#include "stickers_file.h"

using namespace frontline;
using namespace frontline::render;

namespace {

SkinVertex At(float x, float y, float z, float nx, float ny, float nz, uint8_t bone) {
    SkinVertex v = {};
    const float p[3] = {x, y, z}, n[3] = {nx, ny, nz};
    for (int i = 0; i < 3; i++) {
        v.pos[i] = (int16_t)std::lround(p[i] * 16384.0f);
        v.nrm[i] = (int16_t)std::lround(n[i] * 16383.0f);
    }
    v.bone = bone;
    return v;
}

float St(const SkinVertex& v, int axis) { return (float)v.st[axis] / 16384.0f * (float)(1 << v.stShift); }

// A joint at the origin, and a bone 0.25 along x from it, turned a quarter round z.
const float kBones[2][3][4] = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}}, {{0, -1, 0, 0.25f}, {1, 0, 0, 0}, {0, 0, 1, 0}}};

StickerFrame Frame() {
    const float at[3] = {0, 0, 0}, face[3] = {0, 1, 0}, up[3] = {0, 0.5f, 1};  // (its up made square)
    StickerFrame f = FrameAt(kBones[0], at, face, up);
    f.width = 0.2f;
    f.height = 0.1f;
    f.margin[0] = 0.125f;
    f.margin[1] = 0.25f;
    f.depth[0] = -0.05f;
    f.depth[1] = 0.05f;
    return f;
}

void TestProjection() {
    std::printf("a picture on a body\n");
    const StickerFrame f = Frame();
    // Who looks at a front (+y) from ahead has -x on their right.
    EXPECT(f.right[0] < -0.999f && f.up[2] > 0.999f, "right %g, up %g", f.right[0], f.up[2]);

    const std::vector<SkinVertex> body = {
        // Facing it: the first corner's the picture's top left, the next its bottom right.
        At(0.1f, 0, 0.05f, 0, 1, 0, 0), At(-0.1f, 0, -0.05f, 0, 1, 0, 0), At(0.1f, 0, -0.05f, 0, 1, 0, 0),
        // The same, but its last corner moves with the other bone.
        At(0.1f, 0, 0.05f, 0, 1, 0, 0), At(-0.1f, 0, -0.05f, 0, 1, 0, 0), At(0, 0.15f, -0.05f, 1, 0, 0, 1),
        // Facing away; too deep; beside it; and beside it slantwise, though its box isn't.
        At(0.1f, 0, 0.05f, 0, -1, 0, 0), At(-0.1f, 0, -0.05f, 0, -1, 0, 0), At(0.1f, 0, -0.05f, 0, -1, 0, 0),
        At(0.1f, 0.2f, 0.05f, 0, 1, 0, 0), At(-0.1f, 0.2f, -0.05f, 0, 1, 0, 0), At(0.1f, 0.2f, -0.05f, 0, 1, 0, 0),
        At(0.5f, 0, 0.05f, 0, 1, 0, 0), At(0.4f, 0, -0.05f, 0, 1, 0, 0), At(0.5f, 0, -0.05f, 0, 1, 0, 0),
        At(0.9f, 0, 0, 0, 1, 0, 0), At(0, 0, 0.9f, 0, 1, 0, 0), At(0.9f, 0, 0.9f, 0, 1, 0, 0),
        // Much larger than it, all round it.
        At(-0.8f, 0, -0.8f, 0, 1, 0, 0), At(0.8f, 0, -0.8f, 0, 1, 0, 0), At(0, 0, 1.5f, 0, 1, 0, 0)};
    std::vector<uint32_t> order(body.size());
    for (size_t i = 0; i < order.size(); i++) {
        order[i] = (uint32_t)i;
    }
    std::vector<SkinVertex> v;
    std::vector<uint32_t> indices;
    ProjectSticker(f, body.data(), order.data(), (uint32_t)order.size(), kBones, 2, &v, &indices);
    EXPECT(v.size() == 9 && indices.size() == 9, "%zu corners of 9", v.size());
    if (v.size() != 9) {
        return;
    }
    const size_t kept[] = {0, 1, 2, 3, 4, 5, 18, 19, 20};
    for (size_t i = 0; i < 9; i++) {
        const SkinVertex& from = body[kept[i]];
        EXPECT(std::memcmp(v[i].pos, from.pos, sizeof(from.pos)) == 0 && std::memcmp(v[i].nrm, from.nrm, sizeof(from.nrm)) == 0 &&
                   v[i].bone == from.bone,
               "corner %zu moved", i);
    }
    auto near = [](float a, float b) { return std::fabs(a - b) < 1e-3f; };
    EXPECT(near(St(v[0], 0), 0.125f) && near(St(v[0], 1), 0.25f), "top left %g %g", St(v[0], 0), St(v[0], 1));
    EXPECT(near(St(v[1], 0), 0.875f) && near(St(v[1], 1), 0.75f), "bottom right %g %g", St(v[1], 0), St(v[1], 1));
    // (0, 0.15) of the turned bone is (0.1, 0) of the body.
    EXPECT(near(St(v[5], 0), 0.125f) && near(St(v[5], 1), 0.75f), "the other bone's %g %g", St(v[5], 0), St(v[5], 1));
    EXPECT(v[6].stShift > 0 && v[6].stShift == v[7].stShift && near(St(v[6], 0), 0.5f + 0.8f / 0.2f * 0.75f), "far out %g",
           St(v[6], 0));
}

void TestFile() {
    std::printf("who wears what\n");
    using namespace frontline::stickers;
    File file;
    std::string error;
    const std::string text = R"({
        "format": "frontline-stickers", "version": 1,
        "images": {"a": 0.1, "b": 0.05},
        "places": {"left": {"joint": "arm", "at": [1, 2, 3], "bodies": {"BM41": {"at": [4, 5, 6], "stretch": 1.5}}}, "right": {"joint": "arm_R", "mirror": true}},
        "sets": {"one": [["a", "left"]], "both": [["b", "left"], ["b", "right"]], "again": [["a", "left"], ["b", "right"]]},
        "rules": [
            {"uniforms": ["BT01"], "stages": ["5_1"], "ranks": ["nco"], "group": "rank", "wear": ["one"]},
            {"uniforms": ["BT01"], "ranks": ["nco", "officer"], "group": "rank", "wear": ["both"]},
            {"bodies": ["BM22"], "wear": ["one", "again"]}]})";
    EXPECT(Parse(text, file, error), "%s", error.c_str());
    if (file.rules.size() != 3) {
        return;
    }
    NativeSticker worn[NATIVE_MAX_STICKERS];
    auto count = [&](const char* body, const char* uniform, int mission, int stage, int rank) {
        const NativeStickerWearer w = {body, uniform, mission, stage, rank};
        return Worn(file, w, worn, NATIVE_MAX_STICKERS);
    };
    EXPECT(count("BM01.dmf", "bt01", 5, 1, NATIVE_RANK_NCO) == 1 && ImageOf(worn[0]) == 0, "the first of a group");
    EXPECT(count("BM01.dmf", "BT01", 5, 2, NATIVE_RANK_NCO) == 2 && ImageOf(worn[0]) == 1 && PlaceOf(worn[1]) == 1, "else the next");
    EXPECT(count("BM01.dmf", "BT01", 5, 1, NATIVE_RANK_NONE) == 0, "no rank");
    EXPECT(count("BM22.dmf", "BT21", 1, 1, NATIVE_RANK_NONE) == 2, "each sticker once");
    EXPECT(count("BM220.dmf", "BT21", 1, 1, NATIVE_RANK_NONE) == 0, "another body");
    const NativeStickerWearer all = {"BM22.dmf", "BT01", 5, 2, NATIVE_RANK_NCO};
    EXPECT(Worn(file, all, worn, 3) == 3, "no more than there's room for");
    EXPECT(SpotOn(file, 0, "BM41.dmf")->at[0] == 4 && SpotOn(file, 0, "BM41.dmf")->joint == "arm" && SpotOn(file, 0, "BM01.dmf")->at[0] == 1,
           "a body's own spot");
    EXPECT(SpotOn(file, 1, "BM01")->mirror && !SpotOn(file, 0, "BM01")->mirror, "a mirrored one");
    EXPECT(SpotOn(file, 0, "BM41")->stretch == 1.5f && SpotOn(file, 0, "BM01")->stretch == 1.0f, "a stretched one");
    EXPECT(SpotOn(file, 9, "BM41") == nullptr, "no such place");

    for (const char* bad : {R"("images": {"a": 0})", R"("places": {"p": {"at": [0, 0, 0]}})",
                            R"("places": {"p": {"joint": "arm", "face": [0, 0, 1]}})", R"("places": {"p": {"joint": "arm", "depth": [1, 0]}})",
                            R"("places": {"p": {"joint": "arm", "mirror": 1}})", R"("places": {"p": {"joint": "arm", "stretch": 0}})",
                            R"("sets": {"s": [["a", "nowhere"]]})", R"("rules": [{"uniforms": ["BT01"]}])",
                            R"("rules": [{"wear": ["nothing"]}])", R"("rules": [{"wear": ["s"], "ranks": ["general"]}])",
                            R"("rules": [{"wear": ["s"], "unifroms": ["BT01"]}])"}) {
        std::string rest;
        for (const char* key : {"images", "places", "sets", "rules"}) {
            if (std::string(bad).find(std::string("\"") + key) != 0) {
                rest += std::string(rest.empty() ? "" : ", ") + "\"" + key + "\": ";
                rest += std::string(key) == "images"   ? R"({"a": 1})"
                        : std::string(key) == "places" ? R"({"q": {"joint": "arm"}})"
                        : std::string(key) == "sets"   ? R"({"s": [["a", "q"]]})"
                                                       : "[]";
            }
        }
        error.clear();
        if (std::string(bad).find("\"places\"") == 0) {
            rest.replace(rest.find(R"([["a", "q"]])"), 12, "[]");
        }
        EXPECT(!Parse(R"({"format": "frontline-stickers", "version": 1, )" + rest + ", " + bad + "}", file, error) && !error.empty(), "%s", bad);
    }

    // The file the game ships with, and its pictures.
    NSString* shipped = [NSString stringWithContentsOfFile:@FRONTLINE_SOURCE "/content/levels/stickers.json"
                                                  encoding:NSUTF8StringEncoding
                                                     error:nil];
    error.clear();
    EXPECT(shipped != nil && Parse(shipped.UTF8String, file, error), "stickers.json: %s", error.c_str());
    for (const Image& image : file.images) {
        NSString* path = [NSString stringWithFormat:@FRONTLINE_SOURCE "/content/stickers/%s.png", image.name.c_str()];
        EXPECT([NSFileManager.defaultManager fileExistsAtPath:path], "%s", path.UTF8String);
    }
}

}  // namespace

void TestStickers() {
    TestProjection();
    TestFile();
}
