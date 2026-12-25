// The effects' shaders (effects.mm): the particle buffer, ambient occlusion and
// the color grade, each a triangle over the whole picture.

namespace frontline::render {

extern const char kEffectShaderSource[] = R"msl(
#include <metal_stdlib>
using namespace metal;

struct BlitOut {
    float4 pos [[position]];
    float2 uv;
};

vertex BlitOut blit_vertex(uint vid [[vertex_id]]) {
    float2 uv = float2((vid << 1) & 2, vid & 2);
    BlitOut o;
    o.pos = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    o.uv = uv;
    return o;
}

// Rewritten's particle buffer (effects.mm): heavy smoke is drawn into a
// smaller buffer and laid over the picture. `divisor`: the picture's pixels along a
// buffer pixel's side. `size`: the buffer's size in the picture's pixels.
struct ParticleUniforms {
    uint divisor;
    uint negative;
    float2 size;
};

struct ParticleDepthOut {
    float4 color [[color(0)]];
    float depth [[depth(any)]];
};

// The buffer's depth: the farthest of the picture's under each of its pixels, so
// a particle shows wherever it shows in any of them.
fragment ParticleDepthOut particle_depth(BlitOut in [[stage_in]], depth2d<float> depth [[texture(0)]],
                                         constant ParticleUniforms& u [[buffer(0)]]) {
    const uint2 base = uint2(in.pos.xy) * u.divisor;
    const uint2 last = uint2(depth.get_width() - 1, depth.get_height() - 1);
    float z = 0.0;
    for (uint y = 0; y < u.divisor; y++) {
        for (uint x = 0; x < u.divisor; x++) {
            z = max(z, depth.read(min(base + uint2(x, y), last)));
        }
    }
    ParticleDepthOut o;
    o.color = float4(0.0);
    o.depth = z;
    return o;
}

fragment ParticleDepthOut particle_depth_ms(BlitOut in [[stage_in]], depth2d_ms<float> depth [[texture(0)]],
                                            constant ParticleUniforms& u [[buffer(0)]]) {
    const uint2 base = uint2(in.pos.xy) * u.divisor;
    const uint2 last = uint2(depth.get_width() - 1, depth.get_height() - 1);
    float z = 0.0;
    for (uint y = 0; y < u.divisor; y++) {
        for (uint x = 0; x < u.divisor; x++) {
            z = max(z, depth.read(min(base + uint2(x, y), last), 0));
        }
    }
    ParticleDepthOut o;
    o.color = float4(0.0);
    o.depth = z;
    return o;
}

// The buffer over the picture. Its color is what the particles add (less what
// they take away: `negative` gives that part, to subtract), and its alpha how
// much of what was behind them still shows.
fragment float4 particle_composite(BlitOut in [[stage_in]], texture2d<float> particles [[texture(0)]],
                                   constant ParticleUniforms& u [[buffer(0)]]) {
    constexpr sampler s(filter::linear, address::clamp_to_edge);
    const float4 c = particles.sample(s, in.pos.xy / u.size);
    return u.negative != 0 ? float4(max(-c.rgb, 0.0), 1.0) : float4(max(c.rgb, 0.0), c.a);
}

// The same, taking away in a float picture, down to nothing at the least.
fragment float4 particle_take(BlitOut in [[stage_in]], float4 there [[color(0)]],
                              texture2d<float> particles [[texture(0)]], constant ParticleUniforms& u [[buffer(0)]]) {
    constexpr sampler s(filter::linear, address::clamp_to_edge);
    const float4 c = particles.sample(s, in.pos.xy / u.size);
    return float4(max(there.rgb - max(-c.rgb, 0.0), 0.0), there.a);
}

// The buffer over a float picture. What it adds stops at white, as 8 bits do, but
// for what's brighter by itself (hdr.h).
fragment float4 particle_over(BlitOut in [[stage_in]], float4 there [[color(0)]],
                              texture2d<float> particles [[texture(0)]], constant ParticleUniforms& u [[buffer(0)]]) {
    constexpr sampler s(filter::linear, address::clamp_to_edge);
    const float4 c = particles.sample(s, in.pos.xy / u.size);
    const float3 more = max(c.rgb, 0.0);
    return float4(min(more + there.rgb * c.a, max(max(more, there.rgb), 1.0)), there.a);
}

// Rewritten's ambient occlusion (effects.mm): creases and
// the ground under things are darkened, from the picture's depth alone. The
// occlusion is worked out at half size (ao_fragment), smoothed without
// crossing edges (ao_blur) and multiplied into the picture (ao_composite),
// before anything see-through is drawn.
struct AoUniforms {
    float4 proj;    // the projection's x scale and offset, y scale and offset (View::projection)
    float4 depth;   // its z scale and offset; the viewport's near and far
    float4 rect;    // the viewport in the picture's pixels: x, y, width, height
    float4 fog;     // View::fog
    float4 shape;   // radius (world units), strength, how far it reaches (world units), fog type
    float4 size;    // the picture's size in pixels
};

// The eye-space point of a picture's pixel at depth `d`.
static float3 AoEye(float2 pixel, float d, constant AoUniforms& u) {
    const float z = (d - u.depth.z) / (u.depth.w - u.depth.z);
    const float ez = u.depth.y / (1.0 - z - u.depth.x);
    const float2 ndc = (pixel - u.rect.xy) / u.rect.zw * float2(2.0, -2.0) + float2(-1.0, 1.0);
    return float3((-ndc.x - u.proj.y) * ez / u.proj.x, (-ndc.y - u.proj.w) * ez / u.proj.z, ez);
}

#define AO_SHADERS(NAME, DEPTH_T) \
static float3 NAME##_at(DEPTH_T depth, float2 pixel, constant AoUniforms& u) { \
    const float2 last = u.rect.xy + u.rect.zw - 1.0; \
    const float2 p = clamp(floor(pixel), u.rect.xy, last); \
    return AoEye(p + 0.5, depth.read(uint2(p), 0), u); \
} \
/* r: what stays lit, 1 for all of it. g: the eye-space depth, for the blur. */ \
fragment float4 NAME(BlitOut in [[stage_in]], DEPTH_T depth [[texture(0)]], constant AoUniforms& u [[buffer(0)]]) { \
    const float2 c = floor(in.pos.xy) * 2.0 + 0.5; \
    const float d = depth.read(uint2(min(c, u.size.xy - 1.0)), 0); \
    const float3 p = NAME##_at(depth, c, u); \
    if (d >= 0.99999 || any(c < u.rect.xy) || any(c >= u.rect.xy + u.rect.zw) || -p.z > u.shape.z) { \
        return float4(1.0, -p.z, 0.0, 1.0); \
    } \
    /* The surface's normal from its neighbors, taking each way the side */ \
    /* that stays on the surface. */ \
    const float3 px = NAME##_at(depth, c + float2(1.0, 0.0), u), mx = NAME##_at(depth, c - float2(1.0, 0.0), u); \
    const float3 py = NAME##_at(depth, c + float2(0.0, 1.0), u), my = NAME##_at(depth, c - float2(0.0, 1.0), u); \
    const float3 dx = abs(px.z - p.z) < abs(p.z - mx.z) ? px - p : p - mx; \
    const float3 dy = abs(py.z - p.z) < abs(p.z - my.z) ? py - p : p - my; \
    float3 n = normalize(cross(dx, dy)); \
    if (dot(n, p) > 0.0) n = -n; \
    /* Eight points around it on the screen, out to `radius` in the world, */ \
    /* turned by a pattern that repeats every four pixels (ao_blur's size). */ \
    const float radius = u.shape.x; \
    const float pixels = min(radius * u.proj.x * u.rect.z * 0.5 / -p.z, 0.15 * u.rect.w); \
    if (pixels < 1.5) { \
        return float4(1.0, -p.z, 0.0, 1.0); \
    } \
    const uint2 cell = uint2(in.pos.xy) & 3u; \
    const float turn = float(((cell.x + cell.y * 4u) * 7u) & 15u) * (6.2831853 / 16.0); \
    float sum = 0.0; \
    for (int i = 0; i < 8; i++) { \
        const float a = turn + float(i) * 2.3999632; \
        const float r = pixels * (float(i) + 0.75) / 8.0; \
        const float3 v = NAME##_at(depth, c + float2(cos(a), sin(a)) * r, u) - p; \
        const float len = length(v) + 1e-4; \
        /* How far it rises above the surface, and nothing from out of reach. */ \
        sum += saturate(dot(v, n) / len - 0.08) * saturate(1.0 - len / radius); \
    } \
    /* Less with distance, and only the surface's share where fog lies over */ \
    /* it: the fog was drawn with it, and darkening that would darken the haze. */ \
    float keep = u.shape.y * saturate(2.0 - 2.0 * -p.z / u.shape.z); \
    if (uint(u.shape.w) >= 2) { \
        const float z = min(floor(d * 16777216.0), 16777215.0); \
        const float ze = u.fog.x * 16777216.0 / (u.fog.y - floor(z / exp2(u.fog.w))); \
        keep *= 1.0 - clamp(ze - u.fog.z, 0.0, 1.0); \
    } \
    return float4(1.0 - keep * saturate(sum * (3.5 / 8.0)), -p.z, 0.0, 1.0); \
}
AO_SHADERS(ao_fragment, depth2d<float>)
AO_SHADERS(ao_fragment_ms, depth2d_ms<float>)

// Sixteen of ao_fragment's pixels, the turning pattern's size, weighed by how
// near their depths are to this one's: an edge keeps its own side's.
fragment float4 ao_blur(BlitOut in [[stage_in]], texture2d<float> ao [[texture(0)]]) {
    const int2 at = int2(in.pos.xy);
    const int2 last = int2(ao.get_width() - 1, ao.get_height() - 1);
    const float ez = ao.read(uint2(at)).g;
    float sum = 0.0, weight = 0.0;
    for (int y = -2; y < 2; y++) {
        for (int x = -2; x < 2; x++) {
            const float4 t = ao.read(uint2(clamp(at + int2(x, y), int2(0), last)));
            const float w = saturate(1.0 - abs(t.g - ez) / (0.04 * ez + 0.05)) + 1e-3;
            sum += t.r * w;
            weight += w;
        }
    }
    return float4(sum / weight, 0.0, 0.0, 1.0);
}

// Over the picture, which is multiplied by it (or, shown alone, replaced).
fragment float4 ao_composite(BlitOut in [[stage_in]], texture2d<float> ao [[texture(0)]],
                             constant AoUniforms& u [[buffer(0)]]) {
    constexpr sampler s(filter::linear, address::clamp_to_edge);
    const float lit = ao.sample(s, in.pos.xy / u.size.xy).r;
    return float4(lit, lit, lit, 1.0);
}

// Rewritten's color palette (color_grade.h): the picture's color, read where it is
// (each sample, with MSAA), graded. In the game's gamma space: white balance
// and exposure, contrast around a mid gray, saturation with more for the
// least colorful pixels (vibrance), and tints for the darks and the brights.
struct GradeUniforms {
    float4 gain;        // rgb gains; a contrast
    float4 shape;       // saturation, vibrance, pivot, split
    float4 shadows;
    float4 highlights;
};

fragment float4 grade_fragment(BlitOut in [[stage_in]], float4 efb [[color(0)]],
                               constant GradeUniforms& u [[buffer(0)]]) {
    if (in.pos.x < u.shape.w) {
        return efb;
    }
    // (What's brighter than white is graded as the color it is, and stays as bright.)
    const float over = max(max3(efb.r, efb.g, efb.b), 1.0);
    float3 c = efb.rgb / over * u.gain.rgb;
    c = (c - u.shape.z) * u.gain.a + u.shape.z;
    const float l = dot(c, float3(0.2126, 0.7152, 0.0722));
    const float chroma = max(c.r, max(c.g, c.b)) - min(c.r, min(c.g, c.b));
    c = l + (c - l) * (u.shape.x * (1.0 + u.shape.y * (1.0 - saturate(chroma))));
    const float t = saturate(l);
    c += u.shadows.rgb * ((1.0 - t) * (1.0 - t)) + u.highlights.rgb * (t * t);
    return float4(saturate(c) * over, efb.a);
}
)msl";

}  // namespace frontline::render
