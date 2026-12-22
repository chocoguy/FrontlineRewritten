// The scene renderer's shaders. They work out what the GX path's do for the
// same draws, with only what the game's materials use: a texture times the
// vertex color, one alpha test, fog. The filter, fog and coverage are the TEV
// shader's (gx_shader.cpp), whose copies go with GX.

#include "scene_shader.h"

namespace frontline::render {

const char kSceneShaderSource[] = R"msl(
#include <metal_stdlib>
using namespace metal;

constant bool kBlended [[function_constant(0)]];   // else opaque, with the alpha test
constant bool kCoverage [[function_constant(1)]];  // the alpha test as alpha to coverage (MSAA)
constant bool kLit [[function_constant(2)]];
constant bool kBicubic [[function_constant(3)]];  // the magnification filter
constant uint kFog [[function_constant(4)]];      // GXSetFog's type
constant bool kCorrected [[function_constant(5)]];  // the lighting (objects), else the original's
constant bool kSkinned [[function_constant(6)]];
constant bool kRigid = !kSkinned;
constant bool kUnlit = !kLit;
constant bool kLitOriginal = kLit && !kCorrected;

struct Vertex {
    packed_char3 nrm;
    uchar pad;
    uchar4 color;
    packed_float2 st;
    uint chunk;
};

struct Light {
    float4 color, pos, dir, a, k;
};

struct Lights {
    Light lights[3];
    uint count, pad0, pad1, pad2;
};

struct Material {
    texture2d<float> texture;
    sampler s;
    uint textured, pad;
};

struct Uniforms {
    float4 view[3];
    float proj[8];
    float4 fog;
    float4 fogColor;
    uint tint, pad0, pad1, pad2;
};

struct Out {
    float4 pos [[position]];
    float4 color;
    float2 st;
    uint record [[flat]];
    float3 eye [[function_constant(kLit)]];
    float3 nrm [[function_constant(kLit)]];
    float nrmLength [[function_constant(kLit)]];
};

vertex Out world_vertex(uint vid [[vertex_id]], const device packed_float3* positions [[buffer(0)]],
                        const device Vertex* verts [[buffer(1)]], constant Uniforms& u [[buffer(2)]],
                        const device uint* records [[buffer(3)]]) {
    const float3 p = float3(positions[vid]);
    const Vertex v = verts[vid];
    // As mesh_shader.cpp's Transform, term for term, so the blob shadows'
    // redraw of the floor lands on the same depths.
    float3 eye;
    for (int r = 0; r < 3; r++) {
        eye[r] = u.view[r].x * p.x + u.view[r].y * p.y + u.view[r].z * p.z + u.view[r].w * 1.0;
    }
    Out o;
    if (u.proj[0] == 0.0) {  // perspective
        o.pos = float4(u.proj[1] * eye.x + u.proj[2] * eye.z, u.proj[3] * eye.y + u.proj[4] * eye.z,
                       u.proj[5] * eye.z + u.proj[6], -eye.z);
    } else {
        o.pos = float4(u.proj[1] * eye.x + u.proj[2], u.proj[3] * eye.y + u.proj[4], u.proj[5] * eye.z + u.proj[6], 1.0);
    }
    o.pos.z += o.pos.w;
    o.color = float4(v.color) / 255.0;
    if (u.tint != 0) {
        const float3 f = float3(float(u.tint & 0xFFu), float((u.tint >> 8) & 0xFFu), float((u.tint >> 16) & 0xFFu)) / 128.0;
        o.color.rgb = clamp(o.color.rgb * f, 0.0, 1.0);
    }
    o.st = float2(v.st);
    o.record = records[v.chunk];
    if (kLit) {
        const float3 n = float3(v.nrm) / 64.0;
        o.eye = eye;
        for (int r = 0; r < 3; r++) {
            o.nrm[r] = u.view[r].x * n.x + u.view[r].y * n.y + u.view[r].z * n.z;
        }
        o.nrmLength = length(o.nrm);
    }
    return o;
}

static float4 SampleBicubic(texture2d<float> t, sampler s, float2 st, float2 size) {
    float2 at = st * size;
    float2 base = floor(at - 0.5) + 0.5;
    float2 f = at - base;
    float2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
    float2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    float2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
    float2 w3 = f * f * (-0.5 + 0.5 * f);
    float2 w12 = w1 + w2;
    float2 c0 = (base - 1.0) / size, c12 = (base + w2 / w12) / size, c3 = (base + 2.0) / size;
    float4 sum = t.sample(s, float2(c0.x, c0.y), level(0.0)) * (w0.x * w0.y) +
                 t.sample(s, float2(c12.x, c0.y), level(0.0)) * (w12.x * w0.y) +
                 t.sample(s, float2(c3.x, c0.y), level(0.0)) * (w3.x * w0.y) +
                 t.sample(s, float2(c0.x, c12.y), level(0.0)) * (w0.x * w12.y) +
                 t.sample(s, float2(c12.x, c12.y), level(0.0)) * (w12.x * w12.y) +
                 t.sample(s, float2(c3.x, c12.y), level(0.0)) * (w3.x * w12.y) +
                 t.sample(s, float2(c0.x, c3.y), level(0.0)) * (w0.x * w3.y) +
                 t.sample(s, float2(c12.x, c3.y), level(0.0)) * (w12.x * w3.y) +
                 t.sample(s, float2(c3.x, c3.y), level(0.0)) * (w3.x * w3.y);
    return saturate(sum);
}

// The material's texture; bicubic comes in from a texel a pixel to two.
static float4 Sample(const device Material& m, float2 st) {
    float4 color = m.texture.sample(m.s, st);
    if (kBicubic) {
        const float2 size = float2(m.texture.get_width(), m.texture.get_height());
        const float2 texels = st * size;
        const float rho = max(length(dfdx(texels)), length(dfdy(texels)));
        if (rho < 1.0) {
            color = mix(SampleBicubic(m.texture, m.s, st, size), color, saturate(2.0 * rho - 1.0));
        }
    }
    return color;
}

// Fog from the pixel's 24-bit screen depth, as the console's.
static float3 Fogged(float3 color, float depth, float4 fog, float4 fogColor) {
    if (kFog < 2) {
        return color;
    }
    const float z = min(floor(depth * 16777216.0), 16777215.0);
    const float ze = fog.x * 16777216.0 / (fog.y - floor(z / exp2(fog.w)));
    float f = clamp(ze - fog.z, 0.0, 1.0);
    switch (kFog) {
    case 4: f = 1.0 - exp2(-8.0 * f); break;
    case 5: f = 1.0 - exp2(-8.0 * f * f); break;
    case 6: f = exp2(-8.0 * (1.0 - f)); break;
    case 7: f = exp2(-8.0 * (1.0 - f) * (1.0 - f)); break;
    default: break;
    }
    return mix(color, fogColor.rgb, f);
}

// The material's texture times the lit color, the alpha test, and the fog.
static float4 Shaded(const device Material& m, float2 st, float4 ras, float depth, float4 fog, float4 fogColor) {
    float4 color = m.textured != 0 ? saturate(Sample(m, st) * ras) : float4(ras.rgb * 0.5, ras.a);
    if (!kBlended) {
        const float a = color.a * 255.0;
        if (kCoverage) {
            const float share = saturate((a - 160.5) / max(fwidth(a), 0.01) + 0.5);
            if (share <= 0.0) discard_fragment();
            color.a = share;
        } else if (round(a) <= 160.0) {
            discard_fragment();
        }
    }
    color.rgb = Fogged(color.rgb, depth, fog, fogColor);
    return color;
}

fragment float4 world_fragment(Out in [[stage_in]], constant Uniforms& u [[buffer(2)]],
                               const device Material* materials [[buffer(4)]],
                               const device Lights* lights [[buffer(5)]]) {
    float4 ras = in.color;
    if (kLit) {
        // The baked color, plus the lights near the chunk.
        const float len = length(in.nrm);
        const float3 nrm = len > 0.0 ? in.nrm * (in.nrmLength / len) : in.nrm;
        const device Lights& set = lights[in.record >> 16];
        for (uint l = 0; l < set.count; l++) {
            const Light light = set.lights[l];
            float3 dir = light.pos.xyz - in.eye;
            const float dist2 = dot(dir, dir), dist = sqrt(dist2);
            dir *= dist > 0.0 ? 1.0 / dist : 0.0;
            const float cosine = max(dot(dir, light.dir.xyz), 0.0);
            const float angle = light.a.x + light.a.y * cosine + light.a.z * cosine * cosine;
            const float distance = light.k.x + light.k.y * dist + light.k.z * dist2;
            ras += max(angle, 0.0) / (distance != 0.0 ? distance : 1.0) * max(dot(dir, nrm), 0.0) * light.color;
        }
        ras = saturate(ras);
    }
    return Shaded(materials[in.record & 0xFFFFu], in.st, ras, in.pos.z, u.fog, u.fogColor);
}

// Props, characters and the weapon in hand.
struct RigidVertex {
    packed_char3 nrm;
    uchar pad;
    uchar4 color;
    packed_float2 st;
};

struct SkinVertex {
    packed_short3 pos;
    packed_short3 nrm;
    packed_short2 st;
    uchar bone, pad0, pad1, pad2;
};

struct BlendedVertex {
    packed_short3 pos;
    packed_short3 nrm;
};

struct Object {
    float proj[8];
    float4 lightDir[3];
    float4 lightColor[3];
    float4 ambient, material;
    uint numLights, transform, pad0, pad1;
};

struct Record {
    uint object, material, blended;
};
constant uint kRecordVertexColors = 1u << 16;
constant uint kRecordBlended = 1u << 17;

struct ObjectUniforms {
    float4 fog;
    float4 fogColor;
    uint numPoints, pad0, pad1, pad2;
    float4 points[16][2];
};

struct Transform {
    float4 rows[3];
};

// A number that's the same over a whole draw, handed to its pixels. Not flat:
// with MSAA, that would keep the GPU from shading an edge's pixel once for the
// triangles that meet there, as it does for the old path's draws (which have
// nothing flat), and light it past the edge of each. (In screen space, a
// constant stays exact.)
#define SAME_ALL_OVER center_no_perspective

struct ObjectOut {
    float4 pos [[position]];
    float2 st;
    float record [[SAME_ALL_OVER]];
    float4 color [[function_constant(kUnlit)]];
    float3 eye [[function_constant(kLit)]];
    float3 nrm [[function_constant(kLit)]];
    float nrmLength [[function_constant(kLitOriginal)]];
};

vertex ObjectOut object_vertex(uint vid [[vertex_id]], uint iid [[instance_id]],
                               const device packed_float3* positions [[buffer(0), function_constant(kRigid)]],
                               const device RigidVertex* rigid [[buffer(1), function_constant(kRigid)]],
                               const device SkinVertex* skin [[buffer(1), function_constant(kSkinned)]],
                               const device Record* records [[buffer(3)]], const device Object* objects [[buffer(5)]],
                               const device Transform* transforms [[buffer(6)]],
                               const device BlendedVertex* blended [[buffer(7), function_constant(kSkinned)]]) {
    const Record record = records[iid];
    const device Object& object = objects[record.object];
    float3 p, n;
    float4 color = object.material;
    ObjectOut o;
    uint bone = 0;
    if (kSkinned) {
        const SkinVertex v = skin[vid];
        p = float3(short3(v.pos));
        n = float3(short3(v.nrm));
        if ((record.material & kRecordBlended) != 0) {
            const BlendedVertex b = blended[vid + record.blended];
            p = float3(short3(b.pos));
            n = float3(short3(b.nrm));
        }
        // (Multiplied: a division isn't exact on the GPU.)
        const float unit = 1.0 / 16384.0;
        p *= unit;
        n *= unit;
        o.st = float2(short2(v.st)) * unit;
        bone = v.bone;
    } else {
        const RigidVertex v = rigid[vid];
        p = float3(positions[vid]);
        n = float3(char3(v.nrm)) / 64.0;
        o.st = float2(v.st);
        if ((record.material & kRecordVertexColors) != 0) {
            color = float4(v.color) / 255.0;
        }
    }
    // Term for term as mesh_shader.cpp's Transform.
    const Transform m = transforms[object.transform + bone];
    float3 eye;
    for (int r = 0; r < 3; r++) {
        eye[r] = m.rows[r].x * p.x + m.rows[r].y * p.y + m.rows[r].z * p.z + m.rows[r].w * 1.0;
    }
    const device float* proj = object.proj;
    if (proj[0] == 0.0) {  // perspective
        o.pos = float4(proj[1] * eye.x + proj[2] * eye.z, proj[3] * eye.y + proj[4] * eye.z, proj[5] * eye.z + proj[6],
                       -eye.z);
    } else {
        o.pos = float4(proj[1] * eye.x + proj[2], proj[3] * eye.y + proj[4], proj[5] * eye.z + proj[6], 1.0);
    }
    o.pos.z += o.pos.w;
    o.record = float(iid);
    if (kUnlit) {
        o.color = color;
    }
    if (kLit) {
        o.eye = eye;
        if (kSkinned || kCorrected) {
            // By the matrix's inverse transpose: its cofactors over its
            // determinant. (A prop's under the original lighting stay its own.)
            const float3 a = m.rows[0].xyz, b = m.rows[1].xyz, c = m.rows[2].xyz;
            const float3 bc = cross(b, c);
            const float det = dot(a, bc);
            n = float3(dot(bc, n), dot(cross(c, a), n), dot(cross(a, b), n)) * (det != 0.0 ? 1.0 / det : 0.0);
        }
        o.nrm = n;
        if (kLitOriginal) {
            o.nrmLength = length(n);
        }
    }
    return o;
}

// The game's lights: up to three from the level (or, under the original
// lighting, the strongest near light for one of them), which corrected
// lighting takes as directions and the original as places, and corrected
// lighting's point lights.
static float4 ObjectLit(const device Object& object, float3 eye, float3 nrm, constant ObjectUniforms& u) {
    float4 accum = object.ambient;
    for (uint l = 0; l < object.numLights; l++) {
        const float3 to = object.lightDir[l].xyz;
        float3 dir;
        if (kCorrected) {
            dir = normalize(to);
        } else {
            dir = to - eye;
            const float dist = length(dir);
            dir *= dist > 0.0 ? 1.0 / dist : 0.0;
        }
        accum += object.lightColor[l] * max(dot(dir, nrm), 0.0);
    }
    if (kCorrected) {
        for (uint p = 0; p < u.numPoints; p++) {
            const float4 at = u.points[p][0];
            const float3 d = at.xyz - eye;
            const float dist2 = dot(d, d);
            const float weight = 1.0 - dist2 / (at.w * at.w);
            if (weight > 0.0 && dist2 > 0.0) {
                accum.rgb += u.points[p][1].rgb * (weight * max(dot(d * rsqrt(dist2), nrm), 0.0));
            }
        }
    }
    float4 color = object.material * saturate(accum);
    if (kCorrected) {
        color.a = object.material.a;  // fading evenly, not lit
    }
    return color;
}

fragment float4 object_fragment(ObjectOut in [[stage_in]], constant ObjectUniforms& u [[buffer(2)]],
                                const device Record* records [[buffer(3)]],
                                const device Material* materials [[buffer(4)]],
                                const device Object* objects [[buffer(5)]]) {
    const Record record = records[uint(in.record + 0.5)];
    float4 ras;
    if (kLit) {
        // The normal interpolated, at the length the original lighting had it.
        const float len = length(in.nrm);
        const float3 nrm = len > 0.0 ? in.nrm * ((kCorrected ? 1.0 : in.nrmLength) / len) : in.nrm;
        ras = ObjectLit(objects[record.object], in.eye, nrm, u);
    } else {
        ras = in.color;
    }
    return Shaded(materials[record.material & 0xFFFFu], in.st, ras, in.pos.z, u.fog, u.fogColor);
}

// Particles.
struct Emission {
    int seed;
    float t, age, emitterAge;
};

struct Emitter {
    float4 place[3];
    float4 right, up, forward;
    float4 pos, posRange, vel, velRange, accel, emitterVel, emitterAccel;
    float4 start, startRange, end, endRange;
    float4 size;
    float growth, angle, angleRange;
    uint turning, rate, emission;
    uint material, pad;
};

struct ParticleUniforms {
    float proj[8];
    float4 fog;
    float4 fogColor;
};

// The original's random numbers: seed = seed * 0x41C64E6D + 0x3039, of which
// the low 15 bits. `steps` of it at once: the steps' two terms doubled up.
static uint RandomSkip(uint seed, uint steps) {
    uint mul = 0x41C64E6Du, add = 0x3039u;
    for (; steps != 0; steps >>= 1) {
        if ((steps & 1) != 0) {
            seed = seed * mul + add;
        }
        add *= mul + 1;
        mul *= mul;
    }
    return seed;
}

static float RandomUnit(thread uint& seed) {
    seed = seed * 0x41C64E6Du + 0x3039u;
    return float(seed & 0x7FFFu) * 0.00003051851;
}

// `v` turned about the unit axis `axis`.
static float3 Turned(float3 v, float3 axis, float s, float c) {
#pragma METAL fp contract(off)
    const float k = 1.0 - c;
    return float3(v.x * (k * axis.x * axis.x + c) + v.y * (k * axis.x * axis.y - s * axis.z) +
                      v.z * (s * axis.y + k * axis.x * axis.z),
                  v.x * (s * axis.z + k * axis.x * axis.y) + v.y * (axis.y * (k * axis.y) + c) +
                      v.z * (axis.z * (k * axis.y) - s * axis.x),
                  v.x * (k * axis.x * axis.z - s * axis.y) + v.y * (s * axis.x + axis.z * (k * axis.y)) +
                      v.z * (axis.z * (k * axis.z) + c));
}

struct Corner {
    float3 pos;    // in the system's space
    float4 color;  // whole numbers, 0 to 255
};

// Corner `corner` (left to right along the top, then back along the bottom) of
// particle `index` of the emission: CParticleSystem::RenderSystem's math, term
// for term.
static Corner ParticleCorner(const device Emitter& e, const Emission from, uint index, uint corner) {
#pragma METAL fp contract(off)
    uint seed = RandomSkip(uint(from.seed), index * 11);
    float3 pos, vel;
    for (int i = 0; i < 3; i++) {
        pos[i] = e.posRange[i] * RandomUnit(seed) + e.pos[i];
    }
    for (int i = 0; i < 3; i++) {
        vel[i] = e.velRange[i] * RandomUnit(seed) + e.vel[i];
    }
    const float mixStart = RandomUnit(seed), mixEnd = RandomUnit(seed);
    const float t = from.t, tInv = 1.0 - t, age = from.age;
    Corner o;
    // (Whole numbers as the original's bytes, which wrap.)
    o.color = float4(int4(tInv * (e.startRange * mixStart + e.start) + t * (e.endRange * mixEnd + e.end)) & 0xFF);
    const float width = e.size.y * RandomUnit(seed) + e.size.x;
    const float height = e.size.w * RandomUnit(seed) + e.size.z;
    const float angle = t * (e.angleRange * RandomUnit(seed) + e.angle);

    const float age2 = age * age, emitterAge2 = from.emitterAge * from.emitterAge;
    const float3 emitter = from.emitterAge * e.emitterVel.xyz + emitterAge2 * e.emitterAccel.xyz;
    const float3 center = emitter + (pos + (vel * age + age2 * e.accel.xyz));
    float3 right = e.right.xyz, up = e.up.xyz;
    if (e.turning != 0) {
        const float s = precise::sin(angle), c = precise::cos(angle);
        right = Turned(right, e.forward.xyz, s, c);
        up = Turned(up, e.forward.xyz, s, c);
    }
    const float half_ = 0.5 * (e.growth * t + 1.0);
    right *= half_ * width;
    up *= half_ * height;
    o.pos = corner == 0 || corner == 3 ? center - right : center + right;
    o.pos = corner < 2 ? o.pos + up : o.pos - up;
    return o;
}

struct ParticleOut {
    float4 pos [[position]];
    float4 color;
    float2 st;
    float material [[SAME_ALL_OVER]];
};

vertex ParticleOut particle_vertex(uint vid [[vertex_id]], uint iid [[instance_id]],
                                   const device Emitter* emitters [[buffer(0)]],
                                   const device Emission* emissions [[buffer(1)]],
                                   constant ParticleUniforms& u [[buffer(2)]]) {
    const device Emitter& e = emitters[iid];
    const uint particle = vid / 4, corner = vid % 4;
    const Corner at = ParticleCorner(e, emissions[e.emission + particle / e.rate], particle % e.rate, corner);
    float3 eye;
    for (int r = 0; r < 3; r++) {
        eye[r] = e.place[r].x * at.pos.x + e.place[r].y * at.pos.y + e.place[r].z * at.pos.z + e.place[r].w;
    }
    ParticleOut o;
    if (u.proj[0] == 0.0) {  // perspective
        o.pos = float4(u.proj[1] * eye.x + u.proj[2] * eye.z, u.proj[3] * eye.y + u.proj[4] * eye.z,
                       u.proj[5] * eye.z + u.proj[6], -eye.z);
    } else {
        o.pos = float4(u.proj[1] * eye.x + u.proj[2], u.proj[3] * eye.y + u.proj[4], u.proj[5] * eye.z + u.proj[6], 1.0);
    }
    o.pos.z += o.pos.w;
    o.color = at.color / 255.0;
    o.st = float2(corner == 1 || corner == 2 ? 1.0 : 0.0, corner < 2 ? 0.0 : 1.0);
    o.material = float(e.material);
    return o;
}

// Twice as bright as the texture, and four times as solid.
fragment float4 particle_fragment(ParticleOut in [[stage_in]], constant ParticleUniforms& u [[buffer(2)]],
                                  const device Material* materials [[buffer(3)]]) {
    const device Material& m = materials[uint(in.material + 0.5)];
    float4 color = m.textured != 0 ? Sample(m, in.st) : float4(1.0);
    color = saturate(color * in.color * float4(2.0, 2.0, 2.0, 4.0));
    color.rgb = Fogged(color.rgb, in.pos.z, u.fog, u.fogColor);
    return color;
}
)msl";

}  // namespace frontline::render
