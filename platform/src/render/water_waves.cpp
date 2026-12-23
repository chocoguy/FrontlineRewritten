// The waves a sea starts with, and the kernels that move them (water_waves.h).

#include "water_waves.h"

#include <algorithm>
#include <cmath>
#include <random>

namespace frontline::render {
namespace {

constexpr float kPi = 3.14159265f;
constexpr int kN = (int)kWaveSize;

// How much of the sea's energy the waves of number k have, going `along` the
// wind (the cosine to it). Pierson and Moskowitz's shape: nothing much longer
// than the biggest, falling off fast below them.
float Energy(float k, float peak, float along) {
    const float ratio = peak / k;
    // The biggest go with the wind, the small ones every way.
    const float narrow = std::clamp(6.0f * ratio, 1.0f, 6.0f);
    const float way = std::pow(std::max((1.0f + along) * 0.5f, 0.0f), narrow) * (narrow + 1.0f);
    const float smallest = 0.008f;
    return std::exp(-1.25f * ratio * ratio) / (k * k * k * k) * way * std::exp(-k * k * smallest * smallest);
}

}  // namespace

float WaveSquare(const Sea& sea, uint32_t square) {
    // (No simple ratio between them.)
    const float side = 9.3f * std::max(sea.length, 0.5f);
    return square == 0 ? side : square == 1 ? side / 4.37f : side / 20.9f;
}

std::vector<float> WaveTurns() {
    std::vector<float> turns(2 * kWaveSize);
    for (uint32_t i = 0; i < kWaveSize; i++) {
        const double angle = 2.0 * 3.14159265358979 * i / kWaveSize;
        turns[2 * i] = (float)std::cos(angle);
        turns[2 * i + 1] = (float)std::sin(angle);
    }
    return turns;
}

std::vector<Wave> WavesFor(const Sea& sea) {
    std::mt19937 random(20261223);  // (always the same sea)
    const auto normal = [&] {
        const float a = ((float)random() + 1.0f) / 4294967297.0f, b = (float)random() / 4294967296.0f;
        return std::sqrt(-2.0f * std::log(a)) * std::cos(2.0f * kPi * b);
    };
    const float peak = 2.0f * kPi / std::max(sea.length, 0.5f), wind = sea.wind * kPi / 180.0f;
    const size_t square = (size_t)kN * kN;
    std::vector<float> amplitude(kWaveSquares * square * 2);
    double energy = 0.0;
    for (uint32_t s = 0; s < kWaveSquares; s++) {
        const float unit = 2.0f * kPi / WaveSquare(sea, s);
        // Each has the waves from six to its side, up to the next one's.
        const float from = s == 0 ? 0.0f : 6.0f * unit;
        const float to = s + 1 < kWaveSquares ? 6.0f * 2.0f * kPi / WaveSquare(sea, s + 1) : 1e9f;
        for (int y = 0; y < kN; y++) {
            for (int x = 0; x < kN; x++) {
                const float g[2] = {normal(), normal()};
                const int nx = x < kN / 2 ? x : x - kN, ny = y < kN / 2 ? y : y - kN;
                const float kx = (float)nx * unit, ky = (float)ny * unit, k = std::sqrt(kx * kx + ky * ky);
                if (k <= 0.0f || k < from || k >= to || nx == -kN / 2 || ny == -kN / 2) {
                    continue;
                }
                const float along = (kx * std::cos(wind) + ky * std::sin(wind)) / k;
                const float a = std::sqrt(Energy(k, peak, along) * 0.5f) * unit;
                float* const pair = &amplitude[(s * square + (size_t)y * kN + (size_t)x) * 2];
                for (int c = 0; c < 2; c++) {
                    pair[c] = g[c] * a;
                    energy += 2.0 * (double)pair[c] * (double)pair[c];  // (it and its other half)
                }
            }
        }
    }
    // The highest third of the waves are four times the height's spread.
    const float scale = energy > 0.0 ? sea.height / 4.0f / (float)std::sqrt(energy) : 0.0f;
    std::vector<Wave> waves(kWaveSquares * square);
    for (uint32_t s = 0; s < kWaveSquares; s++) {
        const float by = scale * (s + 1 == kWaveSquares ? sea.ripples : 1.0f);
        for (int y = 0; y < kN; y++) {
            for (int x = 0; x < kN; x++) {
                const size_t at = s * square + (size_t)y * kN + (size_t)x;
                const size_t other = s * square + (size_t)((kN - y) % kN) * kN + (size_t)((kN - x) % kN);
                waves[at] = {{amplitude[at * 2] * by, amplitude[at * 2 + 1] * by},
                             {amplitude[other * 2] * by, -amplitude[other * 2 + 1] * by}};
            }
        }
    }
    return waves;
}

const char kWaveShaderSource[] = R"msl(
#include <metal_stdlib>
using namespace metal;

constant uint N = 256;
constant uint kSquares = 3;
constant float kPeriod = 512.0;

struct Wave {
    float2 there, back;
};

struct WaveUniforms {
    float4 side;
    float time, step, chop, foam;
};

static float2 Times(float2 a, float2 b) { return float2(a.x * b.x - a.y * b.y, a.x * b.y + a.y * b.x); }
static float2 TimesI(float2 a) { return float2(-a.y, a.x); }

// Each wave as it is now, and what's wanted of the surface: eight real things,
// two to a complex number, two of those to a vector.
kernel void wave_move(const device Wave* waves [[buffer(0)]], device float4* out [[buffer(1)]],
                      constant WaveUniforms& u [[buffer(2)]], uint3 at [[thread_position_in_grid]]) {
    const uint i = (at.z * N + at.y) * N + at.x;
    const float2 n = float2(int2(at.xy) - select(int2(0), int2(N), at.xy >= N / 2));
    const float2 k = n * 2.0 * M_PI_F / u.side[at.z];
    const float size = length(k);
    if (size == 0.0) {
        out[i] = out[i + kSquares * N * N] = 0.0;
        return;
    }
    // Gravity's waves, and surface tension's for the smallest.
    const float turns = sqrt(9.81 * size * (1.0 + size * size / (370.0 * 370.0))) / (2.0 * M_PI_F);
    const float phase = 2.0 * M_PI_F * fract(round(turns * kPeriod) / kPeriod * u.time);
    float s, c;
    s = sincos(phase, c);
    // (Going the way of k: the phase falls with time.)
    const float2 h = Times(waves[i].there, float2(c, -s)) + Times(waves[i].back, float2(c, s));
    const float2 ih = TimesI(h), way = k / size;
    // What's a + i b: a's wave plus i times b's.
    const float2 movedX = ih * way.x, movedY = ih * way.y, height = h, twist = -h * way.x * k.y;
    const float2 slopeX = ih * k.x, slopeY = ih * k.y, pinchX = -h * way.x * k.x, pinchY = -h * way.y * k.y;
    out[i] = float4(movedX + TimesI(movedY), height + TimesI(twist));
    out[i + kSquares * N * N] = float4(slopeX + TimesI(slopeY), pinchX + TimesI(pinchY));
}

// Adds the waves up along a row (`stride` 1) or a column (N): a line to a
// threadgroup of 64, in four steps of radix 4, back and forth between two lines.
// `turns`: the cosine and sine of each Nth of a circle.
kernel void wave_add(device float4* data [[buffer(0)]], constant uint& stride [[buffer(1)]],
                     constant float2* turns [[buffer(2)]],
                     threadgroup float4* a [[threadgroup(0)]], threadgroup float4* b [[threadgroup(1)]],
                     uint3 group [[threadgroup_position_in_grid]], uint j [[thread_index_in_threadgroup]]) {
    const uint first = group.y * N * N + group.x * (stride == 1 ? N : 1);
    for (uint i = j; i < N; i += 64) {
        a[i] = data[first + i * stride];
    }
    threadgroup float4* from = a;
    threadgroup float4* to = b;
    for (uint p = 1; p < N; p *= 4) {
        threadgroup_barrier(mem_flags::mem_threadgroup);
        const uint k = j & (p - 1);
        const uint turn = k * (N / (4 * p));  // of N to the full circle
        float4 x[4];
        for (uint q = 0; q < 4; q++) {
            const float2 by = turns[turn * q];
            const float4 v = from[j + q * 64];
            x[q] = float4(Times(v.xy, by), Times(v.zw, by));
        }
        const float4 e = x[0] + x[2], f = x[0] - x[2], g = x[1] + x[3], d = x[1] - x[3];
        const float4 h = float4(TimesI(d.xy), TimesI(d.zw));
        const uint o = ((j - k) << 2) + k;
        to[o] = e + g;
        to[o + p] = f + h;
        to[o + 2 * p] = e - g;
        to[o + 3 * p] = f - h;
        threadgroup float4* t = from;
        from = to;
        to = t;
    }
    threadgroup_barrier(mem_flags::mem_threadgroup);
    for (uint i = j; i < N; i += 64) {
        data[first + i * stride] = from[i];
    }
}

// The surface for the shaders. Where it folds over itself, a crest breaks: its
// foam stays a while.
kernel void wave_surface(const device float4* data [[buffer(0)]], device float* foams [[buffer(1)]],
                         constant WaveUniforms& u [[buffer(2)]],
                         texture2d_array<float, access::write> moved [[texture(0)]],
                         texture2d_array<float, access::write> slope [[texture(1)]],
                         uint3 at [[thread_position_in_grid]]) {
    const uint i = (at.z * N + at.y) * N + at.x;
    const float4 a = data[i], b = data[i + kSquares * N * N];
    const float2 stretch = 1.0 + u.chop * b.zw;
    const float twist = u.chop * a.w;
    const float fold = stretch.x * stretch.y - twist * twist;
    const float2 s = b.xy / max(stretch, 0.35);
    float foam = foams[i] * exp(-u.step * (at.z == 0 ? 0.45 : 0.9));
    if (at.z < 2 && u.foam > 0.0) {
        foam = max(foam, saturate((u.foam - fold) * 2.5));
    }
    foams[i] = foam;
    moved.write(float4(a.xy * u.chop, a.z, foam), at.xy, at.z);
    slope.write(float4(s, dot(s, s), 0.0), at.xy, at.z);
}

// The nearest and next nearest of points strewn over a square that repeats.
static float2 Hash(int2 p, int size, uint seed) {
    const uint2 q = uint2((p % size + size) % size);
    uint h = q.x * 374761393u + q.y * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    const uint g = (h ^ (h >> 16)) * 2654435769u;
    return float2(float(h >> 16), float(g >> 16)) / 65536.0;
}
static float Bubbles(float2 at, int size, uint seed) {
    const int2 cell = int2(floor(at));
    float near = 9.0, next = 9.0;
    for (int y = -1; y <= 1; y++) {
        for (int x = -1; x <= 1; x++) {
            const int2 c = cell + int2(x, y);
            const float d = distance(at, float2(c) + Hash(c, size, seed));
            next = min(next, max(d, near));
            near = min(near, d);
        }
    }
    return next - near;  // 0 where two bubbles meet
}

// Foam: a net of bubbles' edges, big and small, torn into patches.
kernel void water_foam(texture2d<float, access::write> to [[texture(0)]], uint2 at [[thread_position_in_grid]]) {
    const float2 p = (float2(at) + 0.5) / float(to.get_width());
    const float2 bend = float2(sin(2.0 * M_PI_F * (p.y * 3.0 + 0.2 * sin(2.0 * M_PI_F * p.x * 2.0))),
                               sin(2.0 * M_PI_F * (p.x * 2.0 + 0.3 * sin(2.0 * M_PI_F * p.y * 3.0)))) * 0.012;
    const float2 q = p + bend;
    const float net = 0.45 * smoothstep(0.45, 0.0, Bubbles(q * 11.0, 11, 1)) +
                      0.35 * smoothstep(0.5, 0.0, Bubbles(q * 27.0, 27, 2)) +
                      0.2 * smoothstep(0.55, 0.0, Bubbles(q * 61.0, 61, 3));
    const float patches = smoothstep(0.75, 0.1, Bubbles(p * 5.0 + 0.3, 5, 4));
    to.write(float4(saturate(net * mix(0.75, 1.2, patches))), at);
}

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

kernel void water_sky(texture2d_array<float, access::write> to [[texture(0)]], texturecube<float> sky [[texture(1)]],
                      uint3 at [[thread_position_in_grid]]) {
    constexpr sampler s(filter::linear, mip_filter::nearest);
    float3 sum = 0.0;
    for (uint i = 0; i < 64; i++) {
        const float2 in = (float2(i % 8, i / 8) + 0.5) / 8.0;
        const float2 p = (float2(at.xy) + in) / float(to.get_width()) * 2.0 - 1.0;
        const float3 c = sky.sample(s, CubeDirection(at.z, p), level(1.0)).rgb;
        sum += c * c;  // (about what light it is, not how it's shown)
    }
    to.write(float4(sum / 64.0, 1.0), at.xy, at.z);
}
)msl";

}  // namespace frontline::render
