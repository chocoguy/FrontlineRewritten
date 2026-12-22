// Checks the scene renderer's plain math (platform/src/render/) without the
// game (the particles' on the GPU):
//   build/ninja/tests/scenetest/frontline_scenetest

#include <cstdint>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "render/compare.h"
#include "render/geometry.h"
#include "scenetest.h"

int g_failures;

namespace {

using frontline::render::Comparer;
using frontline::render::Difference;

constexpr uint32_t kWidth = 64, kHeight = 48;

struct Picture {
    std::vector<uint8_t> rgba = std::vector<uint8_t>(kWidth * kHeight * 4, 100);

    void Set(uint32_t x, uint32_t y, int by) { rgba[(y * kWidth + x) * 4 + 1] = (uint8_t)(100 + by); }
    void Fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, int by) {
        for (uint32_t j = y; j < y + h; j++) {
            for (uint32_t i = x; i < x + w; i++) {
                Set(i, j, by);
            }
        }
    }
};

Difference Against(const Picture& changed) {
    static Comparer comparer;  // (kept, as the renderer keeps it)
    const Picture same;
    return comparer.Compare(same.rgba.data(), changed.rgba.data(), kWidth, kHeight);
}

void TestCompare() {
    std::printf("comparing pictures\n");
    Difference d = Against(Picture());
    EXPECT(d.differ == 0 && d.clusters == 0, "%u differ, %u clusters", d.differ, d.clusters);

    // An edge that flipped: any length, one pixel thick, straight or not.
    Picture edge;
    edge.Fill(0, 10, kWidth, 1, 80);
    edge.Fill(5, 20, 1, 20, 80);
    for (uint32_t i = 0; i < 12; i++) {
        edge.Set(20 + i, 20 + i, 80);
    }
    d = Against(edge);
    EXPECT(d.off == kWidth + 20 + 12, "%u off", d.off);
    EXPECT(d.clusters == 0, "%u clusters in edges", d.clusters);

    // Small differences don't make clusters, however many.
    Picture faint;
    faint.Fill(0, 0, kWidth, kHeight, (int)frontline::render::kOff);
    d = Against(faint);
    EXPECT(d.differ == kWidth * kHeight && d.off == 0 && d.clusters == 0, "%u differ, %u off, %u clusters", d.differ,
           d.off, d.clusters);

    // Two patches, one in the last corner, and an edge leading out of one.
    Picture patches;
    patches.Fill(4, 4, 6, 5, -50);
    patches.Fill(10, 6, 20, 1, 50);
    patches.Fill(kWidth - 3, kHeight - 2, 3, 2, 50);
    d = Against(patches);
    EXPECT(d.clusters == 2, "%u clusters", d.clusters);
    EXPECT(d.clustered == 36 && d.largest == 30, "%u in clusters, %u in the largest", d.clustered, d.largest);
    EXPECT(d.left == 4 && d.top == 4 && d.right == 9 && d.bottom == 8, "from %u,%u to %u,%u", d.left, d.top, d.right,
           d.bottom);
    EXPECT(d.most == 50, "by up to %u", d.most);

    // Alpha isn't part of the picture.
    Picture alpha;
    for (uint32_t i = 0; i < kWidth * kHeight; i++) {
        alpha.rgba[i * 4 + 3] = 0;
    }
    d = Against(alpha);
    EXPECT(d.differ == 0, "%u differ in alpha alone", d.differ);
}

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
    std::vector<uint32_t> indices, ends;
    EXPECT(DecodeSkin(lists, 2, positions, normals, coords, &v, &indices, &ends), "not understood");
    if (v.size() != 6 || indices.size() != 6 || ends.size() != 2) {
        EXPECT(false, "%zu vertices, %zu indices, %zu lists", v.size(), indices.size(), ends.size());
        return;
    }
    EXPECT(ends[0] == 3 && ends[1] == 6 && indices[3] == 3, "lists end at %u and %u", ends[0], ends[1]);
    EXPECT(v[0].bone == 5 && v[1].bone == 6 && v[2].bone == 42, "bones %u %u %u", v[0].bone, v[1].bone, v[2].bone);
    // The second list sets the first slot only: the next keeps its bone.
    EXPECT(v[3].bone == 9 && v[4].bone == 6, "then %u %u", v[3].bone, v[4].bone);
    EXPECT(v[2].pos[0] == -1 && v[2].pos[1] == -32768 && v[2].pos[2] == 16384, "%d %d %d", v[2].pos[0], v[2].pos[1],
           v[2].pos[2]);
    EXPECT(v[1].nrm[1] == 16384 && v[1].st[0] == 7 && v[0].st[1] == 4096, "normals and coordinates");

    // A list that ends in the middle of a draw.
    const SkinList cut = {first, 20, bones, 10};
    v.clear(), indices.clear(), ends.clear();
    EXPECT(!DecodeSkin(&cut, 1, positions, normals, coords, &v, &indices, &ends), "a cut list");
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

int main() {
    TestCompare();
    TestTriangles();
    TestSkin();
    TestCompose();
    TestParticles();
    TestCover();
    std::printf(g_failures == 0 ? "all passed\n" : "%d failed\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
