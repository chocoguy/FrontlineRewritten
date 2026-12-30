// The outputs' shaders (outputs.mm): the frame put together from its picture and
// the HUD's layer (in 1999 mode's colors, if it's on), an output shown instead, and the
// motion's check.

namespace frontline::render {

extern const char kOutputShaderSource[] = R"msl(
#include <metal_stdlib>
using namespace metal;

struct CoverOut {
    float4 pos [[position]];
};

vertex CoverOut cover_vertex(uint vid [[vertex_id]]) {
    CoverOut o;
    o.pos = float4(float2((vid << 1) & 2, vid & 2) * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return o;
}

// The HUD's layer, to be blended over the picture (its colors are times what
// they cover already).
fragment float4 layer_over(CoverOut in [[stage_in]], texture2d<float> layer [[texture(0)]]) {
    return layer.read(uint2(in.pos.xy));
}

struct FinishUniforms {
    float4 toLight[3];  // from the first view's eye space to the light's picture: across, down, depth
    float4 proj;        // that view's projection: x scale and offset, y scale and offset
    float4 depth;       // its z scale and offset
    float4 rect;        // its viewport
    uint layer, old, pad0, pad1;
};

// 1999 mode: 15-bit color, with the pattern the consoles of then spread what's lost over,
// four pixels wide.
static float3 In15Bits(float3 color, uint2 at) {
    constexpr int kSpread[16] = {-4, 0, -3, 1, 2, -2, 3, -1, -3, 1, -4, 0, 3, -1, 2, -2};
    const float add = float(kSpread[(at.y & 3) * 4 + (at.x & 3)]);
    return floor(clamp(round(saturate(color) * 255.0) + add, 0.0, 255.0) / 8.0) / 31.0;
}

fragment float4 finish_picture(CoverOut in [[stage_in]], texture2d<float> picture [[texture(0)]],
                               texture2d<float> layer [[texture(1)]], constant FinishUniforms& u [[buffer(0)]]) {
    const uint2 at = uint2(in.pos.xy);
    float3 color = picture.read(at).rgb;
    if (u.layer != 0) {
        const float4 over = layer.read(at);
        color = over.rgb + color * (1.0 - over.a);
    }
    if (u.old != 0) {
        color = In15Bits(color, at);
    }
    return float4(color, 1.0);
}

static float3 Hue(float h) {
    return saturate(abs(fract(h + float3(0.0, 2.0 / 3.0, 1.0 / 3.0)) * 6.0 - 3.0) - 1.0);
}

// The way it moved as the hue, and how far as the brightness: all of it from a
// fiftieth of the picture's height.
fragment float4 show_motion(CoverOut in [[stage_in]], texture2d<float> motion [[texture(0)]]) {
    const float2 m = motion.read(uint2(in.pos.xy)).xy;
    const float far = saturate(length(m) * 50.0 / float(motion.get_height()));
    return float4(Hue(atan2(m.y, m.x) / 6.2831853 + 0.5) * sqrt(far), 1.0);
}

fragment float4 show_ids(CoverOut in [[stage_in]], texture2d<uint> ids [[texture(0)]],
                         texture2d<float> picture [[texture(1)]]) {
    const uint2 at = uint2(in.pos.xy);
    const uint id = ids.read(at).r;
    const float gray = dot(saturate(picture.read(at).rgb), float3(0.3, 0.6, 0.1));
    return float4(id == 0 ? float3(gray * 0.5) : Hue(fract(float(id) * 0.6180339)) * (0.4 + 0.6 * gray), 1.0);
}

fragment float4 show_depth(CoverOut in [[stage_in]], depth2d<float> depth [[texture(0)]],
                           constant FinishUniforms& u [[buffer(0)]]) {
    const float d = depth.read(uint2(in.pos.xy));
    if (d < 1.0 / 1024.0) {
        return float4(0.2, 0.1, 0.0, 1.0);  // the weapon in hand
    }
    const float away = -u.depth.y / (1.0 - d - u.depth.x);
    return d >= 1.0 ? float4(0.0, 0.0, 0.2, 1.0) : float4(float3(exp2(-away / 12.0)), 1.0);
}

fragment float4 show_layer(CoverOut in [[stage_in]], texture2d<float> layer [[texture(0)]],
                           constant FinishUniforms& u [[buffer(0)]]) {
    const uint2 at = uint2(in.pos.xy);
    const float checks = ((at.x / 16 + at.y / 16) & 1) != 0 ? 0.35 : 0.25;
    const float4 over = u.layer != 0 ? layer.read(at) : float4(0.0);
    return float4(over.rgb + checks * (1.0 - over.a), 1.0);
}

// The light's view, as high as the picture and in its middle.
fragment float4 show_sun(CoverOut in [[stage_in]], depth2d<float> sun [[texture(0)]],
                         texture2d<float> picture [[texture(1)]]) {
    constexpr sampler s(filter::nearest);
    const float2 size = float2(picture.get_width(), picture.get_height());
    const float2 at = (in.pos.xy - float2((size.x - size.y) * 0.5, 0.0)) / size.y;
    if (any(at < 0.0) || any(at > 1.0)) {
        return float4(0.0, 0.0, 0.0, 1.0);
    }
    const float d = sun.sample(s, at);
    return d >= 1.0 ? float4(0.0, 0.0, 0.2, 1.0) : float4(float3(1.0 - d), 1.0);
}

// The picture, dark where the light's view has something nearer to the light.
fragment float4 show_lit(CoverOut in [[stage_in]], depth2d<float> depth [[texture(0)]],
                         depth2d<float> sun [[texture(1)]], texture2d<float> picture [[texture(2)]],
                         constant FinishUniforms& u [[buffer(0)]]) {
    constexpr sampler s(filter::nearest);
    const uint2 at = uint2(in.pos.xy);
    const float3 color = saturate(picture.read(at).rgb);
    const float d = depth.read(at);
    if (d < 1.0 / 1024.0 || d >= 1.0) {
        return float4(color, 1.0);
    }
    const float2 ndc = (float2(at) + 0.5 - u.rect.xy) / u.rect.zw * float2(2.0, -2.0) + float2(-1.0, 1.0);
    const float ez = u.depth.y / (1.0 - d - u.depth.x);
    const float4 eye = float4((-ndc.x - u.proj.y) * ez / u.proj.x, (-ndc.y - u.proj.w) * ez / u.proj.z, ez, 1.0);
    const float3 there = float3(dot(u.toLight[0], eye), dot(u.toLight[1], eye), dot(u.toLight[2], eye));
    if (any(there.xy < 0.0) || any(there.xy > 1.0)) {
        return float4(color * float3(0.6, 0.6, 1.0), 1.0);  // out of its view
    }
    const bool lit = there.z <= sun.sample(s, there.xy) + 0.0006;
    return float4(lit ? color * float3(1.0, 0.95, 0.8) : color * float3(0.25, 0.25, 0.4), 1.0);
}

// The HUD's layer over the picture, against the HUD drawn over it: the pixels it
// touches, those it's partly seen through, those that differ, those that do by
// more than 8, and by how much at most.
kernel void check_layer(uint2 at [[thread_position_in_grid]], texture2d<float> before [[texture(0)]],
                        texture2d<float> layer [[texture(1)]], texture2d<float> after [[texture(2)]],
                        device atomic_uint* counts [[buffer(0)]]) {
    const float4 over = layer.read(at);
    const float3 a = round((over.rgb + saturate(before.read(at).rgb) * (1.0 - over.a)) * 255.0);
    const float3 d = abs(a - round(saturate(after.read(at).rgb) * 255.0));
    const uint off = uint(max(d.r, max(d.g, d.b)));
    const bool is[4] = {over.a > 0.0, over.a > 0.0 && over.a < 1.0, off > 0, off > 8};
    for (int i = 0; i < 4; i++) {
        if (is[i]) {
            atomic_fetch_add_explicit(&counts[i], 1, memory_order_relaxed);
        }
    }
    atomic_fetch_max_explicit(&counts[4], off, memory_order_relaxed);
}

// How well the last picture, moved, predicts this one. For the level and the
// things in it apart: the pixels, those off by more than 24 of 255 after the
// move, and those that are without it.
struct CheckCounts {
    atomic_uint pixels[2], moved[2], still[2];
};

kernel void check_motion(uint2 at [[thread_position_in_grid]], texture2d<float> now [[texture(0)]],
                         texture2d<float> last [[texture(1)]], texture2d<float> motion [[texture(2)]],
                         texture2d<uint> ids [[texture(3)]], device CheckCounts& counts [[buffer(0)]],
                         constant float& share [[buffer(1)]]) {
    constexpr sampler s(filter::linear, coord::pixel, address::clamp_to_edge);
    const float2 from = float2(at) + 0.5 + motion.read(at).xy * share;
    if (any(from < 0.0) || any(from >= float2(now.get_width(), now.get_height()))) {
        return;
    }
    const float3 color = saturate(now.read(at).rgb);
    const float3 a = abs(saturate(last.sample(s, from).rgb) - color), b = abs(saturate(last.read(at).rgb) - color);
    const uint kind = ids.read(at).r != 0 ? 1 : 0;
    const float off = 24.0 / 255.0;
    atomic_fetch_add_explicit(&counts.pixels[kind], 1, memory_order_relaxed);
    if (max(a.r, max(a.g, a.b)) > off) {
        atomic_fetch_add_explicit(&counts.moved[kind], 1, memory_order_relaxed);
    }
    if (max(b.r, max(b.g, b.b)) > off) {
        atomic_fetch_add_explicit(&counts.still[kind], 1, memory_order_relaxed);
    }
}
)msl";

}  // namespace frontline::render
