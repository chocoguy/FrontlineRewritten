// Checks the renderer's plain math (platform/src/render/) without the
// game (the particles' on the GPU):
//   build/ninja/tests/scenetest/frontline_scenetest

#include <cstdint>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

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
    TestCompose();
    TestBetween();
    TestParticles();
    TestCover();
    TestWater();
    TestEffects();
    TestStickers();
    TestModels();
    std::printf(g_failures == 0 ? "all passed\n" : "%d failed\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
