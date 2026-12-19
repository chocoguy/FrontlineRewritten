// The geometry of Rewritten's iron sights (weapons/IronSights.h), kept free of
// the game so tests/sighttest can check it on its own.
//
// Matrices are laid out as the game's CMatrix: 4x4 floats, row-major, rows
// right, front, up and position, applied to row vectors (p' = p * M). In the
// eye's space +x is right, +y forward (where the eye looks) and +z up.
//
// The gun is placed as local * eye * world (UpdateWeaponTransforms). Iron
// sights put a correction C between local and eye: a rigid move, in the
// eye's space, that turns the gun so the line from its rear sight to its
// front sight runs straight ahead, and moves it so that line passes through
// the eye with the rear sight `relief` in front of it.
#ifndef FRONTLINE_SIGHT_MATH_H
#define FRONTLINE_SIGHT_MATH_H

#include <cmath>

namespace sight {

struct Vec3 {
    float x, y, z;
};

struct Mat4 {
    float m[4][4];
};

// A rotation as a unit quaternion (w, x, y, z), with a translation: a rigid
// move that blends well.
struct Rigid {
    float w, x, y, z;
    Vec3 t;
};

inline Vec3 Sub(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 Add(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 Scale(Vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float Dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 Cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float Length(Vec3 a) { return std::sqrt(Dot(a, a)); }
inline Vec3 Normalize(Vec3 a) {
    float l = Length(a);
    return l > 1e-12f ? Scale(a, 1.0f / l) : Vec3{0, 0, 0};
}

inline Mat4 Identity() {
    Mat4 r = {};
    r.m[0][0] = r.m[1][1] = r.m[2][2] = r.m[3][3] = 1.0f;
    return r;
}

// a then b: p * a * b.
inline Mat4 Multiply(const Mat4& a, const Mat4& b) {
    Mat4 r;
    for (int i = 0; i < 4; i++) {
        for (int j = 0; j < 4; j++) {
            r.m[i][j] = a.m[i][0] * b.m[0][j] + a.m[i][1] * b.m[1][j] + a.m[i][2] * b.m[2][j] + a.m[i][3] * b.m[3][j];
        }
    }
    return r;
}

// A point through an affine matrix (p * M, w = 1).
inline Vec3 TransformPoint(const Mat4& a, Vec3 p) {
    return {p.x * a.m[0][0] + p.y * a.m[1][0] + p.z * a.m[2][0] + a.m[3][0],
            p.x * a.m[0][1] + p.y * a.m[1][1] + p.z * a.m[2][1] + a.m[3][1],
            p.x * a.m[0][2] + p.y * a.m[1][2] + p.z * a.m[2][2] + a.m[3][2]};
}

// A direction through an affine matrix (no translation).
inline Vec3 TransformVector(const Mat4& a, Vec3 v) {
    return {v.x * a.m[0][0] + v.y * a.m[1][0] + v.z * a.m[2][0], v.x * a.m[0][1] + v.y * a.m[1][1] + v.z * a.m[2][1],
            v.x * a.m[0][2] + v.y * a.m[1][2] + v.z * a.m[2][2]};
}

// The inverse of a rigid move (a turn and a shift, no scale).
inline Mat4 InverseRigid(const Mat4& a) {
    Mat4 r = Identity();
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            r.m[i][j] = a.m[j][i];
        }
    }
    for (int j = 0; j < 3; j++) {
        r.m[3][j] = -(a.m[3][0] * r.m[0][j] + a.m[3][1] * r.m[1][j] + a.m[3][2] * r.m[2][j]);
    }
    return r;
}

// The rotation's quaternion, from the upper 3x3 of `a` (orthonormal).
inline Rigid ToRigid(const Mat4& a) {
    // Row vectors: the matrix is the transpose of the column-vector one, so
    // the column-vector formulas read m[j][i] for their (i, j).
    float m00 = a.m[0][0], m11 = a.m[1][1], m22 = a.m[2][2];
    float m01 = a.m[1][0], m10 = a.m[0][1];
    float m02 = a.m[2][0], m20 = a.m[0][2];
    float m12 = a.m[2][1], m21 = a.m[1][2];
    Rigid r;
    float trace = m00 + m11 + m22;
    if (trace > 0.0f) {
        float s = std::sqrt(trace + 1.0f) * 2.0f;
        r.w = 0.25f * s;
        r.x = (m21 - m12) / s;
        r.y = (m02 - m20) / s;
        r.z = (m10 - m01) / s;
    } else if (m00 > m11 && m00 > m22) {
        float s = std::sqrt(1.0f + m00 - m11 - m22) * 2.0f;
        r.w = (m21 - m12) / s;
        r.x = 0.25f * s;
        r.y = (m01 + m10) / s;
        r.z = (m02 + m20) / s;
    } else if (m11 > m22) {
        float s = std::sqrt(1.0f + m11 - m00 - m22) * 2.0f;
        r.w = (m02 - m20) / s;
        r.x = (m01 + m10) / s;
        r.y = 0.25f * s;
        r.z = (m12 + m21) / s;
    } else {
        float s = std::sqrt(1.0f + m22 - m00 - m11) * 2.0f;
        r.w = (m10 - m01) / s;
        r.x = (m02 + m20) / s;
        r.y = (m12 + m21) / s;
        r.z = 0.25f * s;
    }
    r.t = {a.m[3][0], a.m[3][1], a.m[3][2]};
    return r;
}

inline Mat4 ToMatrix(const Rigid& r) {
    float w = r.w, x = r.x, y = r.y, z = r.z;
    // Column-vector rotation R(i, j), stored transposed for row vectors.
    float c[3][3] = {
        {1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)},
        {2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)},
        {2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)},
    };
    Mat4 m = Identity();
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            m.m[j][i] = c[i][j];
        }
    }
    m.m[3][0] = r.t.x;
    m.m[3][1] = r.t.y;
    m.m[3][2] = r.t.z;
    return m;
}

inline Rigid IdentityRigid() { return {1, 0, 0, 0, {0, 0, 0}}; }

// From `a` (t = 0) to `b` (t = 1): the rotation by the shorter arc, the
// translation in a straight line.
inline Rigid Blend(const Rigid& a, const Rigid& b, float t) {
    float bw = b.w, bx = b.x, by = b.y, bz = b.z;
    float cosine = a.w * bw + a.x * bx + a.y * by + a.z * bz;
    if (cosine < 0.0f) {
        cosine = -cosine;
        bw = -bw;
        bx = -bx;
        by = -by;
        bz = -bz;
    }
    float ka, kb;
    if (cosine > 0.9995f) {
        ka = 1.0f - t;
        kb = t;
    } else {
        float angle = std::acos(cosine);
        float s = std::sin(angle);
        ka = std::sin((1.0f - t) * angle) / s;
        kb = std::sin(t * angle) / s;
    }
    Rigid r;
    r.w = ka * a.w + kb * bw;
    r.x = ka * a.x + kb * bx;
    r.y = ka * a.y + kb * by;
    r.z = ka * a.z + kb * bz;
    float l = std::sqrt(r.w * r.w + r.x * r.x + r.y * r.y + r.z * r.z);
    if (l > 1e-12f) {
        r.w /= l;
        r.x /= l;
        r.y /= l;
        r.z /= l;
    }
    r.t = Add(Scale(a.t, 1.0f - t), Scale(b.t, t));
    return r;
}

// The correction that sights the gun, in the eye's space. `rear` and `front`:
// the sight points as the gun is placed now (eye space); `up`: the gun's own
// up there (any length, not along the sight line). The result turns the
// rear-to-front line straight ahead with the gun's up toward +z (no roll),
// and puts the rear sight `relief` ahead of the eye on its axis.
inline Mat4 SolveAlignment(Vec3 rear, Vec3 front, Vec3 up, float relief) {
    Vec3 d = Normalize(Sub(front, rear));
    Vec3 u = Normalize(Sub(up, Scale(d, Dot(up, d))));
    Vec3 r = Cross(d, u);
    // The gun's frame G has rows r, d, u; turning it onto the eye's frame is
    // G's inverse, its transpose.
    Mat4 c = Identity();
    c.m[0][0] = r.x;
    c.m[1][0] = r.y;
    c.m[2][0] = r.z;
    c.m[0][1] = d.x;
    c.m[1][1] = d.y;
    c.m[2][1] = d.z;
    c.m[0][2] = u.x;
    c.m[1][2] = u.y;
    c.m[2][2] = u.z;
    Vec3 turned = TransformVector(c, rear);
    c.m[3][0] = -turned.x;
    c.m[3][1] = relief - turned.y;
    c.m[3][2] = -turned.z;
    return c;
}

// A small turn about `pivot` (eye space): `pitch` about the right axis
// (+ raises the muzzle), then `yaw` about the up axis (+ turns it left),
// radians. The pivot stays put.
inline Mat4 TurnAbout(Vec3 pivot, float pitch, float yaw) {
    float cp = std::cos(pitch), sp = std::sin(pitch), cy = std::cos(yaw), sy = std::sin(yaw);
    // Row vectors: the rows are where the axes go. Pitch turns +y (forward)
    // toward +z; yaw turns +y toward -x.
    Mat4 rp = Identity();
    rp.m[1][1] = cp;
    rp.m[1][2] = sp;
    rp.m[2][1] = -sp;
    rp.m[2][2] = cp;
    Mat4 ry = Identity();
    ry.m[0][0] = cy;
    ry.m[0][1] = sy;
    ry.m[1][0] = -sy;
    ry.m[1][1] = cy;
    Mat4 to = Identity(), back = Identity();
    to.m[3][0] = -pivot.x;
    to.m[3][1] = -pivot.y;
    to.m[3][2] = -pivot.z;
    back.m[3][0] = pivot.x;
    back.m[3][1] = pivot.y;
    back.m[3][2] = pivot.z;
    return Multiply(Multiply(Multiply(to, rp), ry), back);
}

// Smoothstep: eases a raise in and out.
inline float Ease(float t) {
    t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
    return t * t * (3.0f - 2.0f * t);
}

// How far toward `target` a value following it with time constant `tau`
// moves in `dt` (both in seconds): 1 when tau is 0.
inline float Follow(float dt, float tau) { return tau > 0.0f ? 1.0f - std::exp(-dt / tau) : 1.0f; }

// The aimed view's half-angle in degrees: the original zoom's magnification
// (the 35-degree view to `zoomHalf`) applied to the player's `baseHalf`.
inline float AimHalfAngle(float baseHalf, float zoomHalf) {
    const float kRad = 0.017453292f;
    if (!(zoomHalf > 0.0f) || zoomHalf >= 35.0f) {
        return baseHalf;
    }
    float magnification = std::tan(35.0f * kRad) / std::tan(zoomHalf * kRad);
    return std::atan(std::tan(baseHalf * kRad) / magnification) / kRad;
}

// Where an eye-space point lands on screen, in pixels from the centre, for a
// perspective whose x and y scales are `projX` and `projY` (ndc = scale *
// x / y) on a `width` x `height` picture. False behind the eye.
inline bool ScreenOffset(Vec3 eye, float projX, float projY, float width, float height, float* dx, float* dy) {
    if (!(eye.y > 1e-6f)) {
        return false;
    }
    *dx = projX * eye.x / eye.y * 0.5f * width;
    *dy = projY * eye.z / eye.y * 0.5f * height;
    return true;
}

}  // namespace sight

#endif
