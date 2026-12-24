// The game's vertex data and matrices for the scene renderer (geometry.h).

#include "geometry.h"

#include <algorithm>
#include <cmath>

#pragma clang fp contract(off)

namespace frontline::render {

bool Triangles(uint32_t op, uint32_t count, uint32_t first, std::vector<uint32_t>* out) {
    switch (op & 0xF8) {
    case kQuads:
    case kQuads + 8:
        for (uint32_t i = 0; i + 3 < count; i += 4) {
            const uint32_t v = first + i;
            out->insert(out->end(), {v, v + 1, v + 2, v, v + 2, v + 3});
        }
        return true;
    case kTriangles:
        for (uint32_t i = 0; i + 2 < count; i += 3) {
            out->insert(out->end(), {first + i, first + i + 1, first + i + 2});
        }
        return true;
    case kStrip:
        for (uint32_t i = 0; i + 2 < count; i++) {
            const uint32_t v = first + i, odd = i & 1;
            out->insert(out->end(), {v + odd, v + 1 - odd, v + 2});
        }
        return true;
    case kFan:
        for (uint32_t i = 2; i < count; i++) {
            out->insert(out->end(), {first, first + i - 1, first + i});
        }
        return true;
    default:
        return false;
    }
}

bool DecodeSkin(const SkinList* lists, uint32_t count, const uint8_t* positions, const uint8_t* normals,
                const uint8_t* texCoords, std::vector<SkinVertex>* vertices, std::vector<uint32_t>* indices) {
    uint8_t slots[32] = {};
    for (uint32_t l = 0; l < count; l++) {
        const SkinList& list = lists[l];
        for (uint32_t i = 0; i < list.numBones && i < 32; i++) {
            slots[i] = list.bones[i];
        }
        const uint8_t* p = list.data;
        const uint8_t* const end = p + list.size;
        while (p + 3 <= end && *p != 0) {  // (padded with zeros)
            const uint32_t op = p[0], n = Be16(p + 1), first = (uint32_t)vertices->size();
            p += 3;
            if (p + n * 7 > end || !Triangles(op, n, first, indices)) {
                return false;
            }
            for (uint32_t i = 0; i < n; i++, p += 7) {
                SkinVertex v = {};
                const uint8_t* from[3] = {positions + Be16(p + 1) * 6, normals + Be16(p + 3) * 6,
                                          texCoords + Be16(p + 5) * 4};
                for (int c = 0; c < 3; c++) {
                    v.pos[c] = (int16_t)Be16(from[0] + c * 2);
                    v.nrm[c] = (int16_t)Be16(from[1] + c * 2);
                }
                for (int c = 0; c < 2; c++) {
                    v.st[c] = (int16_t)Be16(from[2] + c * 2);
                }
                v.bone = slots[(p[0] & 63) / 3];  // (a matrix takes three rows)
                vertices->push_back(v);
            }
        }
    }
    return true;
}

namespace {

float Dot(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

void Cross(const float a[3], const float b[3], float out[3]) {
    const float c[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
    std::memcpy(out, c, sizeof(c));
}

void Normalize(float v[3]) {
    const float length = std::sqrt(Dot(v, v));
    for (int i = 0; i < 3 && length > 0.0f; i++) {
        v[i] /= length;
    }
}

void Turned(const float m[3][4], const float v[3], float out[3]) {
    const float x = v[0], y = v[1], z = v[2];  // (`out` can be `v`)
    for (int r = 0; r < 3; r++) {
        out[r] = m[r][0] * x + m[r][1] * y + m[r][2] * z;
    }
}

// Whether a triangle reaches into the square from 0 to 1: unless one of the
// square's sides or its own has all of the other beyond it.
bool OnPicture(const float st[3][2]) {
    for (int a = 0; a < 2; a++) {
        if ((st[0][a] <= 0.0f && st[1][a] <= 0.0f && st[2][a] <= 0.0f) ||
            (st[0][a] >= 1.0f && st[1][a] >= 1.0f && st[2][a] >= 1.0f)) {
            return false;
        }
    }
    for (int i = 0; i < 3; i++) {
        const float *p = st[i], *q = st[(i + 1) % 3], *other = st[(i + 2) % 3];
        const float nx = q[1] - p[1], ny = p[0] - q[0];
        const float inside = nx * (other[0] - p[0]) + ny * (other[1] - p[1]);
        bool all = true;
        for (int c = 0; c < 4; c++) {
            const float side = nx * ((float)(c & 1) - p[0]) + ny * ((float)(c >> 1) - p[1]);
            all = all && side * inside <= 0.0f;
        }
        if (all) {
            return false;
        }
    }
    return true;
}

}  // namespace

StickerFrame FrameAt(const float joint[3][4], const float at[3], const float face[3], const float up[3]) {
    StickerFrame f = {};
    Turned(joint, at, f.at);
    Turned(joint, face, f.face);
    Turned(joint, up, f.up);
    for (int r = 0; r < 3; r++) {
        f.at[r] += joint[r][3];
    }
    Normalize(f.face);
    const float along = Dot(f.up, f.face);
    for (int i = 0; i < 3; i++) {
        f.up[i] -= f.face[i] * along;
    }
    Normalize(f.up);
    Cross(f.up, f.face, f.right);  // (as seen by whoever looks at it)
    return f;
}

void ProjectSticker(const StickerFrame& frame, const SkinVertex* vertices, const uint32_t* indices, uint32_t count,
                    const float (*bones)[3][4], uint32_t numBones, std::vector<SkinVertex>* out,
                    std::vector<uint32_t>* outIndices) {
    constexpr float kUnit = 1.0f / 16384.0f;
    constexpr float kFacing = 0.2f;  // the least a triangle's normal is along `face`
    for (uint32_t i = 0; i + 2 < count; i += 3) {
        SkinVertex corner[3];
        float st[3][2], depth = 0.0f, facing = 0.0f, most = 0.0f;
        bool known = true;
        for (int c = 0; c < 3; c++) {
            const SkinVertex& v = corner[c] = vertices[indices[i + (uint32_t)c]];
            if (v.bone >= numBones) {
                known = false;
                break;
            }
            const float(*bone)[4] = bones[v.bone];
            const float pos[3] = {v.pos[0] * kUnit, v.pos[1] * kUnit, v.pos[2] * kUnit};
            float nrm[3] = {v.nrm[0] * kUnit, v.nrm[1] * kUnit, v.nrm[2] * kUnit}, from[3];
            Turned(bone, pos, from);
            for (int r = 0; r < 3; r++) {
                from[r] += bone[r][3] - frame.at[r];
            }
            Normalize(nrm);
            Turned(bone, nrm, nrm);
            depth += Dot(from, frame.face) / 3.0f;
            facing += Dot(nrm, frame.face) / 3.0f;
            const float across = Dot(from, frame.right) / frame.width + 0.5f;
            const float down = 0.5f - Dot(from, frame.up) / frame.height;
            st[c][0] = frame.margin[0] + across * (1.0f - 2.0f * frame.margin[0]);
            st[c][1] = frame.margin[1] + down * (1.0f - 2.0f * frame.margin[1]);
            most = std::max({most, std::fabs(st[c][0]), std::fabs(st[c][1])});
        }
        if (!known || facing < kFacing || depth < frame.depth[0] || depth > frame.depth[1] || !OnPicture(st)) {
            continue;
        }
        uint8_t shift = 0;
        while (most >= 1.999f && shift < 7) {
            most *= 0.5f;
            shift++;
        }
        for (int c = 0; c < 3; c++) {
            for (int a = 0; a < 2; a++) {
                const float value = st[c][a] * 16384.0f / (float)(1 << shift);
                corner[c].st[a] = (int16_t)std::lround(std::min(std::max(value, -32768.0f), 32767.0f));
            }
            corner[c].stShift = shift;
            outIndices->push_back((uint32_t)out->size());
            out->push_back(corner[c]);
        }
    }
}

void Compose(const float world[4][4], const float view[3][4], float out[3][4]) {
    for (int r = 0; r < 3; r++) {
        for (int i = 0; i < 4; i++) {
            out[r][i] = view[r][0] * world[i][0] + view[r][1] * world[i][1] + view[r][2] * world[i][2] +
                        view[r][3] * world[i][3];
        }
    }
}

void ComposeBone(const float bone[3][4], const float object[3][4], float out[3][4]) {
    for (int r = 0; r < 3; r++) {
        for (int i = 0; i < 4; i++) {
            out[r][i] = object[r][0] * bone[0][i] + object[r][1] * bone[1][i] + object[r][2] * bone[2][i] +
                        object[r][3] * (i == 3 ? 1.0f : 0.0f);
        }
    }
}

namespace {

// The inverse of a matrix of 3 rows of 4.
void Invert(const float m[3][4], double out[3][4]) {
    double c[3][3];  // the cofactors
    for (int r = 0; r < 3; r++) {
        const int r1 = (r + 1) % 3, r2 = (r + 2) % 3;
        for (int i = 0; i < 3; i++) {
            const int i1 = (i + 1) % 3, i2 = (i + 2) % 3;
            c[r][i] = (double)m[r1][i1] * m[r2][i2] - (double)m[r1][i2] * m[r2][i1];
        }
    }
    const double det = m[0][0] * c[0][0] + m[0][1] * c[0][1] + m[0][2] * c[0][2];
    for (int r = 0; r < 3; r++) {
        for (int i = 0; i < 3; i++) {
            out[r][i] = det != 0.0 ? c[i][r] / det : 0.0;
        }
        out[r][3] = -(out[r][0] * m[0][3] + out[r][1] * m[1][3] + out[r][2] * m[2][3]);
    }
}

constexpr double kCutDistance = 4.0;   // in the world's units
constexpr double kCutTurn = 0.5;       // the cosine of the angle: 60 degrees

}  // namespace

void Between(const float from[3][4], const float to[3][4], float out[3][4]) {
    double back[3][4];
    Invert(from, back);
    for (int r = 0; r < 3; r++) {
        for (int i = 0; i < 4; i++) {
            out[r][i] = (float)(to[r][0] * back[0][i] + to[r][1] * back[1][i] + to[r][2] * back[2][i] +
                                (i == 3 ? to[r][3] : 0.0));
        }
    }
}

bool IsCut(const float last[3][4], const float now[3][4]) {
    double before[3][4], after[3][4];
    Invert(last, before);
    Invert(now, after);
    double moved = 0.0, along = 0.0;
    for (int r = 0; r < 3; r++) {
        const double d = after[r][3] - before[r][3];
        moved += d * d;
        along += (double)last[2][r] * now[2][r];  // (the way they look)
    }
    return moved > kCutDistance * kCutDistance || along < kCutTurn;
}

}  // namespace frontline::render
