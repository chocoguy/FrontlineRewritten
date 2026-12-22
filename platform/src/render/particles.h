// The particles drawn by the scene renderer (frontline/scene.h NativeEmitter).
//
// A frame hands over each system once, with a few numbers for each of its
// emissions still alive; the vertex shader works out the particles
// (scene_shader.cpp ParticleCorner). A system is one draw. They're drawn when
// whatever comes next is, into the picture or, when they cover a lot of it,
// into the smaller particle buffer (gx_metal.mm, "Rewritten's particles").
#pragma once

#include <cstdint>

#include "frontline/scene.h"

namespace frontline::render {

// The pixels a triangle in clip space covers, once clipped to the near plane,
// less what the scissor cuts off. `viewport` and `scissor`: x, y, width and
// height. `box` (if any) gets the rectangle it lies in: x0, y0, x1, y1;
// nothing is written if it covers none.
double CoveredPixels(const float* a, const float* b, const float* c, const double viewport[4],
                     const double scissor[4], double box[4] = nullptr);

// What the particles cover, reckoned from about `samples` of them: their pixels
// added up, before the depth test. What fast smoke goes by.
struct ParticleCover {
    double viewport[4], scissor[4];
    float proj[7];  // GXGetProjectionv's
    float view[3][4];
};
// One system's, from every `stride`th of its particles, starting at `*next`
// (which is moved on for the next system).
double EmitterCover(const NativeEmitter& emitter, const ParticleCover& onto, uint32_t stride, uint32_t* next);

// Particle `index` of an emission without its turn or color: its middle, and
// half its width and height.
struct ParticlePlace {
    float center[3];
    float halfWidth, halfHeight;
};
ParticlePlace PlaceParticle(const NativeEmitter& emitter, const NativeEmission& from, uint32_t index);

}  // namespace frontline::render
