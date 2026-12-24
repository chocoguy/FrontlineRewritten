// The animated sheets' shader (effect_sheets.h), compiled after the scene's and
// the flash's, whose noise it uses.

#include "effect_sheets.h"

namespace frontline::render {

const char kSheetShaderSource[] = R"msl(

struct SheetFrame {
    float t;       // how far through its life, 0 to 1
    float seed;    // the variant's
    uint slice;
    uint kind;     // fire (1) or smoke (0); a column (0) or a spray (1)
};

// Noise folded where it crosses nothing: round lumps with creases between, as
// rolling smoke has. About 0 to 1.
static float Billow(float3 p, int octaves) {
    float sum = 0.0, size = 0.55;
    for (int i = 0; i < octaves; i++) {
        sum += size * (1.0 - 1.9 * abs(FlashNoise(p)));
        p = p.yzx * 2.07 + 7.3;
        size *= 0.5;
    }
    return sum;
}

// How deep inside the ball `p` is, in its radii (less than 0: outside), and how
// torn apart it is there; `fine` octaves finer than its coarsest.
struct Lump {
    float depth, torn;
};
static Lump BallAt(float3 p, float radius, float t, float seed, bool fire, int fine) {
    // It rolls: up through the middle and down the outside, like a smoke ring.
    const float around = max(length(p.xz), 1e-4);
    float2 q = float2(around - 0.55 * radius, p.y - 0.05 * radius);
    const float turn = (fire ? 1.25 : 0.8) * sqrt(t) * exp(-dot(q, q) / (0.30 * radius * radius)) * smoothstep(0.0, 0.45, around / radius);
    q = float2(q.x * cos(turn) - q.y * sin(turn), q.x * sin(turn) + q.y * cos(turn));
    const float3 from = float3(p.xz * ((q.x + 0.55 * radius) / around), q.y).xzy / radius;
    const float3 wide = from * (fire ? 1.35 : 1.15) + float3(seed * 13.0, -0.5 * t, seed * 5.0);
    const float lumps = Billow(wide, 2 + fine);
    const float bent = FlashNoise(wide * 0.8 + 31.0);
    Lump o;
    o.depth = 0.62 + 0.42 * (lumps - 0.45) + 0.20 * bent - length(p) / radius;
    o.torn = FlashTurbulence(from * 2.2 + float3(seed * 7.0 + 3.0, 0.8 * t, 9.0), 1 + fine);
    return o;
}

static float DensityAt(Lump l, float t, bool fire) {
    // Solid at first, then it thins from the outside in and breaks up.
    const float soft = fire ? mix(0.05, 0.20, t) : mix(0.16, 0.34, t);
    const float gone = smoothstep(fire ? 0.45 : 0.25, 1.0, t);
    return smoothstep(0.0, soft, l.depth - gone * (0.10 + 0.55 * saturate(0.5 + 1.3 * l.torn))) * (1.0 - 0.75 * gone);
}

// A patch of fire's life: it flares up from the bottom of the picture in a few
// tongues, tears off and burns out. How hot it is there.
static float FlameHeat(float2 xy, float t, float seed) {
    const float rise = 0.5 * (xy.y + 1.0);  // 0 at the bottom, 1 at the top
    const float rim = smoothstep(1.0, 0.70, abs(xy.x)) * smoothstep(1.0, 0.80, xy.y) * smoothstep(-1.0, -0.45, xy.y) *
                      smoothstep(0.0, 0.12, t) * (1.0 - smoothstep(0.55, 1.0, t));
    if (rim < 0.004) {
        return 0.0;
    }
    float hot = 0.0;
    // Blown about more the higher it is, by gusts that climb.
    const float3 gust = float3(xy.x * 1.2 + seed * 17.0, xy.y * 1.1 - 2.4 * t, seed * 5.0);
    const float x = xy.x + FlashTurbulence(gust, 2) * (0.10 + 0.75 * rise);
    const int layers = 3;
    for (int i = 0; i < layers; i++) {
        const float z = float(i) * 0.6;
        const float tongues = FlashTurbulence(float3(x * 2.3 + seed * 9.0, xy.y * 0.75 - 2.8 * t, z * 1.7 + 3.0), 3);
        const float fine = FlashTurbulence(float3(x * 5.0 + seed * 3.0, xy.y * 2.0 - 6.0 * t, z * 2.0 + 8.0), 2);
        const float foot = mix(-0.10, 0.45, smoothstep(0.45, 1.0, t));  // it leaves the ground
        const float high = mix(0.35, 0.80, smoothstep(0.0, 0.4, t)) * (1.0 - 0.75 * x * x);
        const float up = (rise - foot) / max(high, 0.05);
        const float in = 1.05 - up - 1.5 * x * x * x * x + 1.35 * tongues + 0.45 * fine;
        hot += saturate(in) * smoothstep(-0.05, 0.25, rise - foot + 0.15 * tongues);
    }
    return saturate(hot / float(layers)) * rim;
}

// A frame of a sheet: the ball marched through from the front, lit from above.
// Out: how hot what's seen is, how lit, and how much it covers.
kernel void sheet_frame(texture2d_array<float, access::write> out [[texture(0)]],
                        constant SheetFrame& f [[buffer(0)]], uint2 at [[thread_position_in_grid]]) {
    const float side = float(out.get_width());
    const float2 xy = (float2(at) + 0.5) / side * float2(2.0, -2.0) + float2(-1.0, 1.0);
    const bool fire = f.kind != 0;
    const float t = f.t;
    const float radius = fire ? mix(0.55, 1.10, 1.0 - pow(1.0 - t, 2.6)) : mix(0.80, 1.15, 1.0 - pow(1.0 - t, 2.0));
    const int steps = 40;
    const float stride = 2.0 / float(steps), thick = fire ? mix(26.0, 11.0, t) : mix(7.5, 4.5, t);
    float through = 1.0, heat = 0.0, lit = 0.0;
    float z = 1.0 - stride * FlashHash(float3(float2(at), f.seed * 97.0));
    for (int i = 0; i < steps && through > 0.02; i++, z -= stride) {
        const float3 p = float3(xy, z);
        if (dot(p, p) > radius * radius * 1.3) {
            continue;
        }
        const Lump l = BallAt(p, radius, t, f.seed, fire, 3);
        const float density = DensityAt(l, t, fire);
        if (density <= 0.004) {
            continue;
        }
        // What's between it and the light, up and a little to the front.
        float over = 0.0;
        for (int s = 1; s <= 3; s++) {
            const float3 up = p + float3(-0.25, 0.85, 0.45) * (0.10 * float(s * s) * 0.6 * radius);
            over += DensityAt(BallAt(up, radius, t, f.seed, fire, 0), t, fire) * float(s);
        }
        const float light = exp(-over * (fire ? 0.42 : 0.30));
        // Hot inside, and cooling: soot closes over it from the outside.
        const float hot = saturate(1.30 - 1.95 * pow(t, 0.55) + mix(2.6, 0.9, t) * l.depth + (0.35 + 0.9 * t) * l.torn);
        const float stop = 1.0 - exp(-density * thick * stride);
        heat += through * stop * hot;
        lit += through * stop * light;
        through *= 1.0 - stop;
    }
    const float cover = 1.0 - through;
    // (Nothing at the edge of the picture.)
    const float rim = smoothstep(1.0, 0.86, max(abs(xy.x), abs(xy.y))) * smoothstep(1.02, 0.80, length(xy));
    const float over = max(cover, 1e-4);
    // (A flame has nothing to do with the fireball it shares the picture with.)
    out.write(float4(heat / over, lit / over, cover * rim, fire ? FlameHeat(xy, t, f.seed) : 0.0), at, f.slice);
}
// Bits flung through the air: the nearest of those in the cells around, as a ball
// lit from above. How lit and how much it covers. `shown` of the cells have one.
static float2 Bits(float2 at, float seed, float shown, float least, float most) {
    const float2 cell = floor(at);
    float2 best = 0.0;
    for (int y = -1; y <= 1; y++) {
        for (int x = -1; x <= 1; x++) {
            const float2 c = cell + float2(x, y);
            const float3 way = FlashWay(float3(c, seed * 31.0)) * 0.5 + 0.5;
            const float which = FlashHash(float3(c, seed * 57.0 + 3.0));
            if (which >= shown) {
                continue;
            }
            const float2 off = at - c - way.xy;
            // (They shrink away rather than vanish.)
            const float size = mix(least, most, way.z * way.z * way.z) * smoothstep(0.0, 0.18, shown - which);
            // (Ragged, not round.)
            const float r = length(off) / size + 0.35 * FlashNoise(float3(off / size * 1.3, which * 91.0));
            const float cover = smoothstep(1.0, 0.70, r);
            if (cover > best.y) {
                best = float2(saturate(0.5 + 0.5 * off.y / size - 0.15 * off.x / size), cover);
            }
        }
    }
    return best;
}

// Earth or water thrown up, its way being up the picture: streaks that thin out
// into the bits they're made of, which fly apart. A `spray` is nearly all bits.
// How lit and how much it covers.
static float2 Thrown(float2 xy, float t, float seed, bool water, bool spray) {
    const float2 from = float2(xy.x, xy.y + 0.55);
    const float open = mix(0.55, 1.0, 1.0 - pow(1.0 - t, 2.5));  // as it opens
    const float2 at = from / open;
    // Fanning out from below the picture.
    const float fan = at.x / (0.55 + 0.55 * (at.y + 0.45));
    const float gone = smoothstep(0.10, 0.95, t);
    const float3 grain = float3(fan * (water ? 5.5 : 3.6), at.y * (water ? 0.9 : 1.1) - 0.8 * t, seed * 23.0);
    const float streak = FlashTurbulence(grain, 4);
    const float lump = FlashTurbulence(float3(at * 2.4, seed * 11.0 + 0.5 * t), 4);
    const float over = FlashTurbulence(float3((at + float2(-0.03, 0.10)) * 2.4, seed * 11.0 + 0.5 * t), 4);
    // (Each streak's own, the middle's the farthest.)
    const float reach = 1.15 + 0.75 * FlashNoise(float3(fan * 4.0, seed * 41.0, 0.4 * t)) - 0.9 * abs(fan);
    const float inside = min(min((0.62 - abs(fan)) * 2.6, (reach - at.y) * 1.8), (at.y + 0.42) * 3.0);
    const float body = spray ? 0.0
                             : smoothstep(0.0, water ? 1.25 : 1.10,
                                          min(inside, 0.8) + 1.9 * streak + 0.7 * lump - 0.05 - 1.5 * gone);
    float2 out = float2(saturate(0.42 + 0.9 * (lump - over) + 0.6 * streak), body * (1.0 - 0.6 * gone));
    // The bits: large ones, and more of the small.
    const float2 apart = spray ? xy / mix(0.45, 1.0, 1.0 - pow(1.0 - t, 2.0)) : float2(fan * 0.9, at.y * 0.8 - 0.25);
    // (A spray has no edge: it's only thinner farther out, and in patches.)
    const float patches = spray ? FlashTurbulence(float3(apart * 1.4, seed * 19.0), 3) : 0.0;
    const float where = spray ? smoothstep(1.05, 0.0, length(apart * float2(1.15, 0.95)) + 1.5 * patches)
                              : smoothstep(-0.25, 0.25, inside + 0.35 + 0.8 * lump);
    const float bits = where * mix(spray ? 0.75 : 0.40, 0.55, t) * (1.0 - 0.6 * smoothstep(0.6, 1.0, t));
    for (int i = 0; i < 3; i++) {
        const float many = (water ? 9.0 : 6.5) * float(1 << i) * 0.8;
        const float2 stretched = water && !spray ? float2(1.0, 0.45) : float2(1.0, 0.8);
        const float2 bit = Bits(apart * many * stretched, seed + float(i) * 0.37, bits * (i == 0 ? 0.4 : 1.0), 0.10, water ? 0.34 : 0.46);
        out.x = mix(out.x, bit.x, bit.y);
        out.y = out.y + (1.0 - out.y) * bit.y * (water ? 0.85 : 1.0);
    }
    const float rim = smoothstep(1.0, 0.85, max(abs(xy.x), abs(xy.y)));
    return float2(out.x, out.y * rim * smoothstep(0.0, 0.03, t));
}

// A frame of those: earth's two in the first half of its color, water's in the other.
kernel void thrown_frame(texture2d_array<float, access::write> out [[texture(0)]],
                         constant SheetFrame& f [[buffer(0)]], uint2 at [[thread_position_in_grid]]) {
    const float2 xy = (float2(at) + 0.5) / float(out.get_width()) * float2(2.0, -2.0) + float2(-1.0, 1.0);
    const bool spray = f.kind != 0;
    out.write(float4(Thrown(xy, f.t, f.seed, false, spray), Thrown(xy, f.t, f.seed + 0.5, true, spray)), at, f.slice);
}
)msl";


}  // namespace frontline::render
