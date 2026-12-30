// The scene's shaders. They give the console's picture with only what the game's
// materials use of it: a texture times the vertex color, one alpha test, fog.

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
constant bool kIds [[function_constant(7)]];  // (the motion) with the things' ids
constant bool kShine [[function_constant(9)]];  // it mirrors what's around it, as the rays found it
constant bool kAround [[function_constant(10)]];  // the same, by what is all around it
constant bool kRays [[function_constant(8)]];  // (what's lit) the rays say which lights reach it
constant bool kHdr [[function_constant(11)]];  // what's lit may be brighter than white (hdr.h)
constant bool k1999 [[function_constant(12)]];  // 1999 mode: as a console of then would draw it
constant bool kRigid = !kSkinned;
constant bool kUnlit = !kLit;
constant bool kLitOriginal = kLit && !kCorrected;

// A number that's the same over a whole draw, handed to its pixels. Not flat:
// with MSAA, that would keep the GPU from shading an edge's pixel once for the
// triangles that meet there, and light it past the edge of each. (In screen space, a
// constant stays exact.)
#define SAME_ALL_OVER center_no_perspective

// 1999 mode. Its picture is 320 x 224, and in the scene
// - corners are on whole pixels of it: they jump from one to the next as things move;
// - textures go over a triangle as if it faced the player, half of the way, so they bend
//   on what doesn't;
// - a texture has at most so many texels a side, shown one by one, in 15-bit color.
constant float2 kHalfOf1999 = float2(160.0, 112.0);
constant float kBend = 0.5, kTexels = 64.0, kSkyTexels = 128.0;

// Into eye space by a matrix, then onto the screen by a projection
// (GXGetProjectionv's type and 6 terms).
template <typename View, typename Proj>
static float4 Placed(float3 p, View view, Proj proj, thread float3& eye) {
    for (int r = 0; r < 3; r++) {
        eye[r] = view[r].x * p.x + view[r].y * p.y + view[r].z * p.z + view[r].w * 1.0;
    }
    float4 pos;
    if (proj[0] == 0.0) {  // perspective
        pos = float4(proj[1] * eye.x + proj[2] * eye.z, proj[3] * eye.y + proj[4] * eye.z, proj[5] * eye.z + proj[6],
                     -eye.z);
    } else {
        pos = float4(proj[1] * eye.x + proj[2], proj[3] * eye.y + proj[4], proj[5] * eye.z + proj[6], 1.0);
    }
    pos.z += pos.w;
    if (k1999 && proj[0] == 0.0 && pos.w > 0.0) {
        pos.xy = floor(pos.xy / pos.w * kHalfOf1999 + 0.5) / kHalfOf1999 * pos.w;
    }
    return pos;
}

// With HDR (`over` isn't 0): a color, up to `over` times as bright as white, as it's `hot`,
// 0 to 1. It stays the color it is without, where 8 bits cut it off at white.
static float3 Brighter(float3 color, float over, float hot) {
    return over <= 0.0 ? color : over > 1.0 && hot > 0.0 ? saturate(color) * HdrCoded(1.0 + (over - 1.0) * hot) : saturate(color);
}

// A color times a level tint (tint.h): RGBA8, 128 = 1.0; 0: none. What's left of alpha
// under 255 evens the color out first, for a night's baked light by day: towards gray,
// and the darker it is, the more it comes up.
static float4 Tinted(float4 color, uint tint) {
    if (tint != 0) {
        const float lift = 1.0 - float(tint >> 24) / 255.0;
        if (lift > 0.0) {
            const float l = max(dot(color.rgb, float3(0.2126, 0.7152, 0.0722)), 0.015);
            color.rgb = mix(color.rgb, float3(l), 0.8 * lift) * pow(l, -0.6 * lift);
        }
        const float3 f = float3(float(tint & 0xFFu), float((tint >> 8) & 0xFFu), float((tint >> 16) & 0xFFu)) / 128.0;
        color.rgb = clamp(color.rgb * f, 0.0, 1.0);
    }
    return color;
}

struct Vertex {
    packed_char3 nrm;
    uchar pad;
    uchar4 color;
    packed_float2 st;
    uint chunk;
};

struct Light {
    float4 color, pos, dir, a, k;  // (the fourths: which it is of the rays', of the place; how far it reaches; whether it's a flash)
};

struct Lights {
    Light lights[8];
    uint count, pad0, pad1, pad2;
};

struct Material {
    texture2d<float> texture;
    sampler s;
    uint textured;
    uint bright;
    texture2d<float> mask;  // (what shines) how much of it does where
    float share, rim, blur, cover;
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
    float2 flat [[center_no_perspective, function_constant(k1999)]];  // the same, by the screen alone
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
    float3 eye;
    Out o;
    o.pos = Placed(p, u.view, u.proj, eye);
    o.color = Tinted(float4(v.color) / 255.0, u.tint);
    o.st = float2(v.st);
    if (k1999) {
        o.flat = o.st;
    }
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

// The same in 1999 mode, of a texture of at most `most` texels a side (its mipmaps have it).
static float4 SampleSmall(const device Material& m, float2 st, float most) {
    const float2 size = float2(m.texture.get_width(), m.texture.get_height());
    const float smaller = max(0.0, ceil(log2(max(size.x, size.y) / most) - 0.01));
    const float2 texels = max(size / exp2(smaller), 1.0);
    float4 color = m.texture.sample(m.s, (floor(st * texels) + 0.5) / texels, level(smaller));
    color.rgb = floor(color.rgb * 31.0 + 0.5) / 31.0;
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

// What's lit past white (Outshone), cut off there; or with HDR, a share of it kept, by how
// much of the light is a shot's or a blast's. The brightest wall gets to 1.6 times white.
constant float kLitOver = 0.235;
static float4 LitOver(float4 color, float flash) {
    const float most = max3(color.r, color.g, color.b);
    const float4 cut = saturate(color);
    return kHdr && most > 1.0 ? float4(Brighter(cut.rgb, HdrLight(most), kLitOver * flash), cut.a) : cut;
}

// The material's texture times the lit color, the alpha test, and the fog. `flash`: LitOver.
static float4 Unfogged(const device Material& m, float2 st, float4 ras, float flash) {
    float4 color = m.textured != 0 ? LitOver((k1999 ? SampleSmall(m, st, kTexels) : Sample(m, st)) * ras, flash) : float4(ras.rgb * 0.5, ras.a);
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
    return color;
}

static float4 Shaded(const device Material& m, float2 st, float4 ras, float flash, float depth, float4 fog, float4 fogColor) {
    float4 color = Unfogged(m, st, ras, flash);
    color.rgb = Fogged(color.rgb, depth, fog, fogColor);
    return color;
}

// The way water mirrors (water_shader.cpp, rays_shader.cpp), seen along -`toEye`. `spread`: how much its slopes differ
// within a pixel. (The level's space, z up.)
static float3 WaterMirrors(float3 toEye, float3 n, float spread) {
    float3 back = reflect(-toEye, n);
    back.z = max(abs(back.z), 0.02) + spread * 0.35;
    return normalize(back);
}

// Only where it's solid, for its depth (the key light's view).
fragment void world_solid(Out in [[stage_in]], const device Material* materials [[buffer(4)]]) {
    const device Material& m = materials[in.record & 0xFFFFu];
    if (m.textured != 0 && round(m.texture.sample(m.s, in.st).a * in.color.a * 255.0) <= 160.0) {
        discard_fragment();
    }
}

// The blob shadows: the level again, darkened.
struct Shadow {
    float4 across[2], down;
    float fade, scorch, pad0, pad1;
};

struct ShadowUniforms {
    float4 view[3];
    float proj[8];
    float4 fog;
};

struct ShadowOut {
    float4 pos [[position]];
    float2 st;
    float3 at;  // across the blob, and down the slab
    float record [[SAME_ALL_OVER]];
    float fade [[SAME_ALL_OVER]];
    float scorch [[SAME_ALL_OVER]];
};

vertex ShadowOut shadow_vertex(uint vid [[vertex_id]], uint iid [[instance_id]],
                               const device packed_float3* positions [[buffer(0)]],
                               const device Vertex* verts [[buffer(1)]], constant ShadowUniforms& u [[buffer(2)]],
                               const device uint* records [[buffer(3)]], const device Shadow* shadows [[buffer(5)]]) {
    const float3 p = float3(positions[vid]);
    const device Shadow& s = shadows[iid];
    ShadowOut o;
    float3 eye;
    o.pos = Placed(p, u.view, u.proj, eye);  // as the level's own, to the last bit of the depth
    o.st = float2(verts[vid].st);
    o.at.x = s.across[0].x * p.x + s.across[0].y * p.y + s.across[0].z * p.z + s.across[0].w * 1.0;
    o.at.y = s.across[1].x * p.x + s.across[1].y * p.y + s.across[1].z * p.z + s.across[1].w * 1.0;
    o.at.z = s.down.x * p.x + s.down.y * p.y + s.down.z * p.z + s.down.w * 1.0;
    o.record = float(records[verts[vid].chunk]);
    o.fade = s.fade;
    o.scorch = s.scorch;
    return o;
}

// Smooth noise, 0 to 1.
static float Rough(float2 p) {
    const float2 cell = floor(p), f = p - cell, w = f * f * (3.0 - 2.0 * f);
    float corner[4];
    for (int i = 0; i < 4; i++) {
        const float2 c = cell + float2(i & 1, i >> 1);
        corner[i] = fract(sin(dot(c, float2(127.1, 311.7))) * 43758.5453);
    }
    return mix(mix(corner[0], corner[1], w.x), mix(corner[2], corner[3], w.x), w.y);
}

// A burst shell's mark at `at` (across it, 0 to 1, and down it): burnt in the middle, thrown
// outward in streaks, and nothing on what stands well above the ground or lies below.
static float Scorched(float3 at, float which) {
    const float2 p = at.xy * 2.0 - 1.0;
    const float far = length(p), height = abs(at.z * 2.0 - 1.0);
    if (far >= 1.0 || height >= 1.0) {
        return 0.0;
    }
    const float2 way = far > 0.001 ? p / far : float2(1.0, 0.0), other = float2(which * 7.31, which * 3.17);
    const float streaks = 0.65 * Rough(way * 3.5 + other) + 0.35 * Rough(way * 9.0 - other);
    const float spots = 0.5 * Rough(p * 4.0 + other) + 0.3 * Rough(p * 11.0 - other) + 0.2 * Rough(p * 27.0 + other);
    const float edge = far * (1.5 - streaks) + 0.7 * (spots - 0.5);
    const float grain = 0.6 * Rough(p * 38.0 + other) + 0.4 * Rough(p * 90.0 - other);
    const float burnt = 1.0 - smoothstep(0.1, 0.4, edge), dust = 1.0 - smoothstep(0.25, 0.8, edge);
    return (0.5 * burnt + 0.5 * dust) * (0.55 + 0.9 * smoothstep(0.2, 0.8, grain)) * 0.8 * (1.0 - smoothstep(0.8, 1.0, far)) * (1.0 - smoothstep(0.5, 1.0, height));
}

// The level's blob is a soft disk in its color, white in the middle and dark
// at the rim, and its alpha marks the disk with a hard edge. Around the disk
// the color isn't black: a CMPR block's transparent texels keep the average of
// its two colors. So the blob's strength is its red times its alpha, and with
// the clamp everything past the slab reads the transparent edge and gets
// nothing. The same again down the blob's middle column, at the height in the
// slab, so what's well above or below (a sea floor seen through water) gets
// nothing either.
fragment float4 shadow_fragment(ShadowOut in [[stage_in]], constant ShadowUniforms& u [[buffer(2)]],
                                const device Material* materials [[buffer(4)]]) {
    const device Material& blob = materials[0];
    const device Material& m = materials[uint(in.record + 0.5)];
    const float solid = m.textured != 0 ? m.texture.sample(m.s, in.st).a : 1.0;
    // Only where the chunk passes its own alpha test, so a fence darkens just
    // where it's solid.
    if (round(solid * 255.0) <= 160.0) {
        discard_fragment();
    }
    float dark;
    if (in.scorch > 0.0) {
        // (Far off, what it darkens is mostly fog.)
        dark = in.fade * Scorched(in.at, floor(in.scorch)) * (1.0 - Fogged(float3(0.0), in.pos.z, u.fog, float4(1.0)).r);
    } else {
        const float4 across = blob.texture.sample(blob.s, in.at.xy);
        const float4 down = blob.texture.sample(blob.s, float2(0.5, in.at.z));
        dark = in.fade * across.r * across.a * down.r * down.a;
    }
    if (round(dark * 255.0) <= 0.0) {
        discard_fragment();
    }
    return float4(0.0, 0.0, 0.0, dark);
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
    uchar bone, stShift, pad0, pad1;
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
    uint object, material, blended, around;
};
constant uint kRecordVertexColors = 1u << 16;
constant uint kRecordBlended = 1u << 17;

struct ObjectUniforms {
    float4 fog;
    float4 fogColor;
    uint numPoints, inHand, pad1, pad2;
    float4 points[16][2];
    float4 view[3];
};

struct Transform {
    float4 rows[3];
};

struct ObjectOut {
    float4 pos [[position]];
    float2 st;
    float2 flat [[center_no_perspective, function_constant(k1999)]];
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
        o.st = float2(short2(v.st)) * (unit * float(1u << v.stShift));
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
    const Transform m = transforms[object.transform + bone];
    const device float* proj = object.proj;
    float3 eye;
    o.pos = Placed(p, m.rows, proj, eye);
    o.record = float(iid);
    if (k1999) {
        o.flat = o.st;
    }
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

fragment void object_solid(ObjectOut in [[stage_in]], const device Record* records [[buffer(3)]],
                           const device Material* materials [[buffer(4)]]) {
    const device Material& m = materials[records[uint(in.record + 0.5)].material & 0xFFFFu];
    if (m.textured != 0 && round(m.texture.sample(m.s, in.st).a * 255.0) <= 160.0) {
        discard_fragment();
    }
}

// The motion: where what's at a pixel was in the last frame, less where it is,
// in the picture's pixels (right and down). First by the camera alone, from the
// picture's depth, which goes on as one sample a pixel; then what moved over it,
// where it's what the picture shows: at the same depth.
struct MotionView {
    float4 toLast[3];
    float proj[8], lastProj[8];
    float4 rect, lastRect;
};

struct MotionThing {
    float proj[8], lastProj[8];
    uint now, last, blended, lastBlended;
    uint view, id, how, pad;
};

struct MotionPixel {
    float2 motion [[color(0)]];
    uint id [[color(1), function_constant(kIds)]];
};

struct MotionCameraPixel {
    float2 motion [[color(0)]];
    uint id [[color(1), function_constant(kIds)]];
    float depth [[depth(any)]];
};

static float2 OnPicture(float4 clip, float4 rect) {
    return rect.xy + (clip.xy / clip.w * float2(0.5, -0.5) + 0.5) * rect.zw;
}

struct CoverOut {
    float4 pos [[position]];
};

vertex CoverOut motion_cover(uint vid [[vertex_id]]) {
    CoverOut o;
    o.pos = float4(float2((vid << 1) & 2, vid & 2) * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return o;
}

static MotionCameraPixel CameraMotion(float2 pos, float d, constant MotionView& u) {
    MotionCameraPixel o;
    o.depth = d;
    o.motion = float2(0.0);
    if (kIds) {
        o.id = 0;
    }
    if (d < 1.0 / 1024.0 || u.rect.z <= 0.0) {
        return o;  // the weapon in hand, or no scene at all
    }
    const float2 at = floor(pos) + 0.5;
    const float2 ndc = (at - u.rect.xy) / u.rect.zw * float2(2.0, -2.0) + float2(-1.0, 1.0);
    // The sky is as far as can be: only turning moves it.
    const bool sky = d >= 1.0;
    const float ez = sky ? -1.0 : u.proj[6] / (1.0 - d - u.proj[5]);
    const float3 eye = float3((-ndc.x - u.proj[2]) * ez / u.proj[1], (-ndc.y - u.proj[4]) * ez / u.proj[3], ez);
    float3 last;
    for (int r = 0; r < 3; r++) {
        last[r] = dot(u.toLast[r].xyz, eye) + (sky ? 0.0 : u.toLast[r].w);
    }
    if (last.z < 0.0) {
        const float4 clip = float4(u.lastProj[1] * last.x + u.lastProj[2] * last.z,
                                   u.lastProj[3] * last.y + u.lastProj[4] * last.z, 0.0, -last.z);
        o.motion = OnPicture(clip, u.lastRect) - at;
    }
    return o;
}

fragment MotionCameraPixel motion_camera(CoverOut in [[stage_in]], depth2d<float> depth [[texture(0)]],
                                         constant MotionView& u [[buffer(0)]]) {
    return CameraMotion(in.pos.xy, depth.read(uint2(in.pos.xy)), u);
}

fragment MotionCameraPixel motion_camera_ms(CoverOut in [[stage_in]], depth2d_ms<float> depth [[texture(0)]],
                                            constant MotionView& u [[buffer(0)]]) {
    return CameraMotion(in.pos.xy, depth.read(uint2(in.pos.xy), 0), u);
}

struct MotionOut {
    float4 pos [[position]];
    float4 now, last;
    float thing [[SAME_ALL_OVER]];
};

// (The place now is worked out as object_vertex does, to the last bit.)
vertex MotionOut motion_vertex(uint vid [[vertex_id]], uint iid [[instance_id]],
                               const device packed_float3* positions [[buffer(0), function_constant(kRigid)]],
                               const device SkinVertex* skin [[buffer(1), function_constant(kSkinned)]],
                               const device MotionThing* things [[buffer(2)]],
                               const device MotionView* views [[buffer(3)]],
                               const device Transform* transforms [[buffer(4)]],
                               const device Transform* lastTransforms [[buffer(5)]],
                               const device BlendedVertex* blended [[buffer(6), function_constant(kSkinned)]],
                               const device BlendedVertex* lastBlended [[buffer(7), function_constant(kSkinned)]]) {
    const device MotionThing& thing = things[iid];
    float3 p, pLast;
    uint bone = 0;
    if (kSkinned) {
        const SkinVertex v = skin[vid];
        p = pLast = float3(short3(v.pos));
        if (thing.blended != ~0u) {
            p = pLast = float3(short3(blended[vid + thing.blended].pos));
        }
        if (thing.lastBlended != ~0u) {
            pLast = float3(short3(lastBlended[vid + thing.lastBlended].pos));
        }
        const float unit = 1.0 / 16384.0;
        p *= unit;
        pLast *= unit;
        bone = v.bone;
    } else {
        p = pLast = float3(positions[vid]);
    }
    const Transform m = transforms[thing.now + bone];
    const device float* proj = thing.proj;
    float3 eye, eyeLast;
    MotionOut o;
    o.pos = Placed(p, m.rows, proj, eye);
    o.now = o.last = o.pos;
    if (thing.how == 0) {
        const Transform before = lastTransforms[thing.last + bone];
        const device float* lastProj = thing.lastProj;
        o.last = Placed(pLast, before.rows, lastProj, eyeLast);
    } else if (thing.how == 1) {
        const device MotionView& view = views[thing.view];
        const device float* lastProj = view.lastProj;
        o.last = Placed(eye, view.toLast, lastProj, eyeLast);
    }
    o.thing = float(iid);
    return o;
}

// (Drawn twice, a triangle's depth at a pixel differs in the last bits. As much
// as a twentieth of the way to the next pixel's is still the same one.)
static MotionPixel ThingMotion(MotionOut in, float shown, const device MotionThing* things,
                               const device MotionView* views) {
    if (abs(in.pos.z - shown) > 2e-7 + 0.05 * fwidth(in.pos.z)) {
        discard_fragment();
    }
    const device MotionThing& thing = things[uint(in.thing + 0.5)];
    const device MotionView& view = views[thing.view];
    MotionPixel o;
    o.motion = in.last.w > 0.0 && thing.how != 2 ? OnPicture(in.last, view.lastRect) - OnPicture(in.now, view.rect)
                                                 : float2(0.0);
    if (kIds) {
        o.id = thing.id;
    }
    return o;
}

fragment MotionPixel motion_fragment(MotionOut in [[stage_in]], depth2d<float> depth [[texture(0)]],
                                     const device MotionThing* things [[buffer(2)]],
                                     const device MotionView* views [[buffer(3)]]) {
    return ThingMotion(in, depth.read(uint2(in.pos.xy)), things, views);
}

fragment MotionPixel motion_fragment_ms(MotionOut in [[stage_in]], depth2d_ms<float> depth [[texture(0)]],
                                        const device MotionThing* things [[buffer(2)]],
                                        const device MotionView* views [[buffer(3)]]) {
    return ThingMotion(in, depth.read(uint2(in.pos.xy), 0), things, views);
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
    uint material, kind;
    float4 look, tint, height, more;
};

struct ParticleUniforms {
    float proj[8];
    float4 fog;
    float4 fogColor;
    float4 light, dim;
    uint divisor, haze, pad[2];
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
    ParticleOut o;
    o.pos = Placed(at.pos, e.place, u.proj, eye);
    o.color = at.color / 255.0;
    o.st = float2(corner == 1 || corner == 2 ? 1.0 : 0.0, corner < 2 ? 0.0 : 1.0);
    o.material = float(e.material);
    return o;
}

// Twice as bright as the texture, and four times as solid.
static float4 ParticleColor(ParticleOut in, constant ParticleUniforms& u, const device Material* materials,
                            float3 dim = 1.0) {
    const device Material& m = materials[uint(in.material + 0.5)];
    float4 color = m.textured != 0 ? Sample(m, in.st) : float4(1.0);
    color = saturate(color * in.color * float4(2.0, 2.0, 2.0, 4.0));
    color.rgb = Fogged(color.rgb * dim, in.pos.z, u.fog, u.fogColor);
    return color;
}

// (Dust, spray and steam are as dark as the night they're in; what adds its color shines.)
fragment float4 particle_fragment(ParticleOut in [[stage_in]], constant ParticleUniforms& u [[buffer(2)]],
                                  const device Material* materials [[buffer(3)]]) {
    return ParticleColor(in, u, materials, u.dim.rgb);
}

// One that takes its color away, into a float picture: down to nothing at the
// least, as 8 bits stop.
fragment float4 particle_taken(ParticleOut in [[stage_in]], float4 there [[color(0)]],
                               constant ParticleUniforms& u [[buffer(2)]],
                               const device Material* materials [[buffer(3)]]) {
    return float4(max(there.rgb - ParticleColor(in, u, materials).rgb, 0.0), there.a);
}

// One that adds its color, into a float picture (or with it, the particle buffer): up to
// white at the most, as 8 bits stop, or what's there if that's brighter (hdr.h).
fragment float4 particle_added(ParticleOut in [[stage_in]], float4 there [[color(0)]],
                               constant ParticleUniforms& u [[buffer(2)]],
                               const device Material* materials [[buffer(3)]]) {
    const float4 color = ParticleColor(in, u, materials);
    return float4(min(there.rgb + color.rgb * color.a, max(there.rgb, 1.0)), there.a);
}

// Flat things: the sky, bullet holes, tracers, pictures on the screen.
struct FlatVertex {
    packed_float3 pos;
    uchar4 color;
    packed_float2 st;
    uint material;
};

struct FlatUniforms {
    float4 view[3];
    float proj[8];
    float4 fog;
    float4 fogColor;
    uint tint;
    float over;  // with HDR, how many times white what's bright is
    uint pad0, pad1;
};

struct FlatOut {
    float4 pos [[position]];
    float4 color;
    float2 st;
    float material [[SAME_ALL_OVER]];
};

vertex FlatOut flat_vertex(uint vid [[vertex_id]], const device FlatVertex* verts [[buffer(0)]],
                           constant FlatUniforms& u [[buffer(1)]]) {
    const FlatVertex v = verts[vid];
    float3 eye;
    FlatOut o;
    o.pos = Placed(float3(v.pos), u.view, u.proj, eye);
    o.color = Tinted(float4(v.color) / 255.0, u.tint);
    o.st = float2(v.st);
    o.material = float(v.material);
    return o;
}

fragment float4 flat_fragment(FlatOut in [[stage_in]], constant FlatUniforms& u [[buffer(1)]],
                              const device Material* materials [[buffer(2)]]) {
    const device Material& m = materials[uint(in.material + 0.5)];
    // (Only the scene's textures are small. What's on the screen, letters above all, is
    // shown at half its size: a level sharper, so four texels make a pixel wherever it is.)
    float4 color = float4(1.0);
    if (m.textured != 0) {
        color = !k1999                ? Sample(m, in.st)
                : u.proj[0] == 0.0 ? SampleSmall(m, in.st, kSkyTexels)
                                   : m.texture.sample(m.s, in.st, bias(-1.0));
    }
    const float4 bright = m.bright == 0 ? float4(1.0) : m.bright == 1 ? float4(2.0) : float4(2.0, 2.0, 2.0, 4.0);
    color = saturate(color * in.color * bright);
    color.rgb = Brighter(color.rgb, u.over, smoothstep(0.6, 1.0, max3(color.r, color.g, color.b)));
    color.rgb = Fogged(color.rgb, in.pos.z, u.fog, u.fogColor);
    return color;
}

// The sky the GPU drew (sky.mm): a box around the eye, each place on it a direction.
struct SkyOut {
    float4 pos [[position]];
    float3 dir;
};

vertex SkyOut sky_vertex(uint vid [[vertex_id]], constant FlatUniforms& u [[buffer(1)]]) {
    const float2 p = float2(vid % 6 == 1 || vid % 6 == 2 || vid % 6 == 4 ? 1.0 : -1.0, vid % 6 >= 2 && vid % 6 != 3 ? 1.0 : -1.0);
    const uint face = vid / 6;
    const float ahead = face < 3 ? 1.0 : -1.0;
    SkyOut o;
    o.dir = face % 3 == 0 ? float3(ahead, p) : face % 3 == 1 ? float3(p.x, ahead, p.y) : float3(p, ahead);
    float3 eye;
    o.pos = Placed(o.dir, u.view, u.proj, eye);
    return o;
}

struct SkyShine {
    float4 sun;  // the way to it, and its disk's radius
    float over;
    uint moon, pad0, pad1;
};

// How many times brighter a place of the sky is with HDR. The sky's own brightness there
// says how much a cloud hides.
static float SkyShone(float3 sky, float3 dir, constant SkyShine& u) {
    const float off = distance(normalize(dir), u.sun.xyz), bright = max3(sky.r, sky.g, sky.b);
    const float disk = smoothstep(1.25, 1.0, off / u.sun.w);
    if (u.moon != 0) {
        // (A clear one is drawn with seven tenths of white's light where it's brightest, its seas with less.)
        return 1.0 + (max(u.over / 0.72, 1.0) - 1.0) * disk * smoothstep(0.38, 0.55, bright);
    }
    // The sun, and less and less of that around it, where the air or a cloud's edge is bright.
    const float around = 0.22 * exp(-off * off / (0.105 * 0.105)) * smoothstep(0.7, 0.95, bright);
    return 1.0 + (u.over - 1.0) * max(disk * smoothstep(0.85, 1.0, bright), around);
}

fragment float4 sky_fragment(SkyOut in [[stage_in]], constant FlatUniforms& u [[buffer(1)]],
                             constant SkyShine& shine [[buffer(3)]],
                             texturecube<float> sky [[texture(0)]], sampler s [[sampler(0)]]) {
    float3 dir = in.dir;
    if (k1999) {  // the middle of a texel of a small one
        const float3 size = abs(dir);
        const float most = max3(size.x, size.y, size.z);
        dir = select((floor(dir / most * (kSkyTexels * 0.5)) + 0.5) / (kSkyTexels * 0.5), sign(dir), size >= most);
    }
    const float3 drawn = sky.sample(s, dir).rgb;
    float4 color = Tinted(float4(drawn, 1.0), u.tint);
    if (kHdr && shine.over > 1.0 && shine.sun.w > 0.0) {
        const float most = max(max3(color.r, color.g, color.b), 1e-3);
        color.rgb *= HdrCoded(HdrLight(most) * SkyShone(drawn, in.dir, shine)) / most;
    }
    return float4(Fogged(color.rgb, in.pos.z, u.fog, u.fogColor), 1.0);
}

// A movie: what its blue and red planes add to each color comes halved and
// raised by a half in all (movie.mm).
fragment float4 movie_fragment(FlatOut in [[stage_in]], constant FlatUniforms& u [[buffer(1)]],
                               texture2d<float> bright [[texture(0)]], texture2d<float> blue [[texture(1)]],
                               texture2d<float> red [[texture(2)]]) {
    constexpr sampler s(filter::linear, address::clamp_to_edge);
    const float2 gb = blue.sample(s, in.st).rg, rg = red.sample(s, in.st).rg;
    const float3 tint = (float3(rg.r, gb.r + rg.g, gb.g) - 0.5) * 2.0;
    return float4(Fogged(saturate(bright.sample(s, in.st).r + tint), in.pos.z, u.fog, u.fogColor), 1.0);
}
)msl";

// What's lit, which may ask the rays' answers (rays_shader.cpp, compiled between the
// two) whether a light reaches it.
const char kSurfaceShaderSource[] = R"msl(
// How what shines lies, for the rays (rays.h ShinePass): the way it mirrors, in eye
// space, as two numbers; how much that turns from a pixel to the next, as it does on what's
// round; and 1, and half of how blurred. How
// far ahead it is, and how much of the light it mirrors.
struct ShineLies {
    float4 way [[color(0)]];
    float2 ahead [[color(1)]];
};

static ShineLies LiesAt(float3 eye, float3 n, const device Material& m) {
    const float3 toEye = -normalize(eye);
    n = dot(n, toEye) < 0.0 ? -n : n;
    const float3 way = reflect(-toEye, n);
    // (An octahedron's faces laid flat.)
    float2 flat = way.xy / (abs(way.x) + abs(way.y) + abs(way.z));
    flat = way.z >= 0.0 ? flat : (1.0 - abs(flat.yx)) * select(float2(-1.0), float2(1.0), flat >= 0.0);
    const float share = mix(m.share, m.rim, pow(1.0 - saturate(dot(n, toEye)), 5.0));
    const float turns = min(max(length(dfdx(way)), length(dfdy(way))), 0.5);
    return {float4(flat, turns, 1.0 + min(m.blur, 0.99) * 0.5), float2(-eye.z, share)};
}

fragment ShineLies world_lies(Out in [[stage_in]], const device Material* materials [[buffer(4)]]) {
    const device Material& m = materials[in.record & 0xFFFFu];
    if (m.texture.sample(m.s, in.st).a * in.color.a <= (kBlended ? 0.02 : 160.5 / 255.0)) {
        discard_fragment();
    }
    // (Panes and plates are flat, whatever the corners' normals say.)
    return LiesAt(in.eye, normalize(cross(dfdx(in.eye), dfdy(in.eye))), m);
}

fragment ShineLies object_lies(ObjectOut in [[stage_in]], const device Record* records [[buffer(3)]],
                               const device Material* materials [[buffer(4)]]) {
    const device Material& m = materials[records[uint(in.record + 0.5)].material & 0xFFFFu];
    if (m.texture.sample(m.s, in.st).a <= 160.5 / 255.0) {
        discard_fragment();
    }
    return LiesAt(in.eye, normalize(in.nrm), m);
}

// Lays the light it mirrors over a pixel's color. `share`: how much of it.
static float4 Laid(float4 color, float3 light, float share, float cover) {
    // (What it mirrors gets to white at the most, but over what's brighter it goes too.)
    const float over = kHdr ? max(max3(color.r, color.g, color.b), 1.0) : 1.0;
    color.rgb /= over;
    // (What's seen through stays so, but for what it mirrors.)
    const float alpha = kBlended ? color.a + share * (1.0 - color.a) : 1.0;
    const float3 sum = color.rgb * color.rgb * (kBlended ? color.a : 1.0) * (1.0 - share * cover) + light * share;
    return float4(sqrt(saturate(sum / max(alpha, 1e-3))) * over, kBlended ? alpha : color.a);
}

// The same for the weapon in hand and what's small, which mirror what's around them
// (rays_around) by the way each pixel faces. At the picture's own size: an edge that's
// rounded off within a few pixels mirrors half the room, lamps and all, so it takes what
// all of that comes to, never one point of it.
static float4 ShoneAround(float4 color, const device Material& m, float2 st, float3 eye, float3 n,
                          constant ObjectUniforms& u, texturecube_array<float> around, uint which) {
    constexpr sampler s(filter::linear, mip_filter::linear);
    const float3 toEye = -normalize(eye);
    n = normalize(n);
    n = dot(n, toEye) < 0.0 ? -n : n;
    const float share = mix(m.share, m.rim, pow(1.0 - saturate(dot(n, toEye)), 5.0)) * m.mask.sample(m.s, st).r;
    const float3 to = reflect(-toEye, n), way = u.view[0].xyz * to.x + u.view[1].xyz * to.y + u.view[2].xyz * to.z;
    float3 far = dfdx(way), near = dfdy(way);
    if (dot(far, far) < dot(near, near)) {
        const float3 other = far;
        far = near;
        near = other;
    }
    // (An edge turns one way only: looks along that, and stays sharp along the edge.)
    constexpr float kMost = 8.0;
    const float most = min(length(far), 1.0), texel = 2.0 / float(around.get_width());
    const float wide = max3(m.blur * 0.25, length(near) * 0.5, most / kMost), looks = clamp(ceil(most / wide), 1.0, kMost);
    const float smaller = log2(max(wide / texel, 1.0));
    far *= most / max(length(far), 1e-6);
    float3 light = 0.0;
    for (float i = 0.5; i < looks; i += 1.0) {
        light += around.sample(s, way + far * (i / looks - 0.5), (which & 0xFFFFu) - 1, level(smaller)).rgb;
    }
    return Laid(color, light / looks, share * float(which >> 16) / 255.0, m.cover);
}

// Lays what a pixel mirrors over its color, as light: `colors` and `shows` are the rays'
// answers (rays_shine).
static float4 Shone(float4 color, const device Material& m, float2 st, float2 pixel, texture2d<float> colors,
                    texture2d<float> shows) {
    constexpr sampler s(filter::linear, mip_filter::linear, address::clamp_to_edge);
    const float2 at = pixel * 0.5 / float2(colors.get_width(), colors.get_height());
    // (At an edge some of the places around weren't seen. Farther out, some were.)
    float least = 0.0;
    float4 there = shows.sample(s, at, level(0.0));
    while (there.x < 0.05 && least < 3.0) {
        least += 1.0;
        there = shows.sample(s, at, level(least));
    }
    if (there.x < 0.001) {
        return color;
    }
    there /= there.x;
    const float4 light = colors.sample(s, at, level(max(least, there.y)));
    return Laid(color, light.rgb / max(light.a, 1e-3), m.mask.sample(m.s, st).r * saturate(there.z), m.cover);
}

fragment float4 world_fragment(Out in [[stage_in]], constant Uniforms& u [[buffer(2)]],
                               const device Material* materials [[buffer(4)]],
                               const device Lights* lights [[buffer(5)]],
                               texture2d<uint> places [[texture(0), function_constant(kRays)]],
                                texture2d<float> mirrored [[texture(1), function_constant(kShine)]],
                                texture2d<float> mirrors [[texture(2), function_constant(kShine)]]) {
    float4 ras = in.color;
    float flash = 0.0;  // how much of the light is a flash's
    if (kLit) {
        // The baked color, plus the lights near the chunk.
        const float len = length(in.nrm);
        const float3 nrm = len > 0.0 ? in.nrm * (in.nrmLength / len) : in.nrm;
        LightsSeen seen;
        if (kRays) {
            seen = SeenFrom(places, in.pos.xy, -in.eye.z);
        }
        const device Lights& set = lights[in.record >> 16];
        for (uint l = 0; l < set.count; l++) {
            const Light light = set.lights[l];
            float3 dir = light.pos.xyz - in.eye;
            const float dist2 = dot(dir, dir), dist = sqrt(dist2);
            dir *= dist > 0.0 ? 1.0 / dist : 0.0;
            const float cosine = max(dot(dir, light.dir.xyz), 0.0);
            const float angle = light.a.x + light.a.y * cosine + light.a.z * cosine * cosine;
            const float distance = light.k.x + light.k.y * dist + light.k.z * dist2;
            float much = max(angle, 0.0) / (distance != 0.0 ? distance : 1.0) * max(dot(dir, nrm), 0.0);
            if (kRays && light.pos.w >= 0.0) {
                // (It ends where the rays do, not wherever the chunk does.)
                const float far = dist2 / (light.dir.w * light.dir.w), left = saturate(1.0 - far * far);
                much *= left * left * LightReaches(seen, uint(light.pos.w));
            }
            ras += much * light.color;
            flash += much * light.a.w * max3(light.color.r, light.color.g, light.color.b);
        }
        if (kHdr) {
            const float3 more = ras.rgb - in.color.rgb;
            flash = saturate(flash / max(max3(more.r, more.g, more.b), 1e-4));
        }
        ras = kRays ? float4(Outshone(in.color.rgb, ras.rgb - in.color.rgb), saturate(ras.a)) : saturate(ras);
    }
    const device Material& m = materials[in.record & 0xFFFFu];
    if (kShine) {
        const float4 color = Shone(Unfogged(m, in.st, ras, flash), m, in.st, in.pos.xy, mirrored, mirrors);
        return float4(Fogged(color.rgb, in.pos.z, u.fog, u.fogColor), color.a);
    }
    return Shaded(m, k1999 ? mix(in.st, in.flat, kBend) : in.st, ras, flash, in.pos.z, u.fog, u.fogColor);
}

// The game's lights: up to three from the level (or, under the original
// lighting, the strongest near light for one of them), which corrected
// lighting takes as directions and the original as places, and corrected
// lighting's point lights.
static float4 ObjectLit(const device Object& object, float3 eye, float3 nrm, constant ObjectUniforms& u, LightsSeen seen,
                        thread float& flash) {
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
    float3 points = 0.0;
    if (kCorrected) {
        for (uint p = 0; p < u.numPoints; p++) {
            const float4 at = u.points[p][0];
            const float3 d = at.xyz - eye;
            const float dist2 = dot(d, d);
            const float weight = 1.0 - dist2 / (at.w * at.w);
            if (weight > 0.0 && dist2 > 0.0) {
                const float much = weight * max(dot(d * rsqrt(dist2), nrm), 0.0);
                if (kRays) {
                    const float3 more = u.points[p][1].rgb * much * LightReaches(seen, p);
                    points += more;
                    flash += u.points[p][1].w * max3(more.r, more.g, more.b);
                } else {
                    accum.rgb += u.points[p][1].rgb * much;
                }
            }
        }
    }
    flash = kHdr ? saturate(flash / max(max3(points.r, points.g, points.b), 1e-4)) : 0.0;
    accum = kRays ? float4(Outshone(saturate(accum.rgb), points), saturate(accum.a)) : saturate(accum);
    float4 color = object.material * accum;
    if (kCorrected) {
        color.a = object.material.a;  // fading evenly, not lit
    }
    return color;
}

fragment float4 object_fragment(ObjectOut in [[stage_in]], constant ObjectUniforms& u [[buffer(2)]],
                                const device Record* records [[buffer(3)]],
                                const device Material* materials [[buffer(4)]],
                                const device Object* objects [[buffer(5)]],
                                const device uint2& hand [[buffer(10), function_constant(kRays)]],
                                texture2d<uint> places [[texture(0), function_constant(kRays)]],
                                texture2d<float> mirrored [[texture(1), function_constant(kShine)]],
                                texture2d<float> mirrors [[texture(2), function_constant(kShine)]],
                                texturecube_array<float> around [[texture(3), function_constant(kAround)]]) {
    const Record record = records[uint(in.record + 0.5)];
    float4 ras;
    float flash = 0.0;
    if (kLit) {
        // The normal interpolated, at the length the original lighting had it.
        const float len = length(in.nrm);
        const float3 nrm = len > 0.0 ? in.nrm * ((kCorrected ? 1.0 : in.nrmLength) / len) : in.nrm;
        LightsSeen seen;
        if (kRays) {
            seen = SeenFrom(places, in.pos.xy, -in.eye.z);
            if (u.inHand != 0) {
                seen.seen[0] = uint4(hand.x);
                seen.seen[1] = uint4(hand.y);
            }
        }
        ras = ObjectLit(objects[record.object], in.eye, nrm, u, seen, flash);
    } else {
        ras = in.color;
    }
    const device Material& m = materials[record.material & 0xFFFFu];
    if (kShine || kAround) {
        const float4 plain = Unfogged(m, in.st, ras, flash);
        const float4 color = kAround ? ShoneAround(plain, m, in.st, in.eye, in.nrm, u, around, record.around)
                                     : Shone(plain, m, in.st, in.pos.xy, mirrored, mirrors);
        return float4(Fogged(color.rgb, in.pos.z, u.fog, u.fogColor), color.a);
    }
    return Shaded(m, k1999 ? mix(in.st, in.flat, kBend) : in.st, ras, flash, in.pos.z, u.fog, u.fogColor);
}

)msl";

}  // namespace frontline::render
