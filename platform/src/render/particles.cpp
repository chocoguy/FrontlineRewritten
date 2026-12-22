// The particles' plain math (particles.h).

#include "particles.h"

#include <algorithm>
#include <cmath>

#include "geometry.h"

namespace frontline::render {

double CoveredPixels(const float* a, const float* b, const float* c, const double viewport[4],
                     const double scissor[4], double box[4]) {
    // Clip space, in front of the near plane (z >= 0): up to four corners.
    const float* in[3] = {a, b, c};
    double poly[4][2];
    int n = 0;
    auto add = [&](double x, double y, double w) {
        if (w > 1e-6 && n < 4) {
            poly[n][0] = viewport[0] + (x / w * 0.5 + 0.5) * viewport[2];
            poly[n][1] = viewport[1] + (0.5 - y / w * 0.5) * viewport[3];
            n++;
        }
    };
    for (int i = 0; i < 3; i++) {
        const float* p = in[i];
        const float* q = in[(i + 1) % 3];
        if (p[2] >= 0) {
            add(p[0], p[1], p[3]);
        }
        if ((p[2] >= 0) != (q[2] >= 0)) {
            const double t = p[2] / ((double)p[2] - q[2]);
            add(p[0] + t * (q[0] - p[0]), p[1] + t * (q[1] - p[1]), p[3] + t * (q[3] - p[3]));
        }
    }
    if (n < 3) {
        return 0;
    }
    double twice = 0, bx0 = poly[0][0], by0 = poly[0][1], bx1 = bx0, by1 = by0;
    for (int i = 0; i < n; i++) {
        const double* p = poly[i];
        const double* q = poly[(i + 1) % n];
        twice += p[0] * q[1] - q[0] * p[1];
        bx0 = std::min(bx0, p[0]), by0 = std::min(by0, p[1]);
        bx1 = std::max(bx1, p[0]), by1 = std::max(by1, p[1]);
    }
    const double x0 = std::max(bx0, scissor[0]), y0 = std::max(by0, scissor[1]);
    const double x1 = std::min(bx1, scissor[0] + scissor[2]), y1 = std::min(by1, scissor[1] + scissor[3]);
    if (!(x1 > x0 && y1 > y0)) {
        return 0;
    }
    if (box != nullptr) {
        box[0] = x0, box[1] = y0, box[2] = x1, box[3] = y1;
    }
    // The share of it inside the scissor, by its bounding box's.
    const double whole = (bx1 - bx0) * (by1 - by0);
    return whole > 0 ? 0.5 * std::fabs(twice) * ((x1 - x0) * (y1 - y0) / whole) : 0;
}

ParticlePlace PlaceParticle(const NativeEmitter& e, const NativeEmission& from, uint32_t index) {
    // (Unsigned as the shader's RandomSkip.)
    uint32_t seed = (uint32_t)from.seed, mul = 0x41C64E6Du, add = 0x3039u;
    for (uint32_t steps = index * 11; steps != 0; steps >>= 1) {
        if ((steps & 1) != 0) {
            seed = seed * mul + add;
        }
        add *= mul + 1;
        mul *= mul;
    }
    auto random = [&seed] {
        seed = seed * 0x41C64E6Du + 0x3039u;
        return (float)(seed & 0x7FFF) * 0.00003051851f;
    };
    float pos[3], vel[3];
    for (int i = 0; i < 3; i++) {
        pos[i] = e.posRange[i] * random() + e.pos[i];
    }
    for (int i = 0; i < 3; i++) {
        vel[i] = e.velRange[i] * random() + e.vel[i];
    }
    random(), random();  // the color's
    const float half = 0.5f * (e.growth * from.t + 1.0f);
    ParticlePlace place;
    place.halfWidth = half * (e.widthRange * random() + e.width);
    place.halfHeight = half * (e.heightRange * random() + e.height);
    for (int i = 0; i < 3; i++) {
        place.center[i] = from.emitterAge * (e.emitterVel[i] + from.emitterAge * e.emitterAccel[i]) + pos[i] +
                          from.age * (vel[i] + from.age * e.accel[i]);
    }
    return place;
}

double EmitterCover(const NativeEmitter& e, const ParticleCover& onto, uint32_t stride, uint32_t* next) {
    float place[3][4];
    Compose(e.world, onto.view, place);
    const float* const proj = onto.proj;
    const uint32_t rate = (uint32_t)e.rate, count = (uint32_t)e.numEmissions * rate;
    double pixels = 0;
    uint32_t i = *next;
    for (; i < count; i += stride) {
        const ParticlePlace p = PlaceParticle(e, e.emissions[i / rate], i % rate);
        float corners[4][4];
        for (int k = 0; k < 4; k++) {
            const float x = k == 0 || k == 3 ? -p.halfWidth : p.halfWidth, y = k < 2 ? p.halfHeight : -p.halfHeight;
            float at[3], eye[3];
            for (int c = 0; c < 3; c++) {
                at[c] = p.center[c] + e.right[c] * x + e.up[c] * y;
            }
            for (int r = 0; r < 3; r++) {
                eye[r] = place[r][0] * at[0] + place[r][1] * at[1] + place[r][2] * at[2] + place[r][3];
            }
            float* to = corners[k];
            const bool perspective = proj[0] == 0.0f;
            const float z = perspective ? eye[2] : 1.0f;
            to[0] = proj[1] * eye[0] + proj[2] * z;
            to[1] = proj[3] * eye[1] + proj[4] * z;
            to[3] = perspective ? -eye[2] : 1.0f;
            to[2] = proj[5] * eye[2] + proj[6] + to[3];
        }
        pixels += CoveredPixels(corners[0], corners[1], corners[2], onto.viewport, onto.scissor) +
                  CoveredPixels(corners[0], corners[2], corners[3], onto.viewport, onto.scissor);
    }
    *next = i - count;
    return pixels * stride;
}

}  // namespace frontline::render
