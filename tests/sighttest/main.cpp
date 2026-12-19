// Checks the geometry of Rewritten's iron sights (game/weapons/SightMath.h)
// without the game:
//   build/ninja/tests/sighttest/frontline_sighttest

#include <cmath>
#include <cstdio>
#include <initializer_list>

#include "weapons/SightMath.h"

namespace {

int g_failures;

#define EXPECT(cond, ...)                      \
    do {                                       \
        if (!(cond)) {                         \
            std::printf("  FAIL %s: ", #cond); \
            std::printf(__VA_ARGS__);          \
            std::printf("\n");                 \
            g_failures++;                      \
        }                                      \
    } while (0)

using sight::Mat4;
using sight::Rigid;
using sight::Vec3;

bool Near(float a, float b, float eps = 1e-4f) { return std::fabs(a - b) <= eps; }
bool Near(Vec3 a, Vec3 b, float eps = 1e-4f) { return Near(a.x, b.x, eps) && Near(a.y, b.y, eps) && Near(a.z, b.z, eps); }

// A gun placed at the hip: turned a little on every axis and moved down and
// to the right, like the resource offsets do.
Mat4 HipPlacement() {
    Rigid r = sight::IdentityRigid();
    // About 10 degrees around an odd axis.
    Vec3 axis = sight::Normalize(Vec3{0.3f, 0.5f, 0.8f});
    float half = 0.5f * 0.17f;
    r.w = std::cos(half);
    r.x = axis.x * std::sin(half);
    r.y = axis.y * std::sin(half);
    r.z = axis.z * std::sin(half);
    r.t = {0.12f, 0.25f, -0.18f};
    return sight::ToMatrix(r);
}

void TestRoundTrip() {
    std::printf("quaternion round trip\n");
    Mat4 m = HipPlacement();
    Mat4 back = sight::ToMatrix(sight::ToRigid(m));
    for (int i = 0; i < 4; i++) {
        for (int j = 0; j < 4; j++) {
            EXPECT(Near(m.m[i][j], back.m[i][j]), "m[%d][%d] %.5f vs %.5f", i, j, m.m[i][j], back.m[i][j]);
        }
    }
    // Each branch of ToRigid: 180-degree turns about x, y and z.
    for (int axis = 0; axis < 3; axis++) {
        Mat4 flip = sight::Identity();
        for (int k = 0; k < 3; k++) {
            if (k != axis) {
                flip.m[k][k] = -1.0f;
            }
        }
        Mat4 again = sight::ToMatrix(sight::ToRigid(flip));
        for (int k = 0; k < 3; k++) {
            EXPECT(Near(flip.m[k][k], again.m[k][k]), "flip %d diag %d", axis, k);
        }
    }
}

void TestAlignment() {
    std::printf("sights line up on the eye's axis\n");
    // An M1's sights in its joint space (metres), placed at the hip.
    Vec3 rearJoint = {0.003f, -0.045f, 0.060f};
    Vec3 frontJoint = {-0.003f, 0.690f, 0.052f};
    Vec3 upJoint = {0, 0, 1};
    Mat4 hip = HipPlacement();
    Vec3 rear = sight::TransformPoint(hip, rearJoint);
    Vec3 front = sight::TransformPoint(hip, frontJoint);
    Vec3 up = sight::TransformVector(hip, upJoint);
    const float relief = 0.09f;
    Mat4 c = sight::SolveAlignment(rear, front, up, relief);
    Vec3 r2 = sight::TransformPoint(c, rear);
    Vec3 f2 = sight::TransformPoint(c, front);
    Vec3 u2 = sight::TransformVector(c, up);
    EXPECT(Near(r2, Vec3{0, relief, 0}), "rear at %.4f %.4f %.4f", r2.x, r2.y, r2.z);
    EXPECT(Near(f2.x, 0) && Near(f2.z, 0) && f2.y > r2.y, "front at %.4f %.4f %.4f", f2.x, f2.y, f2.z);
    EXPECT(Near(sight::Length(sight::Sub(f2, r2)), sight::Length(sight::Sub(front, rear))), "the gun keeps its length");
    EXPECT(u2.x * u2.x < 1e-8f && u2.z > 0.0f, "no roll: up %.4f %.4f %.4f", u2.x, u2.y, u2.z);
    // The correction is rigid: an orthonormal turn with determinant +1.
    Vec3 rx = {c.m[0][0], c.m[0][1], c.m[0][2]};
    Vec3 ry = {c.m[1][0], c.m[1][1], c.m[1][2]};
    Vec3 rz = {c.m[2][0], c.m[2][1], c.m[2][2]};
    EXPECT(Near(sight::Dot(rx, ry), 0) && Near(sight::Dot(ry, rz), 0) && Near(sight::Dot(rx, rz), 0), "orthogonal");
    EXPECT(Near(sight::Dot(sight::Cross(rx, ry), rz), 1.0f), "right-handed");

    // Both points land on the screen centre whatever the projection.
    float dx, dy;
    for (float projX : {1.0f, 1.43f, 2.6f}) {
        EXPECT(sight::ScreenOffset(f2, projX, projX * 1.33f, 1920, 1080, &dx, &dy) && Near(dx, 0, 1e-3f) &&
                   Near(dy, 0, 1e-3f),
               "front off centre by %.4f %.4f px", dx, dy);
    }
    // A point off the axis does show its offset.
    EXPECT(sight::ScreenOffset(Vec3{0.01f, 1.0f, 0}, 1.0f, 1.0f, 1000, 1000, &dx, &dy) && Near(dx, 5.0f),
           "offset %.3f", dx);
    EXPECT(!sight::ScreenOffset(Vec3{0, -1.0f, 0}, 1.0f, 1.0f, 1000, 1000, &dx, &dy), "behind the eye");
}

void TestBlend() {
    std::printf("raising blends from the hip to the sights\n");
    Mat4 hip = HipPlacement();
    Vec3 rear = sight::TransformPoint(hip, Vec3{0, 0, 0.05f});
    Vec3 front = sight::TransformPoint(hip, Vec3{0, 0.7f, 0.05f});
    Rigid c = sight::ToRigid(sight::SolveAlignment(rear, front, sight::TransformVector(hip, Vec3{0, 0, 1}), 0.08f));
    Rigid none = sight::IdentityRigid();
    Mat4 at0 = sight::ToMatrix(sight::Blend(none, c, 0.0f));
    Mat4 at1 = sight::ToMatrix(sight::Blend(none, c, 1.0f));
    Mat4 full = sight::ToMatrix(c);
    EXPECT(Near(sight::TransformPoint(at0, rear), rear), "t = 0 leaves the gun at the hip");
    EXPECT(Near(sight::TransformPoint(at1, rear), sight::TransformPoint(full, rear)), "t = 1 is the sights");
    // Halfway the rear sight is somewhere between, and the move is smooth.
    Vec3 prev = rear;
    float longest = 0.0f;
    for (int i = 1; i <= 20; i++) {
        Vec3 p = sight::TransformPoint(sight::ToMatrix(sight::Blend(none, c, i / 20.0f)), rear);
        float step = sight::Length(sight::Sub(p, prev));
        longest = step > longest ? step : longest;
        prev = p;
    }
    float whole = sight::Length(sight::Sub(sight::TransformPoint(full, rear), rear));
    EXPECT(longest < 0.2f * whole + 1e-4f, "longest step %.4f of %.4f", longest, whole);
    EXPECT(Near(sight::Ease(0), 0) && Near(sight::Ease(1), 1) && Near(sight::Ease(0.5f), 0.5f), "ease ends");
    EXPECT(sight::Ease(-1) == 0 && sight::Ease(2) == 1, "ease clamps");
    EXPECT(Near(sight::Follow(0.1f, 0), 1) && sight::Follow(1.0f / 60, 0.09f) > 0.1f &&
               sight::Follow(1.0f / 60, 0.09f) < 0.25f,
           "follow %.3f", sight::Follow(1.0f / 60, 0.09f));
}

void TestTurnAbout() {
    std::printf("breathing turns about the rear sight\n");
    Vec3 pivot = {0, 0.2f, 0};
    Mat4 t = sight::TurnAbout(pivot, 0.01f, 0.02f);
    EXPECT(Near(sight::TransformPoint(t, pivot), pivot), "the pivot stays");
    // A point ahead of the pivot rises with pitch and goes left with yaw.
    Vec3 ahead = sight::TransformPoint(sight::TurnAbout(pivot, 0.01f, 0), Vec3{0, 0.7f, 0});
    EXPECT(ahead.z > 0.0f && Near(ahead.z, 0.5f * std::sin(0.01f), 1e-5f), "pitch: z %.6f", ahead.z);
    ahead = sight::TransformPoint(sight::TurnAbout(pivot, 0, 0.02f), Vec3{0, 0.7f, 0});
    EXPECT(ahead.x < 0.0f && Near(ahead.x, -0.5f * std::sin(0.02f), 1e-5f), "yaw: x %.6f", ahead.x);
    // Rigid: lengths kept.
    Vec3 a = sight::TransformPoint(t, Vec3{0.1f, 0.5f, -0.05f});
    Vec3 b = sight::TransformPoint(t, Vec3{-0.2f, 0.9f, 0.3f});
    EXPECT(Near(sight::Length(sight::Sub(a, b)), sight::Length(Vec3{0.3f, -0.4f, -0.35f})), "rigid");
}

void TestZoom() {
    std::printf("the original zoom as a magnification\n");
    // At the original 35-degree view, the original angles come back.
    EXPECT(Near(sight::AimHalfAngle(35, 27), 27, 1e-3f), "27 -> %.4f", sight::AimHalfAngle(35, 27));
    EXPECT(Near(sight::AimHalfAngle(35, 18), 18, 1e-3f), "18 -> %.4f", sight::AimHalfAngle(35, 18));
    // A wider view keeps the magnification: tan ratios match.
    const float kRad = 0.017453292f;
    float wide = sight::AimHalfAngle(50, 27);
    EXPECT(Near(std::tan(50 * kRad) / std::tan(wide * kRad), std::tan(35 * kRad) / std::tan(27 * kRad), 1e-4f),
           "50 -> %.3f", wide);
    // 35 (the Bazooka) and 0 (no zoom) leave the view alone.
    EXPECT(sight::AimHalfAngle(50, 35) == 50 && sight::AimHalfAngle(50, 0) == 50, "no zoom");
}

}  // namespace

int main() {
    TestRoundTrip();
    TestAlignment();
    TestBlend();
    TestTurnAbout();
    TestZoom();
    if (g_failures != 0) {
        std::printf("%d failed\n", g_failures);
        return 1;
    }
    std::printf("all passed\n");
    return 0;
}
