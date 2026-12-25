// What shines: its file and masks (platform/src/shine_file.h).

#include <cstdint>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "scenetest.h"
#include "shine_file.h"

using namespace frontline;

static void TestShineFile() {
    std::printf("what shines: the file\n");
    const std::string head = R"({"kinds": {"glass": {"share": 0.25, "rim": 0.75, "cover": 0.5}}, "textures": {)";
    shine::File file;
    std::string error;
    EXPECT(shine::Parse(head + R"("0123456789abcdef": {"what": "A pane", "kind": "glass", "share": 0.5, "only": "gray",
                                  "areas": [[0, 0.5, 0.25, 1]], "always": [[0.5, 0, 1, 1]]}}})", file, error), "%s", error.c_str());
    const auto at = file.textures.find(0x0123456789abcdefull);
    EXPECT(at != file.textures.end(), "by its key");
    if (at != file.textures.end()) {
        const shine::Texture& t = at->second;
        EXPECT(t.look.share == 0.5f && t.look.rim == 0.75f && t.look.cover == 0.5f && t.look.blur == shine::Look().blur,
               "its own share, the kind's rest, and the usual");
        EXPECT(t.gray && t.areas.size() == 1 && t.areas[0].x1 == 0.25f && t.always.size() == 1 && t.what == "A pane", "where");
    }
    for (const char* bad : {R"("0123456789abcdef": {"kind": "wood"})", R"("0123456789abcdef": {})", R"("0123": {"kind": "glass"})",
                            R"("0123456789abcdeg": {"kind": "glass"})", R"("0123456789abcdef": {"kind": "glass", "share": 2})",
                            R"("0123456789abcdef": {"kind": "glass", "areas": [[0.5, 0, 0.2, 1]]})",
                            R"("0123456789abcdef": {"kind": "glass", "only": "red"})",
                            R"("0123456789abcdef": {"kind": "glass", "shine": 1})", R"("0123456789abcdef": 3)"}) {
        error.clear();
        EXPECT(!shine::Parse(head + bad + "}}", file, error) && !error.empty(), "%s", bad);
    }
    std::ifstream ours(FRONTLINE_SOURCE "/content/levels/shine.json");
    std::stringstream text;
    text << ours.rdbuf();
    error.clear();
    EXPECT(shine::Parse(text.str(), file, error) && file.textures.size() > 100, "content/levels/shine.json: %s", error.c_str());
    EXPECT(shine::Format(file) == text.str(), "it's written back as it was, to the letter");
}

// What the editor does to it (editor/editor_shine.mm).
static void TestShineEdits() {
    std::printf("what shines: changed and written back\n");
    const std::string text = R"({"kinds": {"steel": {"share": 0.2, "blur": 0.5}, "brass": {"share": 0.3}}, "textures": {
        "ffffffffffffffff": {"kind": "steel"}, "0000000000000001": {"what": "One", "kind": "steel", "blur": 0.1, "only": "gray"},
        "8000000000000000": {"kind": "brass", "areas": [[0, 0, 0.5, 1], [0.547, 0.313, 0.75, 1]]}}})";
    shine::File file, again;
    std::string error;
    EXPECT(shine::Parse(text, file, error), "%s", error.c_str());
    EXPECT(file.kindOrder == (std::vector<std::string>{"steel", "brass"}), "the kinds in the file's order, not the alphabet's");
    shine::Texture &last = file.textures[~0ull], &one = file.textures[1], &brass = file.textures[1ull << 63];
    EXPECT(last.order < one.order && one.order < brass.order, "and the textures: %d %d %d", last.order, one.order, brass.order);

    // A kind's change is all of its own's, but for what they have of their own.
    file.kinds["steel"].blur = 0.75f;
    file.kinds["steel"].share = 0.4f;
    for (auto& [key, t] : file.textures) {
        shine::Resolve(file, t);
    }
    EXPECT(last.look.blur == 0.75f && last.look.share == 0.4f, "the kind's");
    EXPECT(one.look.blur == 0.1f && one.look.share == 0.4f, "its own blur, the kind's share");
    EXPECT(brass.look.share == 0.3f, "another kind's isn't changed");
    one.own = 0;
    shine::Resolve(file, one);
    EXPECT(one.look.blur == 0.75f, "given up, it's the kind's again");
    one.own = 1;
    one.look.share = 0.123f;
    one.what = R"(A "quoted" \ name)";

    const std::string written = shine::Format(file);
    EXPECT(shine::Parse(written, again, error), "%s", error.c_str());
    EXPECT(shine::Format(again) == written, "it reads back the same");
    const shine::Texture& back = again.textures[1];
    EXPECT(back.what == one.what && back.own == 1 && back.look.share == 0.123f && back.look.blur == 0.75f && back.gray,
           "all of it: %s", back.what.c_str());
    EXPECT(again.textures[1ull << 63].areas.size() == 2, "with its places");

    // Which changes need a new mask.
    shine::Texture other = brass;
    other.look.share = 0.9f;
    EXPECT(shine::SameMask(brass, other), "not how strong it is");
    other.areas[0].x1 = 0.6f;
    EXPECT(!shine::SameMask(brass, other), "but where");
    other = brass;
    other.look.dark = 0.5f;
    EXPECT(!shine::SameMask(brass, other), "and the dark parts");
}

static void TestShineMask() {
    std::printf("what shines: the masks\n");
    // Steel, wood, black, steel; twice.
    const std::vector<uint8_t> rgba = {120, 124, 130, 255, 120, 70, 45, 255, 4, 4, 5, 255, 120, 124, 130, 255,
                                       120, 124, 130, 255, 120, 70, 45, 255, 4, 4, 5, 255, 120, 124, 130, 255};
    shine::Texture t;
    EXPECT(shine::MaskOf(t, rgba.data(), 4, 2) == std::vector<uint8_t>(8, 255), "all of it");
    t.gray = true;
    std::vector<uint8_t> mask = shine::MaskOf(t, rgba.data(), 4, 2);
    EXPECT(mask[0] == 255 && mask[1] == 0 && mask[2] == 255 && mask[7] == 255, "not the wood");
    t.look.dark = 0.0f;
    EXPECT(shine::MaskOf(t, rgba.data(), 4, 2)[2] == 0, "nor the gaps");
    t.areas = {{0.0f, 0.5f, 0.125f, 1.0f}};
    t.always = {{0.25f, 0.0f, 0.5f, 0.5f}};
    mask = shine::MaskOf(t, rgba.data(), 4, 2);
    EXPECT((mask == std::vector<uint8_t>{0, 255, 0, 0, 128, 0, 0, 0}), "half a texel, and the lens: %d %d %d", mask[0], mask[1], mask[4]);
}

void TestShine() {
    TestShineFile();
    TestShineEdits();
    TestShineMask();
}
