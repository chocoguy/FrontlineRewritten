// Checks the renderer's plain math (platform/src/render/) without the
// game (the particles' on the GPU):
//   build/ninja/tests/scenetest/frontline_scenetest

#include <cstdint>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "guns_file.h"
#include "render/geometry.h"
#include "scenetest.h"

int g_failures;

namespace {

void TestTriangles() {
    std::printf("triangles of a draw\n");
    using List = std::vector<uint32_t>;
    auto of = [](uint32_t op, uint32_t count) {
        List out;
        EXPECT(frontline::render::Triangles(op, count, 10, &out), "%#x isn't triangles", op);
        return out;
    };
    EXPECT((of(0x91, 7) == List{10, 11, 12, 13, 14, 15}), "triangles, one left over");
    // Every other triangle of a strip has its first two corners swapped, to face the same way.
    EXPECT((of(0x99, 5) == List{10, 11, 12, 12, 11, 13, 12, 13, 14}), "a strip");
    EXPECT((of(0xA0, 4) == List{10, 11, 12, 10, 12, 13}), "a fan");
    EXPECT((of(0x80, 4) == List{10, 11, 12, 10, 12, 13}), "quads");
    EXPECT(of(0x98, 2).empty() && of(0x98, 0).empty(), "too few corners");
    List none;
    EXPECT(!frontline::render::Triangles(0xA8, 2, 0, &none) && none.empty(), "lines");
}

void TestSkin() {
    std::printf("a character's part\n");
    using namespace frontline::render;
    // Three positions, two normals, two coordinates, big-endian.
    const uint8_t positions[] = {0, 1, 0, 2, 0, 3, 0, 4, 0, 5, 0, 6, 0xFF, 0xFF, 0x80, 0, 0x40, 0};
    const uint8_t normals[] = {0x40, 0, 0, 0, 0, 0, 0, 0, 0x40, 0, 0, 0};
    const uint8_t coords[] = {0x20, 0, 0x10, 0, 0, 7, 0, 8};
    // A vertex: the matrix slot's row, then its position's, normal's and coordinate's indices.
    const uint8_t first[] = {0x91, 0, 3, 0, 0, 0, 0, 0, 0, 0, 3, 0, 1, 0, 1, 0, 1, 27, 0, 2, 0, 0, 0, 1, 0, 0, 0};
    const uint8_t second[] = {0x91, 0, 3, 0, 0, 1, 0, 0, 0, 0, 3, 0, 1, 0, 0, 0, 0, 3, 0, 1, 0, 0, 0, 0};
    const uint8_t bones[] = {5, 6, 0, 0, 0, 0, 0, 0, 0, 42};
    const uint8_t later[] = {9};
    const SkinList lists[] = {{first, sizeof(first), bones, 10}, {second, sizeof(second), later, 1}};
    std::vector<SkinVertex> v;
    std::vector<uint32_t> indices;
    EXPECT(DecodeSkin(lists, 2, positions, normals, coords, &v, &indices), "not understood");
    if (v.size() != 6 || indices.size() != 6) {
        EXPECT(false, "%zu vertices, %zu indices", v.size(), indices.size());
        return;
    }
    EXPECT(indices[3] == 3, "the second list starts at %u", indices[3]);
    EXPECT(v[0].bone == 5 && v[1].bone == 6 && v[2].bone == 42, "bones %u %u %u", v[0].bone, v[1].bone, v[2].bone);
    // The second list sets the first slot only: the next keeps its bone.
    EXPECT(v[3].bone == 9 && v[4].bone == 6, "then %u %u", v[3].bone, v[4].bone);
    EXPECT(v[2].pos[0] == -1 && v[2].pos[1] == -32768 && v[2].pos[2] == 16384, "%d %d %d", v[2].pos[0], v[2].pos[1],
           v[2].pos[2]);
    EXPECT(v[1].nrm[1] == 16384 && v[1].st[0] == 7 && v[0].st[1] == 4096, "normals and coordinates");

    // A list that ends in the middle of a draw.
    const SkinList cut = {first, 20, bones, 10};
    v.clear(), indices.clear();
    EXPECT(!DecodeSkin(&cut, 1, positions, normals, coords, &v, &indices), "a cut list");
}

// Places compose as points do: through the world, then the view.
void TestHang() {
    std::printf("a prop in the hands\n");
    using namespace frontline::render;
    // Two triangles that share an edge, one apart, and an empty one that joins them.
    const float positions[] = {0, 0, 0, 1, 0, 0, 0, 1, 0, 1, 0, 0, 0, 1, 0, 1, 1, 0, 0, 0, 1, 0.5f, 0, 1, 0, 0.5f, 1};
    RigidVertex vertices[9] = {};
    for (RigidVertex& v : vertices) {
        v.nrm[2] = 64;
    }
    vertices[0].st[0] = 3.0f;
    vertices[1].st[1] = -0.5f;
    const uint32_t indices[] = {0, 1, 2, 3, 5, 4, 5, 5, 6, 6, 7, 8};
    const std::vector<Hold> holds = {{{-1, -1, 0.5f}, {1, 1, 2}, {0, 0.25f, -1}, 7}, {{-9, -9, -9}, {9, 9, 9}, {0, 0, 0}, 2}};
    std::vector<SkinVertex> v;
    std::vector<uint32_t> i;
    Hang(positions, vertices, 9, indices, 12, holds, &v, &i);
    EXPECT(v.size() == 9 && i.size() == 9, "%zu vertices, %zu indices", v.size(), i.size());
    if (v.size() != 9) {
        return;
    }
    EXPECT(v[0].bone == 2 && v[5].bone == 2 && v[6].bone == 7 && v[8].bone == 7, "bones");
    EXPECT(v[7].pos[0] == 8192 && v[7].pos[1] == 4096 && v[7].pos[2] == 0, "moved to %d %d %d", v[7].pos[0], v[7].pos[1],
           v[7].pos[2]);
    EXPECT(v[0].nrm[2] == 16384, "normal %d", v[0].nrm[2]);
    EXPECT(v[0].stShift == 1 && v[0].st[0] == 24576 && v[1].st[1] == -4096, "coordinates %d, %d %d", v[0].stShift,
           v[0].st[0], v[1].st[1]);
    // What's in no box is left out: half of it won't do.
    v.clear();
    i.clear();
    Hang(positions, vertices, 9, indices, 12, {{{-1, -1, -1}, {0.75f, 1, 2}, {0, 0, 0}, 1}}, &v, &i);
    EXPECT(v.size() == 3 && v[0].pos[2] == 16384, "%zu vertices in the box", v.size());
}

void TestPropSticker() {
    std::printf("a sticker on a prop\n");
    using namespace frontline::render;
    // A box's front (toward -y) and its lid, 2 wide and 1 high, two triangles each.
    const float positions[] = {-1, 0, 0, 1, 0, 0, 1, 0, 1, -1, 0, 1, -1, 0, 1, 1, 0, 1, 1, 1, 1, -1, 1, 1};
    RigidVertex vertices[8] = {};
    for (int v = 0; v < 8; v++) {
        vertices[v].nrm[v < 4 ? 1 : 2] = v < 4 ? -64 : 64;
        vertices[v].color[3] = 9;
    }
    const uint32_t indices[] = {0, 1, 2, 0, 2, 3, 4, 5, 6, 4, 6, 7};
    const float still[3][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};
    const float at[3] = {0, 0, 0.5f}, face[3] = {0, -1, 0}, up[3] = {0, 0, 1};
    StickerFrame frame = FrameAt(still, at, face, up);
    frame.width = 1.0f;
    frame.height = 0.5f;
    frame.depth[0] = -0.02f;
    frame.depth[1] = 0.02f;
    std::vector<float> where;
    std::vector<RigidVertex> v;
    std::vector<uint32_t> i;
    ProjectSticker(frame, positions, vertices, indices, 12, &where, &v, &i);
    EXPECT(v.size() == 6 && i.size() == 6 && where.size() == 18, "%zu vertices, not the front's 6", v.size());
    if (v.size() != 6) {
        return;
    }
    // The first corner is the box's lower left, seen from the front: half a picture out.
    EXPECT(where[0] == -1.0f && where[2] == 0.0f, "moved to %f %f", where[0], where[2]);
    EXPECT(std::fabs(v[0].st[0] + 0.5f) < 1e-6f && std::fabs(v[0].st[1] - 1.5f) < 1e-6f, "at %f %f", v[0].st[0], v[0].st[1]);
    EXPECT(std::fabs(v[2].st[0] - 1.5f) < 1e-6f && std::fabs(v[2].st[1] + 0.5f) < 1e-6f, "at %f %f", v[2].st[0], v[2].st[1]);
    EXPECT(v[0].nrm[1] == -64 && v[0].color[3] == 9, "the rest isn't the prop's");
}

void TestCrates() {
    std::printf("guns.json's crates\n");
    using frontline::guns::WithCrates;
    std::string text;
    if (FILE* file = std::fopen(FRONTLINE_SOURCE "/content/levels/guns.json", "rb")) {
        char part[4096];
        for (size_t n; (n = std::fread(part, 1, sizeof(part), file)) > 0;) {
            text.append(part, n);
        }
        std::fclose(file);
    }
    const std::vector<NativeCrate> two = {{{1.5f, -2.25f, 3.0f}, 90.0f}, {{4.0f, 5.0f, -6.5f}, -15.0f}};
    const std::string now = WithCrates(text, 2, 3, two);
    const std::string list = "\"crates\": [{\"at\": [1.50, -2.25, 3.00], \"yaw\": 90},\n"
                             "                  {\"at\": [4.00, 5.00, -6.50], \"yaw\": -15}] }";
    const size_t at = now.find(list);
    EXPECT(at != std::string::npos && at > now.find("\"2_3\"") && at < now.find("\"3_1\""), "not in 2_3");
    // All else is as it was: put the others back, and it's the file again.
    EXPECT(now.substr(0, now.find("\"2_3\"")) == text.substr(0, text.find("\"2_3\"")), "what's before changed");
    EXPECT(now.substr(now.find("\"3_1\"")) == text.substr(text.find("\"3_1\"")), "what's after changed");
    // One that has none, and back; and stages that aren't there.
    const std::string none = WithCrates(now, 2, 3, {});
    EXPECT(none.find("\"crates\": [] }") != std::string::npos && WithCrates(none, 2, 3, two) == now, "emptied and filled");
    EXPECT(WithCrates(text, 9, 9, two).empty() && WithCrates("{\n    \"1_1\": {},\n    \"1_2\": {\"crates\": []}", 1, 1, two).empty(),
           "a stage without them");
}

void TestCompose() {
    std::printf("places seen from a view\n");
    using namespace frontline::render;
    auto random = [](float size) { return ((float)std::rand() / (float)RAND_MAX - 0.5f) * size; };
    float worst = 0.0f;
    for (int n = 0; n < 1000; n++) {
        // The game's rows are right, front, up, position; the view's columns are.
        float world[4][4], view[3][4], bone[3][4], seen[3][4], both[3][4];
        for (int r = 0; r < 4; r++) {
            for (int c = 0; c < 4; c++) {
                world[r][c] = c == 3 ? (r == 3 ? 1.0f : 0.0f) : random(r == 3 ? 100.0f : 2.0f);
            }
        }
        for (int r = 0; r < 3; r++) {
            for (int c = 0; c < 4; c++) {
                view[r][c] = random(c == 3 ? 100.0f : 2.0f);
                bone[r][c] = random(2.0f);
            }
        }
        Compose(world, view, seen);
        ComposeBone(bone, seen, both);
        const float p[3] = {random(2.0f), random(2.0f), random(2.0f)};
        float a[3], b[3];
        for (int r = 0; r < 3; r++) {
            a[r] = bone[r][0] * p[0] + bone[r][1] * p[1] + bone[r][2] * p[2] + bone[r][3];
        }
        for (int c = 0; c < 3; c++) {
            b[c] = world[0][c] * a[0] + world[1][c] * a[1] + world[2][c] * a[2] + world[3][c];
        }
        for (int r = 0; r < 3; r++) {
            const float want = view[r][0] * b[0] + view[r][1] * b[1] + view[r][2] * b[2] + view[r][3];
            const float got = both[r][0] * p[0] + both[r][1] * p[1] + both[r][2] * p[2] + both[r][3];
            worst = std::fmax(worst, std::fabs(want - got));
        }
    }
    EXPECT(worst < 0.001f, "off by up to %f", worst);
}

}  // namespace

// From one frame's eye space to the last's, and what's a cut.
void TestBetween() {
    std::printf("between two views\n");
    using namespace frontline::render;
    // A camera at `at`, turned by `angle` about the world's up.
    auto camera = [](float angle, const float (&at)[3], float (&view)[3][4]) {
        const float c = std::cos(angle), s = std::sin(angle);
        const float rows[3][3] = {{c, s, 0}, {0, 0, 1}, {s, -c, 0}};  // right, up, back
        for (int r = 0; r < 3; r++) {
            for (int i = 0; i < 3; i++) {
                view[r][i] = rows[r][i];
            }
            view[r][3] = -(rows[r][0] * at[0] + rows[r][1] * at[1] + rows[r][2] * at[2]);
        }
    };
    auto seen = [](const float (&view)[3][4], const float (&p)[3], float (&out)[3]) {
        for (int r = 0; r < 3; r++) {
            out[r] = (float)((double)view[r][0] * p[0] + (double)view[r][1] * p[1] + (double)view[r][2] * p[2] + view[r][3]);
        }
    };
    float now[3][4], last[3][4], step[3][4];
    camera(0.71f, {312.5f, -147.25f, 12.0f}, now);
    camera(0.70f, {312.4f, -147.20f, 12.0f}, last);
    Between(now, last, step);
    float worst = 0;
    for (int i = 0; i < 100; i++) {
        const float p[3] = {300.0f + i % 7 * 5, -160.0f + i % 11 * 3, 8.0f + i % 5};
        float a[3], b[3];
        seen(now, p, a);
        seen(last, p, b);
        for (int r = 0; r < 3; r++) {
            const float there = step[r][0] * a[0] + step[r][1] * a[1] + step[r][2] * a[2] + step[r][3];
            worst = std::max(worst, std::fabs(there - b[r]));
        }
    }
    EXPECT(worst < 2e-4f, "a place seen now is found where it was seen in the last frame");
    Between(now, now, step);
    float off = 0;
    for (int r = 0; r < 3; r++) {
        for (int i = 0; i < 4; i++) {
            off = std::max(off, std::fabs(step[r][i] - (r == i ? 1.0f : 0.0f)));
        }
    }
    EXPECT(off < 1e-6f, "a view that stands still doesn't move");
    EXPECT(!IsCut(last, now), "a step isn't a cut");
    camera(1.40f, {312.5f, -147.25f, 12.0f}, last);
    EXPECT(!IsCut(last, now), "a quick turn isn't a cut");
    camera(3.80f, {312.5f, -147.25f, 12.0f}, last);
    EXPECT(IsCut(last, now), "turning right round is a cut");
    camera(0.71f, {319.0f, -147.25f, 12.0f}, last);
    EXPECT(IsCut(last, now), "jumping away is a cut");
}

int main() {
    TestTriangles();
    TestSkin();
    TestHang();
    TestPropSticker();
    TestCrates();
    TestCompose();
    TestBetween();
    TestParticles();
    TestCover();
    TestWater();
    TestShine();
    TestRays();
    TestEffects();
    TestStickers();
    TestModels();
    TestHdr();
    std::printf(g_failures == 0 ? "all passed\n" : "%d failed\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
