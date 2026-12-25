// The muzzle flashes' shader (flashes.h), compiled after the scene's, whose
// helpers it uses.

#include "flashes.h"

namespace frontline::render {

// The noise the flashes, the looks and the sheets are made of: on its own, as the
// sheets' library has nothing else of this.
const char kNoiseShaderSource[] = R"msl(
#include <metal_stdlib>
using namespace metal;

static float FlashHash(float3 p) {
    p = fract(p * float3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yxz + 33.33);
    return fract((p.x + p.y) * p.z);
}
// (Not of one length, which can't be seen, and needs no sines.)
static float3 FlashWay(float3 cell) {
    float3 p = fract(cell * float3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yxz + 33.33);
    return fract((p.xxy + p.yxx) * p.zyx) * 2.0 - 1.0;
}
// Gradient noise, about -1 to 1: no grid to be seen in it, as there is in noise
// between plain values.
static float FlashNoise(float3 p) {
    const float3 i = floor(p), f = p - i, u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    float corner[8];
    for (int c = 0; c < 8; c++) {
        const float3 o = float3(c & 1, c >> 1 & 1, c >> 2);
        corner[c] = dot(FlashWay(i + o), f - o);
    }
    const float2 a = mix(float2(corner[0], corner[2]), float2(corner[1], corner[3]), u.x);
    const float2 b = mix(float2(corner[4], corner[6]), float2(corner[5], corner[7]), u.x);
    return 1.6 * mix(mix(a.x, a.y, u.y), mix(b.x, b.y, u.y), u.z);
}
static float FlashTurbulence(float3 p, int octaves) {
    float sum = 0.0, size = 0.5;
    for (int i = 0; i < octaves; i++) {
        sum += size * FlashNoise(p);
        p = p.yzx * 2.03 + 11.7;
        size *= 0.5;
    }
    return sum;
}
)msl";

const char kFlashShaderSource[] = R"msl(

struct Flash {
    float4 view[3];
    float proj[8];
    float4 at;     // its middle, half its width and its height
    float4 shot;   // how far through its life (0 to 1), and the shot's own number
    float4 shape;  // core, tongues, how far they reach, the ball's edge
    float4 look;   // light, smoke, over
    float4 tint;
};

// Burning powder's color by its heat: orange, yellow, white. (Paler than it
// ends up: the color grade makes it stronger.)
static float3 FlashHeat(float heat) {
    const float3 light = float3(1.9, 1.32, 0.72) * pow(max(heat, 0.0), float3(0.9, 1.12, 1.6));
    return 1.0 - exp(-light * 1.25);
}

// The flash at `p`, 1 being the disc's edge, seen along the barrel: a small
// white-hot core in thin burning gas, thrown out in uneven tongues, that dims at
// once and leaves smoke. Its color is what it adds, and its alpha what it hides:
// little, as gas is seen through, so it pales by day and stands out at night.
static float4 FlashAt(float2 p, float age, float shot, float4 shape, float4 look, float3 tint) {
    const float r = length(p), angle = atan2(p.y, p.x);
    const float2 way = p / max(r, 1e-4);
    // It bursts out at once, then slows down.
    const float open = 0.70 + 0.30 * (1.0 - pow(1.0 - age, 3.0));
    const float glow = 0.20 * look.x * pow(1.0 - age, 2.0) * exp(-r * r * 2.6);
    const float4 around = float4(glow * float3(1.0, 0.68, 0.38) * tint, 0.0);
    // (Nothing burns past this: most of the square is only aglow.)
    if (r > open * (1.35 * shape.w + 1.25 * shape.z)) {
        return around;
    }
    // (The gas's pattern grows with it.)
    const float churn = FlashTurbulence(float3(p * 2.3 / (open * (1.0 + 0.4 * age)), shot * 37.0 + age * 0.6), 3);
    // How far it reaches this way: the ball's edge, and the tongues out of it, each
    // with a way, a length and a width of its own.
    const float count = max(floor(shape.y + 0.5), 0.0);
    float tongues = 0.0;
    for (float i = 0.0; i < count; i++) {
        const float3 key = float3(i, shot * 91.0, 3.0);
        const float to = (i + 0.9 * (FlashHash(key) - 0.5)) / count * 6.2831853 + shot * 40.0;
        const float off = abs(atan2(sin(angle - to), cos(angle - to)) + 0.16 * churn);
        const float width = 0.20 + 0.22 * FlashHash(key + 29.0);
        // (Pointed: a straight-sided tongue, not a round one.)
        tongues = max(tongues, (0.35 + 0.65 * FlashHash(key + 17.0)) * pow(saturate(1.0 - off / (2.2 * width)), 1.6));
    }
    const float ball = shape.w * (1.0 + 0.45 * churn);
    if (r > open * (ball + 1.4 * shape.z * tongues) && look.y * age <= 0.0) {
        return around;
    }
    // Streaks along the way it's blown. (Not in the middle, where they'd run
    // together into a star, and into rings.)
    const float streak = FlashTurbulence(float3(way * 3.6, r * 1.7 / open - age * 1.6 + shot * 61.0), 3) *
                         smoothstep(0.08, 0.42, r / open);
    const float fine = FlashTurbulence(float3(p * 6.5 / (open * (1.0 + 0.5 * age)), shot * 53.0 + 5.0 + age * 0.8), 3);

    const float reach = open * (ball + shape.z * tongues * (1.0 + 0.5 * streak));
    const float out = r / max(reach, 1e-3);

    const float core = exp(-r * r / (shape.x * shape.x * open * open * 0.5));
    float heat = 1.35 * pow(saturate(1.0 - out), 1.2) * (1.0 + 0.8 * streak + 0.5 * fine);
    // Hot only near the middle; the rest is thin, and thins out unevenly.
    heat *= mix(0.42, 0.95, exp(-3.2 * out)) * (1.0 - 0.55 * age) * mix(1.0, saturate(0.7 + 0.9 * churn), age);
    heat += 1.5 * core * (1.0 - 0.75 * age);
    heat *= look.x;
    const float3 fire = FlashHeat(heat) + glow * float3(1.0, 0.68, 0.38);
    // What's left of it, gray, as the fire goes.
    const float cloud = smoothstep(1.15, 0.2, r / max(open * (shape.w + 0.35 * shape.z), 1e-3) + 0.8 * churn);
    const float smoke = look.y * cloud * (0.75 + 0.6 * fine) * smoothstep(0.1, 0.6, age) * (1.0 - 0.5 * age);
    const float solid = 0.75 * saturate(fire.b * fire.b + 0.25 * fire.r);  // (what's white-hot hides what's behind it)
    // (With HDR the core hides all of what's behind it, which would make it brighter still.)
    const float hot = look.z > 1.0 ? smoothstep(0.9, 2.1, heat) : 0.0;
    return float4(Brighter(fire * tint, look.z, hot) + smoke * 0.5 * (1.0 - solid) * float3(0.78, 0.74, 0.70) * tint, max3(solid, smoke, hot));
}

struct FlashOut {
    float4 pos [[position]];
    float2 at;
};

// (It glows a little past the disc's edge.)
constant float kFlashOver = 1.35;

vertex FlashOut flash_vertex(uint vid [[vertex_id]], constant Flash& f [[buffer(0)]]) {
    const float2 corner = float2(vid & 1, vid >> 1) * 2.0 - 1.0;
    float3 eye;
    FlashOut o;
    o.at = corner * kFlashOver;
    o.pos = Placed(float3(f.at.xy + o.at * f.at.zw, 10.0), f.view, f.proj, eye);
    return o;
}

fragment float4 flash_fragment(FlashOut in [[stage_in]], constant Flash& f [[buffer(0)]]) {
    const float4 color = FlashAt(in.at, f.shot.x, f.shot.y, f.shape, f.look, f.tint.rgb);
    // (Nothing is left at the square's edge.)
    const float2 rim = smoothstep(kFlashOver, kFlashOver * 0.8, abs(in.at));
    return color * rim.x * rim.y;
}

// One in the scene: the same, but longer along the barrel the more it's seen
// from the side, and narrow at the muzzle.
struct Shot {
    float proj[8];
    float4 at;     // its middle, as the camera sees it, and half its width
    float4 along;  // the barrel's way across the screen, how much it's seen from the side, and how much longer it is then
    float4 shot;   // as the player's, and where the muzzle is along it
    float4 shape, look, tint;
    float4 fog, fogColor;
};

vertex FlashOut shot_vertex(uint vid [[vertex_id]], constant Shot& s [[buffer(4)]]) {
    const float2 corner = float2(vid & 1, vid >> 1) * 2.0 - 1.0;
    const float2 along = s.along.xy, across = float2(-along.y, along.x);
    FlashOut o;
    o.at = corner * kFlashOver;
    const float2 to = (along * o.at.x * (1.0 + s.along.z * s.along.w) + across * o.at.y) * s.at.w;
    const float3 p = float3(s.at.xy + to, s.at.z);
    // (Placed's, from where the camera sees it.)
    o.pos = float4(s.proj[1] * p.x + s.proj[2] * p.z, s.proj[3] * p.y + s.proj[4] * p.z, s.proj[5] * p.z + s.proj[6], -p.z);
    o.pos.z += o.pos.w;
    return o;
}

fragment float4 shot_fragment(FlashOut in [[stage_in]], constant Shot& s [[buffer(4)]]) {
    const float side = s.along.z * saturate(s.along.w);
    // Half as wide where it leaves the barrel, and widest past its middle.
    float2 p = in.at;
    p.y /= mix(1.0, mix(0.45, 0.85, smoothstep(-0.9, 0.35, p.x)), side);
    const float4 color = FlashAt(p, s.shot.x, s.shot.y, s.shape, s.look, s.tint.rgb);
    // (Nor does any of it burn back past the muzzle.)
    const float ahead = mix(1.0, smoothstep(s.shot.z - 0.22, s.shot.z + 0.12, in.at.x), side);
    const float2 rim = smoothstep(kFlashOver, kFlashOver * 0.8, abs(in.at)) * float2(ahead, 1.0);
    // Fog takes from what it adds, though never all (it's far brighter than the
    // scene, so it shows through where that doesn't), and covers what it hides.
    const float fogged = Fogged(float3(0.0), in.pos.z, s.fog, float4(1.0)).r;
    const float3 light = color.rgb * (1.0 - 0.55 * fogged) + s.fogColor.rgb * color.a * fogged;
    return float4(light, color.a) * rim.x * rim.y;
}
)msl";

}  // namespace frontline::render
