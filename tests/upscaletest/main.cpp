// Checks the HD textures' upscaler: preparing a texture, finishing it, the file they're kept
// in, and the model and the encoder (model.mm). With a disc and its dump, every texture on it
// (disc.mm).
//   build/ninja/tests/upscaletest/frontline_upscaletest [disc folder [texture dump [upscaled folder]]]

#include "upscaletest.h"

#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>

#include "render/content_key.h"
#include "render/texture_decode.h"
#include "upscale/pack.h"
#include "upscale/prepare.h"

int g_failures;

namespace {

using namespace frontline::upscale;
namespace render = frontline::render;
namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;

// A texture of RGBA8 texels, in the console's tiles.
DiscTexture Texture(uint32_t w, uint32_t h, int scale, Edges edges,
                    const std::function<void(uint32_t, uint32_t, uint8_t*)>& texel) {
    DiscTexture t = {.format = render::kTexRGBA8, .width = w, .height = h, .scale = scale, .edges = edges};
    t.texels.resize(render::TextureLevelSize(t.format, w, h));
    for (uint32_t y = 0; y < h; y++) {
        for (uint32_t x = 0; x < w; x++) {
            uint8_t c[4] = {0, 0, 0, 255};
            texel(x, y, c);
            uint8_t* tile = &t.texels[(y / 4 * ((w + 3) / 4) + x / 4) * 64];
            const uint32_t at = (y % 4 * 4 + x % 4) * 2;
            tile[at] = c[3], tile[at + 1] = c[0], tile[32 + at] = c[1], tile[32 + at + 1] = c[2];
        }
    }
    return t;
}

// What a perfect model would give: each input texel 4 x 4 times, moved by `drift`.
std::vector<float> Model(const Prepared& t, const std::vector<float>& in, float drift) {
    const uint32_t w = t.InputWidth(), h = t.InputHeight(), k = kModelScale;
    std::vector<float> out((size_t)w * k * h * k * 3);
    for (uint32_t y = 0; y < h * k; y++) {
        for (uint32_t x = 0; x < w * k; x++) {
            for (uint32_t c = 0; c < 3; c++) {
                out[((size_t)y * w * k + x) * 3 + c] = in[((size_t)(y / k) * w + x / k) * 3 + c] + (c == 0 ? drift : 0);
            }
        }
    }
    return out;
}

Bytes Run(const Prepared& t, float drift = 0) {
    std::vector<float> in((size_t)t.InputWidth() * t.InputHeight() * 3);
    ColorInput(t, in.data());
    const std::vector<float> color = Model(t, in, drift);
    if (!t.AlphaNeedsModel()) {
        return Finish(t, color.data(), nullptr);
    }
    AlphaInput(t, in.data());
    return Finish(t, color.data(), Model(t, in, 0).data());
}

void TestEdges() {
    std::printf("past the edges\n");
    const auto across = [](uint32_t x, uint32_t, uint8_t* c) { c[0] = (uint8_t)(x * 10); };
    const struct {
        Edges edges;
        int left, right;  // the red just past each edge of 16 texels
    } kCases[] = {{Edges::kMirror, 0, 150}, {Edges::kWrap, 150, 0}, {Edges::kRepeat, 0, 150}};
    for (const auto& k : kCases) {
        const Prepared t = Prepare(Texture(16, 16, 2, k.edges, across));
        std::vector<float> in((size_t)t.InputWidth() * t.InputHeight() * 3);
        ColorInput(t, in.data());
        const float* row = &in[(size_t)12 * t.InputWidth() * 3];
        EXPECT(std::lround(row[(kPad - 1) * 3] * 255) == k.left, "%d: left %f", (int)k.edges, row[(kPad - 1) * 3] * 255);
        EXPECT(std::lround(row[(kPad + 16) * 3] * 255) == k.right, "%d: right %f", (int)k.edges, row[(kPad + 16) * 3] * 255);
        EXPECT(std::lround(row[(kPad + 5) * 3] * 255) == 50, "%d: inside %f", (int)k.edges, row[(kPad + 5) * 3] * 255);
    }
    // One narrower than the padding goes round more than once.
    const Prepared thin = Prepare(Texture(4, 64, 2, Edges::kWrap, across));
    std::vector<float> in((size_t)thin.InputWidth() * thin.InputHeight() * 3);
    ColorInput(thin, in.data());
    for (uint32_t x = 0; x < thin.InputWidth(); x++) {
        EXPECT(std::lround(in[x * 3] * 255) == (long)(x % 4) * 10, "thin, at %u: %f", x, in[x * 3] * 255);
    }
}

void TestColor() {
    std::printf("color\n");
    const auto waves = [](uint32_t x, uint32_t y, uint8_t* c) {
        c[0] = (uint8_t)(128 + 60 * std::sin(x * 0.2)), c[1] = (uint8_t)(100 + 50 * std::cos(y * 0.15)), c[2] = 90;
    };
    for (int scale : {2, 4}) {
        for (Edges edges : {Edges::kMirror, Edges::kWrap, Edges::kRepeat}) {
            const Prepared t = Prepare(Texture(64, 32, scale, edges, waves));
            EXPECT(t.alpha == Alpha::kOpaque && t.NeedsModel(), "alpha %d", (int)t.alpha);
            const Bytes plain = Run(t), drifted = Run(t, 0.05f);
            EXPECT(plain.size() == (size_t)64 * scale * 32 * scale * 4, "%zu bytes", plain.size());
            int worst = 0, moved = 0;
            for (size_t i = 0; i < plain.size(); i++) {
                const uint32_t x = (uint32_t)(i / 4) % (64 * scale) / scale, y = (uint32_t)(i / 4) / (64 * scale) / scale;
                uint8_t c[4] = {0, 0, 0, 255};
                waves(x, y, c);
                worst = std::max(worst, std::abs(plain[i] - c[i % 4]));
                moved = std::max(moved, std::abs(plain[i] - drifted[i]));
            }
            EXPECT(worst <= 1, "%dx: %d of 255 off", scale, worst);
            EXPECT(moved <= 1, "%dx: a pinkish model moves it by %d", scale, moved);
        }
    }
    // One so small that no model runs.
    const Prepared tiny = Prepare(Texture(8, 4, 4, Edges::kMirror, [](uint32_t, uint32_t, uint8_t* c) { c[1] = 200; }));
    EXPECT(!tiny.NeedsModel(), "8 x 4 needs a model");
    const Bytes out = Finish(tiny, nullptr, nullptr);
    EXPECT(out.size() == 32 * 16 * 4 && out[1] == 200 && out[0] == 0 && out[3] == 255, "%zu bytes", out.size());
}

void TestAlpha() {
    std::printf("alpha\n");
    // A gray disc on clear texels that are bright green, which must not show at its edge.
    const auto disc = [](uint32_t x, uint32_t y, uint8_t* c) {
        const bool in = std::hypot(x - 15.5, y - 15.5) < 10;
        c[0] = c[2] = in ? 80 : 0, c[1] = in ? 80 : 255, c[3] = in ? 255 : 0;
    };
    const Prepared t = Prepare(Texture(32, 32, 4, Edges::kMirror, disc));
    EXPECT(t.alpha == Alpha::kCutout && !t.AlphaNeedsModel(), "alpha %d", (int)t.alpha);
    for (size_t i = 0; i < t.solid.size(); i++) {
        EXPECT(std::lround(t.color[i * 3 + 1] * 255) == 80, "green %f under texel %zu", t.color[i * 3 + 1] * 255, i);
    }
    const Bytes out = Run(t);
    size_t solid = 0, steps = 0;
    for (size_t i = 0; i < out.size(); i += 4) {
        EXPECT(out[i + 3] == 0 || out[i + 3] == 255, "alpha %d", out[i + 3]);
        solid += out[i + 3] != 0;
    }
    for (size_t row = 1; row < 128; row++) {  // the edge moves a little at a time, not in 4s
        size_t before = 0, now = 0;
        for (size_t x = 0; x < 128; x++) {
            before += out[((row - 1) * 128 + x) * 4 + 3] != 0;
            now += out[(row * 128 + x) * 4 + 3] != 0;
        }
        steps += before != now;
    }
    size_t was = 0;
    for (float a : t.solid) {
        was += a > 0;
    }
    EXPECT(std::fabs((double)solid / (double)(was * 16) - 1) < 0.02, "%zu solid, from %zu", solid, was * 16);
    EXPECT(steps > 30, "stair steps: only %zu rows differ", steps);

    // Wires one texel wide stay whole: straight and slanted.
    for (bool slanted : {false, true}) {
        const Prepared wire = Prepare(Texture(32, 32, 2, Edges::kWrap, [&](uint32_t x, uint32_t y, uint8_t* c) {
            c[3] = x % 16 == (slanted ? y % 16 : 7) ? 255 : 0;
        }));
        const Bytes w = Run(wire);
        for (size_t row = 0; row < 64; row++) {
            size_t count = 0;
            for (size_t x = 0; x < 64; x++) {
                count += w[(row * 64 + x) * 4 + 3] != 0;
            }
            EXPECT(count >= 2, "%s wires: %zu texels in row %zu", slanted ? "slanted" : "straight", count, row);
        }
    }

    const Prepared soft = Prepare(Texture(32, 32, 4, Edges::kMirror, [](uint32_t x, uint32_t, uint8_t* c) { c[3] = (uint8_t)(x * 8); }));
    EXPECT(soft.alpha == Alpha::kSoft && soft.AlphaNeedsModel(), "alpha %d", (int)soft.alpha);
    const Bytes s = Run(soft);
    EXPECT(s[(64 * 128 + 42) * 4 + 3] == 80, "soft alpha %d", s[(64 * 128 + 42) * 4 + 3]);

    const Prepared clear = Prepare(Texture(16, 16, 4, Edges::kMirror, [](uint32_t, uint32_t, uint8_t* c) { c[0] = 9, c[3] = 0; }));
    const Bytes none = Run(clear);
    EXPECT(std::all_of(none.begin(), none.end(), [n = 0](uint8_t v) mutable { return n++ % 4 != 3 || v == 0; }), "a clear one isn't");
}

Bytes ReadFile(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return Bytes(std::istreambuf_iterator<char>(in), {});
}

void WriteFile(const fs::path& path, const Bytes& bytes, size_t size) {
    std::ofstream(path, std::ios::binary | std::ios::trunc).write(reinterpret_cast<const char*>(bytes.data()), (std::streamsize)size);
}

Bytes Data(uint64_t key) {
    Bytes data(20 + key * 7 % 50);
    for (size_t i = 0; i < data.size(); i++) {
        data[i] = (uint8_t)(key * 31 + i);
    }
    return data;
}

bool AddKeys(PackWriter* pack, std::initializer_list<uint64_t> keys) {
    std::vector<PackedTexture> textures;
    std::vector<Bytes> data;
    for (uint64_t key : keys) {
        textures.push_back({.key = key, .width = (uint16_t)(key * 4), .height = 8, .levels = 1, .format = 3});
        data.push_back(Data(key));
    }
    return pack->Add(textures, data);
}

// How many it has, each of them whole.
size_t Whole(const std::string& folder, uint32_t recipe) {
    PackReader pack;
    if (!pack.Open(folder, recipe)) {
        return 0;
    }
    size_t whole = 0;
    for (const auto& [key, t] : pack.Index()) {
        const Bytes data = Data(key);
        const bool good = t.size == data.size() && t.width == key * 4 && t.offset % 16 == 0 &&
                          std::memcmp(pack.Data(t), data.data(), data.size()) == 0 && pack.Find(key) == &t;
        EXPECT(good, "texture %llu isn't what was put in", key);
        whole += good;
    }
    EXPECT(pack.Find(999) == nullptr, "found one that isn't there");
    return whole;
}

void TestPack() {
    std::printf("the pack\n");
    std::string made = (fs::temp_directory_path() / "frontline_upscaletest.XXXXXX").string();
    if (mkdtemp(made.data()) == nullptr) {
        EXPECT(false, "no folder to write in");
        return;
    }
    const std::string folder = made + "/a/pack";
    constexpr uint32_t kRecipe = 7;
    EXPECT(Whole(folder, kRecipe) == 0, "a pack before there is one");
    {
        PackWriter pack, second;
        EXPECT(pack.Open(folder, kRecipe) && pack.Index().empty(), "can't start one");
        EXPECT(!second.Open(folder, kRecipe), "two at once");
        EXPECT(AddKeys(&pack, {1, 2, 3}) && AddKeys(&pack, {3, 4, 4}) && AddKeys(&pack, {4}), "can't add");
        EXPECT(pack.Index().size() == 4, "%zu, not 4", pack.Index().size());
        const uint64_t bytes = pack.Bytes();
        pack.Close();
        const PackInfo before = InfoOf(folder, kRecipe);
        EXPECT(before.textures == 4 && before.total == 0 && before.bytes == bytes, "%zu of %zu", before.textures, before.total);
        EXPECT(pack.Open(folder, kRecipe), "can't open it again");
        pack.SetTotal(9);
    }
    EXPECT(InfoOf(folder, kRecipe).total == 9, "of %zu", InfoOf(folder, kRecipe).total);
    EXPECT(InfoOf(folder, kRecipe + 1).total == 0 && InfoOf(made, kRecipe).textures == 0, "from another recipe, or none");
    EXPECT(Whole(folder, kRecipe) == 4, "%zu read back", Whole(folder, kRecipe));
    EXPECT(Whole(folder, kRecipe + 1) == 0, "another recipe's is used");

    // Cut off at every byte of either file, it has what was whole, and can be gone on with.
    const fs::path data = folder + "/textures.pack", records = folder + "/textures.idx";
    const Bytes allData = ReadFile(data), allRecords = ReadFile(records);
    size_t last = 0;
    for (int which = 0; which < 2; which++) {
        const Bytes& cut = which == 0 ? allRecords : allData;
        last = 0;
        for (size_t size = 0; size <= cut.size(); size++) {
            WriteFile(data, allData, which == 1 ? size : allData.size());
            WriteFile(records, allRecords, which == 0 ? size : allRecords.size());
            const size_t whole = Whole(folder, kRecipe);
            EXPECT(whole >= last, "%zu left of it, then %zu", last, whole);
            last = whole;
            PackWriter pack;
            EXPECT(pack.Open(folder, kRecipe) && pack.Index().size() == whole && AddKeys(&pack, {1, 2, 3, 4, 5}),
                   "can't go on from byte %zu", size);
            pack.Close();
            EXPECT(Whole(folder, kRecipe) == 5, "%zu after going on from byte %zu", Whole(folder, kRecipe), size);
        }
        EXPECT(last == 4, "%zu in the whole of it", last);
    }
    // A bad record in the middle: what's before it stays.
    Bytes bad = allRecords;
    bad[16 + 32 + 5] ^= 1;
    WriteFile(data, allData, allData.size());
    WriteFile(records, bad, bad.size());
    EXPECT(Whole(folder, kRecipe) == 1, "%zu before a bad record", Whole(folder, kRecipe));
    {
        PackWriter pack;
        EXPECT(pack.Open(folder, kRecipe + 1) && pack.Index().empty() && pack.Bytes() == 0, "another recipe's is kept");
    }
    DeletePack(folder);
    EXPECT(!fs::exists(folder) && fs::exists(made + "/a"), "not deleted, or too much");
    std::error_code error;
    fs::remove(made + "/a", error), fs::remove(made, error);
}

}  // namespace

int main(int argc, char** argv) {
    TestEdges();
    TestColor();
    TestAlpha();
    TestPack();
    TestModel();
    TestEncoder();
    if (argc > 1) {
        TestDisc(argv[1], argc > 2 ? argv[2] : nullptr, argc > 3 ? argv[3] : nullptr);
    }
    std::printf(g_failures == 0 ? "upscaletest: all passed\n" : "upscaletest: %d FAILED\n", g_failures);
    return g_failures != 0;
}
