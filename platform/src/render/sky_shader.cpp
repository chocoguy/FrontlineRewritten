// The sky's shaders (sky.h): the clouds' noise, the sky a direction at a time,
// and the cube it's drawn into.
//
// The clouds are a layer of density between two heights over a round earth:
// smooth noise, worn away at the edges by finer noise, more or less of it by the
// cover. A ray through it gathers the light each piece sends to the eye: the
// sun's, dimmed and thrown about by the cloud between, and the sky's from above
// and below, dimmed by the cloud over it.

#include "sky.h"

namespace frontline::render {

const char kSkyShaderSource[] = R"msl(
#include <metal_stdlib>
using namespace metal;

struct Sky {
    float4 sun, sunColor, zenith, horizon, ambientTop, ambientBottom;
    float4 shape;  // cover, density, base, top
    float4 misc;   // scale, haze, exposure, glow
    float4 extra;  // high cloud, stars, seed, the disk's radius
    float4 blend;  // the sines of its two heights, the moon's brightness, wear
    float4 land;   // times the disc's horizon
};
struct Tile {
    uint face, x, y, size, steps, samples, pad0, pad1;
};

constant float kEarth = 6371.0;
constexpr sampler kRepeat(filter::linear, address::repeat);
constexpr sampler kClamp(filter::linear, address::clamp_to_edge);

// --- Noise, repeating every `period` cells ---

static float3 Random(int3 cell, int period) {
    const uint3 c = uint3(((cell % period) + period) % period) * uint3(1597334673u, 3812015801u, 2798796415u);
    uint3 r = (c.x ^ c.y ^ c.z) * uint3(1597334673u, 3812015801u, 2798796415u);
    r ^= r >> 15;
    r *= 2246822519u;
    r ^= r >> 13;
    return float3(r) / 4294967295.0;
}

// 1 at points strewn about, falling off around them: billows.
static float Worley(float3 p, int period) {
    p *= period;
    const int3 cell = int3(floor(p));
    const float3 f = fract(p);
    float nearest = 1.0;
    for (int z = -1; z <= 1; z++) {
        for (int y = -1; y <= 1; y++) {
            for (int x = -1; x <= 1; x++) {
                const int3 o = int3(x, y, z);
                const float3 to = float3(o) + Random(cell + o, period) - f;
                nearest = min(nearest, dot(to, to));
            }
        }
    }
    return 1.0 - sqrt(nearest);
}

static float Perlin(float3 p, int period) {
    p *= period;
    const int3 cell = int3(floor(p));
    const float3 f = fract(p), w = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    float sum = 0.0;
    for (int i = 0; i < 8; i++) {
        const int3 o = int3(i & 1, i >> 1 & 1, i >> 2);
        const float3 slope = normalize(Random(cell + o, period) * 2.0 - 1.0 + 1e-4);
        const float3 near = mix(1.0 - w, w, float3(o));
        sum += near.x * near.y * near.z * dot(slope, f - float3(o));
    }
    return sum;
}

static float Remap(float v, float from, float to) { return saturate((v - from) / (to - from)); }

// `shape`: smooth noise with billows, then billows of three sizes. `detail`: finer.
kernel void sky_noise(texture3d<float, access::write> shape [[texture(0)]],
                      texture3d<float, access::write> detail [[texture(1)]], uint3 at [[thread_position_in_grid]]) {
    const float3 p = (float3(at) + 0.5) / float(shape.get_width());
    float smooth = 0.0, share = 1.0, sum = 0.0;
    for (int octave = 0, period = 4; octave < 6; octave++, period *= 2, share *= 0.55) {
        smooth += share * Perlin(p, period);
        sum += share;
    }
    smooth = saturate(smooth / sum * 1.6 + 0.5);
    const float3 billows = float3(Worley(p, 4) * 0.625 + Worley(p, 8) * 0.25 + Worley(p, 16) * 0.125,
                                  Worley(p, 8) * 0.625 + Worley(p, 16) * 0.25 + Worley(p, 32) * 0.125,
                                  Worley(p, 16) * 0.6 + Worley(p, 32) * 0.4);
    shape.write(float4(Remap(smooth, (billows.x - 1.0) * 0.6, 1.0), billows), at);
    if (all(at < detail.get_width())) {
        const float3 q = (float3(at) + 0.5) / float(detail.get_width());
        detail.write(float4(Worley(q, 2) * 0.6 + Worley(q, 4) * 0.3 + Worley(q, 8) * 0.1,
                            Worley(q, 4) * 0.65 + Worley(q, 8) * 0.35, Worley(q, 8), 1.0), at);
    }
}

// --- The clouds ---

static float HeightOf(float3 p) { return length(p + float3(0.0, 0.0, kEarth)) - kEarth; }

// How far off a ray from the ground reaches a height.
static float DistanceTo(float up, float height) {
    const float b = kEarth * up;
    return sqrt(b * b + 2.0 * kEarth * height + height * height) - b;
}

// How much of the light a km of cloud there hides. `fine`: with its edges worn away.
static float Density(float3 p, constant Sky& sky, texture3d<float> shape, texture3d<float> detail, bool fine) {
    const float h = (HeightOf(p) - sky.shape.z) / (sky.shape.w - sky.shape.z);
    if (h <= 0.0 || h >= 1.0) {
        return 0.0;
    }
    const float seed = sky.extra.z;
    const float3 q = p / sky.misc.x + float3(seed, seed * 0.37, 0.0);
    // Where there's cloud, and how tall it grows there.
    const float weather = shape.sample(kRepeat, float3(q.xy * 0.13, 0.31 + seed), level(0.0)).r * 0.6 +
                          shape.sample(kRepeat, float3(q.xy * 0.41, 0.77), level(0.0)).r * 0.4;
    const float cover = saturate(sky.shape.x + (weather - 0.5) * 1.7);
    if (cover <= 0.0) {
        return 0.0;
    }
    const float tall = mix(0.35, 1.0, cover);
    const float4 n = shape.sample(kRepeat, q * 0.5, level(0.0));
    // Their undersides hang in lumps, of two sizes.
    const float4 lumps = shape.sample(kRepeat, float3(q.xy * 1.35, 0.13 + seed), level(0.0));
    const float hang = (1.0 - lumps.g) * 0.26 + (1.0 - lumps.a) * 0.12;
    const float profile = saturate((h - hang * tall) / 0.10) * saturate((tall - h) / (tall * 0.6));
    const float body = n.r * 0.6 + (n.g * 0.625 + n.b * 0.25 + n.a * 0.125) * 0.4;
    float d = Remap(body * sqrt(profile), 1.0 - cover * 0.8, 1.0);
    if (d <= 0.0) {
        return 0.0;
    }
    if (fine) {
        // Torn below, billowing above.
        const float3 e = detail.sample(kRepeat, q * 3.1 + n.gba * 0.2, level(0.0)).rgb;
        const float worn = e.r * 0.6 + e.g * 0.28 + e.b * 0.12;
        const float wear = mix(worn, 1.0 - worn, saturate(h * 5.0));
        const float3 f = detail.sample(kRepeat, q * 15.1, level(0.0)).rgb;
        d -= (wear * 0.34 + (1.0 - f.r) * 0.15 + (1.0 - f.b) * 0.10) * (1.0 - d) * sky.blend.w;
    }
    return saturate(d * 6.0) * (0.25 + 0.75 * saturate(d * 1.6)) * sky.shape.y;
}

// How much of its light cloud sends on at an angle, by how far forward it throws it.
static float Phase(float cosine, float forward) {
    const float f2 = forward * forward;
    return (1.0 - f2) / pow(1.0 + f2 - 2.0 * forward * cosine, 1.5) / 12.566;
}

// The sun's light that gets to the eye through `cloud` (the hidden light's exponent):
// straight, then what's been thrown about more and more, which goes farther and loses
// its direction.
static float Scattered(float cloud, float cosine) {
    float sum = 0.0, share = 1.0, thin = 1.0, forward = 1.0;
    for (int i = 0; i < 4; i++) {
        const float phase = mix(Phase(cosine, 0.80 * forward), Phase(cosine, -0.25 * forward), 0.38);
        sum += share * phase * exp(-cloud * thin);
        share *= 0.62, thin *= 0.34, forward *= 0.78;
    }
    return sum;
}

// --- Behind them ---

static float Layers(texture3d<float> noise, float2 p, float slice) {
    return noise.sample(kRepeat, float3(p, slice), level(0.0)).r * 0.55 +
           noise.sample(kRepeat, float3(p * 2.3, slice + 0.37), level(0.0)).r * 0.28 +
           noise.sample(kRepeat, float3(p * 5.1, slice + 0.71), level(0.0)).r * 0.17;
}

// The stars: at most one in a cell of a grid. `texel`: the cube's, as an angle.
static float3 Stars(float3 dir, float texel) {
    float3 sum = 0.0;
    for (int layer = 0; layer < 2; layer++) {
        const float cells = layer == 0 ? 60.0 : 150.0;
        const int3 cell = int3(floor(dir * cells + 512.0));
        const float3 r = Random(cell + layer * 977, 1 << 20), r2 = Random(cell + 4001 + layer, 1 << 20);
        if (r2.x > (layer == 0 ? 0.030 : 0.055)) {
            continue;
        }
        const float3 star = normalize((float3(cell) - 512.0 + 0.25 + 0.5 * r) / cells);
        const float bright = (layer == 0 ? 1.0 : 0.30) * (0.25 + 0.75 * r2.y * r2.y * r2.y);
        const float size = max(texel, 0.0008) * (0.70 + 0.70 * bright);
        const float3 off = dir - star;
        const float3 tint = mix(float3(1.0, 0.82, 0.62), float3(0.70, 0.83, 1.0), r2.z);
        sum += tint * bright * exp(-dot(off, off) / (size * size));
    }
    return sum;
}

// The air alone, with its glow around the sun or moon: what far clouds fade into.
static float3 Air(float3 dir, constant Sky& sky) {
    const float near = saturate(dot(dir, sky.sun.xyz));
    return mix(sky.zenith.rgb, sky.horizon.rgb, pow(1.0 - max(dir.z, 0.0), 4.5)) +
           sky.sunColor.rgb * sky.misc.w *
               (pow(near, 5.0) * 0.035 + pow(near, 40.0) * 0.08 + pow(near, 400.0) * 0.16);
}

static float3 Behind(float3 dir, constant Sky& sky, texture3d<float> shape, texture3d<float> detail, float texel) {
    const float cosine = dot(dir, sky.sun.xyz);
    float3 color = Air(dir, sky) + sky.extra.y * Stars(dir, texel) * saturate(dir.z * 5.0);
    const float radius = sky.extra.w;
    if (radius > 0.0 && cosine > 0.9) {
        const float3 off = dir - sky.sun.xyz * cosine;
        const float far = length(off) / radius;
        const float in = smoothstep(1.0 + texel / radius, 1.0 - texel / radius, far);
        float3 face = sky.sunColor.rgb * 6.0;
        if (sky.blend.z > 0.0 && in > 0.0) {
            // The moon's: round, with its dark seas. It hides the stars.
            const float3 side = normalize(cross(sky.sun.xyz, float3(0.0, 0.0, 1.0)));
            const float3 at = float3(dot(off, side), dot(off, cross(side, sky.sun.xyz)), 0.0) / radius;
            const float ball = sqrt(max(1.0 - far * far, 0.0));
            const float seas = smoothstep(0.42, 0.62, Layers(shape, at.xy * 0.13 + 0.21, 0.43));
            const float pits = Layers(shape, at.xy * 0.6 + 0.7, 0.11);
            // (Whiter than its light looks on everything else.)
            const float3 pale = mix(float3(dot(sky.sunColor.rgb, float3(0.3, 0.5, 0.2))), sky.sunColor.rgb, 0.3);
            face = pale * sky.blend.z * mix(1.0, 0.42, seas) * (0.75 + 0.5 * pits) * (0.55 + 0.45 * ball);
            color *= 1.0 - in;
        }
        color += face * in;
    }
    // High, thin streaks of ice.
    if (sky.extra.x > 0.0 && dir.z > 0.015) {
        const float t = DistanceTo(dir.z, 8.5), seed = sky.extra.z;
        const float turn = seed * 6.283;
        float2 q = dir.xy * t / 46.0;
        q = float2(q.x * cos(turn) - q.y * sin(turn), q.x * sin(turn) + q.y * cos(turn)) + seed * 3.1;
        const float where = Layers(shape, q * 0.30, 0.83);
        q.y += (Layers(shape, q * float2(0.25, 0.5), 0.19) - 0.5) * 0.35;  // (they bend a little)
        const float strands = Layers(shape, q * float2(0.34, 2.9), 0.27) * 0.6 +
                              detail.sample(kRepeat, float3(q * float2(1.3, 9.0), 0.4), level(0.0)).r * 0.4;
        const float n = smoothstep(0.50, 0.82, where) * smoothstep(0.34, 0.90, strands);
        const float ice = 1.0 - exp(-n * sky.extra.x * 2.2);
        const float3 lit = sky.ambientTop.rgb * 0.9 + sky.sunColor.rgb * (0.045 + 0.30 * Phase(cosine, 0.75));
        color = mix(color, mix(color, lit, exp(-t / 110.0)), ice);
    }
    return color;
}

static float3 SkyAt(float3 dir, constant Sky& sky, texture3d<float> shape, texture3d<float> detail, float jitter,
                    int steps, float texel) {
    const float3 behind = Behind(dir, sky, shape, detail, texel);
    if (dir.z <= 0.002) {
        return behind;
    }
    const float from = DistanceTo(dir.z, sky.shape.z), to = min(DistanceTo(dir.z, sky.shape.w), from + 26.0);
    if (from > 75.0 || sky.shape.x <= 0.0) {
        return behind;
    }
    const float cosine = dot(dir, sky.sun.xyz);
    // Long strides through clear air, and short ones from just before a cloud.
    float through = 1.0, distance = 0.0, weight = 0.0, t = from;
    float3 light = 0.0, source = 0.0;
    float unlit = 0.0;
    int clear = 0;
    bool inside = false;
    for (int i = 0; i < steps * 3 && t < to && through > 0.03; i++) {
        const float stride = clamp(t * 0.028, (sky.shape.w - sky.shape.z) * 0.022, 0.45);
        // (In cloud, as far as takes a third of the light at its thickest.)
        const float dt = inside ? clamp(0.4 / sky.shape.y, stride * 0.25, stride * 0.9) : stride;
        const float at = t + dt * jitter;
        const float3 p = dir * at;
        const float d = Density(p, sky, shape, detail, inside);
        if (!inside) {
            if (d > 0.0) {
                inside = true;
                clear = 0;
                t = max(t - stride, from);
            } else {
                t += dt;
            }
            continue;
        }
        t += dt;
        if (d <= 0.0) {
            inside = ++clear < 7;
            continue;
        }
        clear = 0;
        const float share = through * (1.0 - exp(-d * dt));
        // How it's lit there. That changes slowly, so each reckoning does for the
        // next few steps, till they've added a tenth of what's seen.
        unlit += share;
        if (unlit > 0.1 || weight == 0.0) {
            unlit = 0.0;
            float cloud = 0.0, reach = 0.05;
            float3 q = p;
            for (int j = 0; j < 5; j++, reach *= 2.0) {
                q += sky.sun.xyz * reach;
                cloud += Density(q, sky, shape, detail, j == 0) * reach;
            }
            const float above = Density(p + float3(0.0, 0.0, 0.10), sky, shape, detail, false) * 0.2 +
                                Density(p + float3(0.0, 0.0, 0.42), sky, shape, detail, false) * 0.45;
            const float h = saturate((HeightOf(p) - sky.shape.z) / (sky.shape.w - sky.shape.z));
            source = sky.sunColor.rgb * Scattered(cloud, cosine) * 2.4 +
                     sky.ambientTop.rgb * (exp(-above * 0.40) * 0.6 + exp(-above * 0.10) * 0.4) +
                     sky.ambientBottom.rgb * (1.0 - h * 0.7) * 0.6;
        }
        light += share * source;
        distance += share * at;
        weight += share;
        through *= exp(-d * dt);
    }
    through = saturate((through - 0.03) / 0.97);  // (where the steps stop, nothing's left)
    if (weight > 0.0) {
        light = mix(Air(dir, sky) * (1.0 - through), light, exp(-pow(distance / weight / sky.misc.y, 1.3)));
    }
    return behind * through + light;
}

// To the game's colors: bright ones rounded off, then sRGB's curve.
static float3 Shown(float3 c, float exposure) {
    c *= exposure;
    c = c * (1.0 + c / 6.0) / (1.0 + c);
    return select(1.055 * pow(c, 1.0 / 2.4) - 0.055, 12.92 * c, c < 0.0031308);
}

// --- The disc's faces ---

static float3 Bicubic(texture2d<float> t, float2 st) {
    const float2 size = float2(t.get_width(), t.get_height()), at = st * size - 0.5, f = fract(at);
    const float2 base = floor(at);
    const float2 w[4] = {f * (-0.5 + f * (1.0 - 0.5 * f)), 1.0 + f * f * (-2.5 + 1.5 * f),
                         f * (0.5 + f * (2.0 - 1.5 * f)), f * f * (-0.5 + 0.5 * f)};
    float3 sum = 0.0;
    for (int y = 0; y < 4; y++) {
        for (int x = 0; x < 4; x++) {
            const float2 texel = clamp(base + float2(x - 1, y - 1), float2(0.0), size - 1.0);
            sum += t.read(uint2(texel)).rgb * w[x].x * w[y].y;
        }
    }
    return saturate(sum);
}

// The disc's sky in a direction (game/render/SkyBox.cpp has the corners). Near an
// edge both its faces are mixed, over `soft` of a face, since they don't match there.
static float3 DiscAt(float3 d, array<texture2d<float>, 6> faces, float soft) {
    const float ahead[6] = {-d.y, -d.x, d.y, d.x, d.z, -d.z};
    const float2 across[6] = {float2(-d.x, -d.z), float2(d.y, -d.z), float2(d.x, -d.z),
                              float2(-d.y, -d.z), float2(d.x, d.y),  float2(d.x, -d.y)};
    const float most = max3(abs(d.x), abs(d.y), abs(d.z));
    float3 sum = 0.0;
    float total = 0.0;
    for (int i = 0; i < 6; i++) {
        const float share = saturate((ahead[i] / most - (1.0 - soft)) / soft);
        if (share > 0.0) {
            sum += Bicubic(faces[i], across[i] / ahead[i] * 0.5 + 0.5) * share;
            total += share;
        }
    }
    return sum / total;
}

// --- The cube ---

// The direction a cube texture has a place of a face for (-1 to 1 each way).
static float3 CubeDirection(uint face, float2 p) {
    switch (face) {
    case 0: return normalize(float3(1.0, -p.y, -p.x));
    case 1: return normalize(float3(-1.0, -p.y, p.x));
    case 2: return normalize(float3(p.x, 1.0, p.y));
    case 3: return normalize(float3(p.x, -1.0, -p.y));
    case 4: return normalize(float3(p.x, -p.y, 1.0));
    default: return normalize(float3(-p.x, -p.y, -1.0));
    }
}

// Even noise from a place, 0 to 1.
static float Dither(uint2 at) { return fract(52.9829189 * fract(dot(float2(at), float2(0.06711056, 0.00583715)))); }

kernel void sky_tile(texture2d_array<float, access::write> cube [[texture(0)]],
                     texture3d<float> shape [[texture(1)]], texture3d<float> detail [[texture(2)]],
                     array<texture2d<float>, 6> faces [[texture(3)]], constant Sky& sky [[buffer(0)]],
                     constant Tile& tile [[buffer(1)]], uint2 grid [[thread_position_in_grid]]) {
    const uint2 at = grid + uint2(tile.x, tile.y);
    const float dither = Dither(at);
    float3 color = 0.0;
    for (uint i = 0; i < tile.samples; i++) {
        const float2 in = tile.samples > 1 ? fract(float2(i * 0.7548777, i * 0.5698403) + 0.5) : float2(0.5);
        const float3 dir = CubeDirection(tile.face, (float2(at) + in) / float(tile.size) * 2.0 - 1.0);
        const float ours = smoothstep(sky.blend.x, sky.blend.y, dir.z);
        float3 c = 0.0;
        if (ours > 0.0) {
            c += Shown(SkyAt(dir, sky, shape, detail, fract(dither + i * 0.618034), int(tile.steps),
                             1.6 / float(tile.size)), sky.misc.z) * ours;
        }
        if (ours < 1.0) {
            c += saturate(DiscAt(dir, faces, 0.06) * sky.land.rgb) * (1.0 - ours);
        }
        color += c;
    }
    color = color / float(tile.samples) + (Dither(at + 7) - 0.5) / 1023.0;
    cube.write(float4(saturate(color), 1.0), at, tile.face);
}

// Unrolled, for looking at: the whole way around across, straight up at the top.
static float3 Unrolled(uint2 at, uint2 size) {
    const float2 a = (float2(at) + 0.5) / float2(size) * float2(2.0, 1.0) * 3.14159265;
    return float3(-sin(a.x) * sin(a.y), -cos(a.x) * sin(a.y), cos(a.y));
}
kernel void sky_unroll(texture2d<float, access::write> to [[texture(0)]], texturecube<float> cube [[texture(1)]],
                       uint2 at [[thread_position_in_grid]]) {
    to.write(cube.sample(kClamp, Unrolled(at, uint2(to.get_width(), to.get_height())), level(0.0)), at);
}
kernel void sky_unroll_disc(texture2d<float, access::write> to [[texture(0)]],
                            array<texture2d<float>, 6> faces [[texture(3)]], uint2 at [[thread_position_in_grid]]) {
    to.write(float4(DiscAt(Unrolled(at, uint2(to.get_width(), to.get_height())), faces, 1e-5), 1.0), at);
}
)msl";

}  // namespace frontline::render
