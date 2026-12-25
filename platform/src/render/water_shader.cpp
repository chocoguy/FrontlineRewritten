// The water's shaders (water.h). They're compiled as one with the scene's
// (scene_shader.cpp), whose Placed, Fogged and Tinted they use.

#include "water.h"

namespace frontline::render {

const char kWaterShaderSource[] = R"msl(
struct WaterUniforms {
    float4 view[3];
    float proj[8];
    float4 fog, fogColor;
    float4 map;       // its corner, and one over its size
    float4 eye;       // the camera; the water's level
    float4 shallow, deep;
    float4 crest;     // what's added where the light comes through a wave; how much sky it reflects
    float4 foam;      // its color; how much of it there is
    float4 side;      // the waves' squares' sides; the highest waves
    float4 wind;      // the way it blows; the time; whether there's a sky
    float4 surf;      // the breakers' height and length, how many have come in, how high they run up
    float4 extra;     // how much it hides; how bright what stands around it is in it
    uint tint, skyTint, boats, pad0;
    float4 boat[16][2];  // its middle, and which way it lies; half its width and length, its speed
};

struct WaterRing {
    float2 middle;
    float cell, span;
};

struct WaterOut {
    float4 pos [[position]];
    float3 at;
    float2 rest;   // where it would be without waves
    float2 share;  // of the waves' full height it has; its own height over that
    float lift;    // of the breakers' full height
    float level;   // the water's, here
};

constexpr sampler kMapSampler(filter::linear, address::clamp_to_edge);
constexpr sampler kWaveSampler(filter::linear, mip_filter::linear, address::repeat);
constexpr sampler kSlopeSampler(filter::linear, mip_filter::linear, address::repeat, max_anisotropy(4));

// How far a place is outside a boat's hull (negative inside), in the level's units.
static float FromBoat(float2 p, constant float4* boat) {
    const float2 d = p - boat[0].xy;
    const float2 way = boat[0].zw;
    const float2 q = abs(float2(d.x * way.y - d.y * way.x, dot(d, way))) - boat[1].xy;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0);
}

// Light under a tint, which goes for colors as they're shown.
static float3 Dimmed(float3 light, uint tint) {
    const float3 shown = Tinted(float4(sqrt(light), 1.0), tint).rgb;
    return shown * shown;
}

// Smooth noise, 0 to 1.
static float Smooth(float2 p) {
    const float2 i = floor(p), f = p - i, w = f * f * (3.0 - 2.0 * f);
    float4 v;
    for (uint c = 0; c < 4; c++) {
        const float2 q = i + float2(c & 1, c >> 1);
        v[c] = fract(sin(dot(q, float2(127.1, 311.7))) * 43758.547);
    }
    return mix(mix(v.x, v.y, w.x), mix(v.z, v.w, w.x), w.y);
}

// The surf at a place `shore` away from the land. Waves come in one after
// another, steep in front; they break, run on as foam, lower and lower, and up
// the shore and back. No two are the same, nor one all along the beach.
struct Surf {
    float height;  // over the water at rest
    float white;   // how much foam
    float wash;    // how high the water stands on the shore
    float come, wave, size;  // for SurfRise: which wave it is here, and how big
};
// How high wave `wave` stands at a distance from the shore.
static float SurfRise(float from, float come, float wave, float size, float4 surf) {
    const float f = saturate(pow(from / surf.y, 0.88) + come - wave);
    const float broken = smoothstep(surf.y * 2.5, surf.y * 1.7, from);
    const float grown = smoothstep(surf.y * 3.6, surf.y * 2.3, from) * mix(0.3, 1.0, smoothstep(0.0, surf.y * 1.9, from));
    return size * grown * smoothstep(0.0, mix(0.2, 0.09, broken), f) * pow(1.0 - f, 2.4);
}
static Surf SurfAt(float2 at, float shore, float4 surf) {
    Surf o = {0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
    const float reach = surf.y * 3.6;
    if (surf.x <= 0.0 || shore > reach) {
        return o;
    }
    const float from = max(shore, 0.0);
    // Parts of the beach get them sooner than others.
    const float come = surf.z + (Smooth(at / 23.0) - 0.5) * 1.1 + (Smooth(at / 7.3 + 40.0) - 0.5) * 0.2 +
                       (Smooth(at / 1.9 + 80.0) - 0.5) * 0.07 + (Smooth(at / 0.55) - 0.5) * 0.03;
    // (Closer together where it's shallow.)
    const float along = pow(from / surf.y, 0.88) + come;
    const float n = floor(along), f = along - n;
    const float big = mix(0.5, 1.0, fract(sin(n * 78.233) * 43758.547));
    const float part = smoothstep(0.2, 0.7, Smooth(at / 17.0 + n * 7.77));
    const float broken = smoothstep(surf.y * 2.5, surf.y * 1.7, from);
    const float grown = smoothstep(reach, surf.y * 2.3, from) * mix(0.3, 1.0, smoothstep(0.0, surf.y * 1.9, from));
    o.come = come;
    o.wave = n;
    o.size = surf.x * 1.35 * big * mix(0.3, 1.0, part);
    o.height = SurfRise(from, come, n, o.size, surf);
    const float front = smoothstep(0.0, 0.035, f) * exp(-f * mix(9.0, 4.0, part));
    o.white = broken * big * (front * mix(0.55, 1.25, part) + 0.42 * exp(-f * 1.9)) +
              (1.0 - broken) * part * smoothstep(0.7, 1.0, big) * smoothstep(0.06, 0.12, f) * smoothstep(0.3, 0.15, f) * grown;
    // The one that's reached the shore: up it quickly, back slowly.
    const float m = floor(come), g = come - m;
    const float size = mix(0.45, 1.0, fract(sin(m * 78.233) * 43758.547)) * mix(0.6, 1.0, Smooth(at / 9.0 + m * 3.3));
    o.wash = surf.w * size * smoothstep(0.0, 0.25, g) * pow(1.0 - g, 1.25) * 1.6 * smoothstep(surf.y * 0.8, 0.0, from);
    return o;
}

// The grid (water.mm): squares around the camera, each with cells twice the
// size of the one's inside it. Towards its edge a square's corners slide onto
// the next one's, so there's no crack between them.
vertex WaterOut water_vertex(uint vid [[vertex_id]], constant WaterUniforms& u [[buffer(0)]],
                             constant WaterRing& ring [[buffer(1)]], texture2d<float> map [[texture(0)]],
                             texture2d_array<float> moved [[texture(1)]]) {
    const uint across = uint(ring.span) * 2 + 1;
    const float2 cell = float2(vid % across, vid / across) - ring.span;
    const float out = max(abs(cell.x), abs(cell.y)) / ring.span;
    const float slide = saturate((out - 0.75) / 0.2);
    const float2 odd = fract(cell * 0.5) * 2.0;
    const float2 at = ring.middle + (cell - odd * slide) * ring.cell;

    // Waves are lower where it's shallow, by a boat, and by the camera, which
    // they mustn't go over (or, from below, under).
    const float4 here = map.sample(kMapSampler, (at - u.map.xy) * u.map.zw, level(0.0));
    float share = smoothstep(0.0, 1.0, here.y / (u.side.w * 2.5));
    float lift = 1.0;
    for (uint b = 0; b < u.boats; b++) {
        share = min(share, mix(min(0.35 / max(u.side.w, 0.01), 1.0), 1.0, smoothstep(0.0, 4.0, FromBoat(at, u.boat[b]))));
    }
    const float base = u.eye.w + here.w;
    const float room = abs(u.eye.z - base) * 0.55 + max(distance(at, u.eye.xy) - 0.5, 0.0) * 0.12;
    share = min(share, room / max(u.side.w, 0.01));
    lift = min(lift, room / max(u.surf.x * 1.35, 0.01));

    float3 by = 0.0;
    for (uint s = 0; s < 3; s++) {
        const float smaller = log2(ring.cell * (1.0 + slide) * 256.0 / u.side[s]);
        by += moved.sample(kWaveSampler, at / u.side[s], s, level(max(smaller, 0.0))).xyz;
    }
    by *= share;
    const Surf surf = SurfAt(at, here.z, u.surf);
    float z = base + by.z + surf.height * lift + surf.wash;
    if (u.surf.w > 0.0 && here.z < 0.6 && here.y < 0.05 && here.y > -u.surf.w * 1.6) {
        z = max(z, base - here.y + 0.015);  // where it's run off, the sand is still wet
    }
    WaterOut o;
    o.at = float3(at + by.xy, z);
    o.rest = at;
    o.share = float2(share, by.z);
    o.lift = lift;
    o.level = base;
    float3 eye;
    o.pos = Placed(o.at, u.view, u.proj, eye);
    return o;
}

// How the water lies at a place, and what's on it.
struct WaterFace {
    bool dry;
    float4 here;        // the map's
    Surf surf;
    float wake, gusts, breaking;
    float depth, standing;  // how deep it is as it stands now; and without the film that's drawn on wet sand
    bool beach, sand;
    float2 tilt;        // the slopes of all the waves,
    float rough;        // and how much they vary within the pixel
};

static WaterFace WaterAt(WaterOut in, constant WaterUniforms& u, texture2d<float> map, texture2d_array<float> moved,
                         texture2d_array<float> slope, texture2d<float> pattern) {
    const float4 here = map.sample(kMapSampler, (in.at.xy - u.map.xy) * u.map.zw);
    float hull = 1e6, wake = 0.0;
    for (uint b = 0; b < u.boats; b++) {
        const float2 from = in.at.xy - u.boat[b][0].xy, way = u.boat[b][0].zw, hullHalf = u.boat[b][1].xy;
        const float off = FromBoat(in.at.xy, u.boat[b]), fast = saturate(u.boat[b][1].z / 3.0);
        hull = min(hull, off);
        // Foam where the hull cuts the water, spreading and fading behind it.
        const float behind = -dot(from, way) + hullHalf.y, side = abs(from.x * way.y - from.y * way.x);
        const float spread = hullHalf.x + 0.25 + max(behind, 0.0) * 0.11;
        const float edge = smoothstep(0.55 + behind * 0.05, 0.0, abs(side - spread)) * step(0.0, behind);
        const float churned = smoothstep(hullHalf.x + 0.3, hullHalf.x * 0.4, side) * step(hullHalf.y * 2.0, behind);
        wake = max(wake, fast * exp(-max(behind, 0.0) / 11.0) * max(edge * 0.95, churned * 1.1));
        wake = max(wake, (0.35 + 0.45 * fast) * smoothstep(0.7, 0.0, off));
    }
    // (A boat is dry inside, though its deck may lie lower than the water.)
    const bool dry = here.x < 0.0 || hull < -0.15;

    // Gusts and calmer patches, much bigger than the waves, which also hide
    // what repeats.
    const float2 drift = u.wind.xy * u.wind.z;
    const float gust = pattern.sample(kWaveSampler, (in.rest - drift * 1.5) / 173.0, level(6.0)).r +
                       pattern.sample(kWaveSampler, (in.rest.yx - drift.yx * 0.8) / 419.0, level(5.0)).r;
    const float gusts = smoothstep(0.35, 0.95, gust);

    // How deep it is here, as it stands now, and the surf.
    const Surf surf = SurfAt(in.rest, here.z, u.surf);
    const bool beach = u.surf.w > 0.0 && here.y < 2.0 && here.z < u.surf.y;
    const bool sand = beach && here.z < 0.6;  // (not a rock in the water)
    const float depth = here.y + (in.at.z - in.level);
    // (Without the film that's drawn on wet sand.)
    const float standing = beach ? here.y + surf.wash + surf.height * in.lift + in.share.y : depth;

    // The slopes of all the waves, and how much they vary within the pixel.
    float2 tilt = 0.0;
    float rough = 0.0;
    float breaking = 0.0;
    const float ruffled = smoothstep(0.0, 0.35, standing);
    for (uint s = 0; s < 3; s++) {
        // (Small ones there are in the shallows too.)
        const float least = s == 0 ? 0.0 : s == 1 ? 0.3 : 0.75;
        const float much = max(in.share.x, least) * ruffled * (s == 2 ? mix(0.55, 1.35, gusts) : 1.0);
        const float2 st = in.rest / u.side[s];
        const float4 t = slope.sample(kSlopeSampler, st, s);
        tilt += t.xy * much;
        rough += max(t.z - dot(t.xy, t.xy), 0.0) * much * much;
        if (s < 2) {
            breaking = max(breaking, moved.sample(kSlopeSampler, st, s).w * (s == 0 ? 1.0 : 0.7));
        }
    }
    if (surf.height > 0.002 && here.z > 0.0) {
        // The breakers' own slope: which way the shore is, and how they rise that
        // way. (It's the same wave a hand's breadth on: working all of it out
        // again there cost more than the rest of the water.)
        const float2 step = 1.5 * u.map.zw, st = (in.rest - u.map.xy) * u.map.zw;
        const float2 out = float2(map.sample(kMapSampler, st + float2(step.x, 0.0)).z - map.sample(kMapSampler, st - float2(step.x, 0.0)).z,
                                  map.sample(kMapSampler, st + float2(0.0, step.y)).z - map.sample(kMapSampler, st - float2(0.0, step.y)).z);
        const float2 way = out / max(length(out), 1e-4);
        const float rise = SurfRise(here.z + 0.12, surf.come, surf.wave, surf.size, u.surf) -
                           SurfRise(max(here.z - 0.12, 0.0), surf.come, surf.wave, surf.size, u.surf);
        tilt += way * clamp(rise / 0.24, -1.6, 1.6) * in.lift;
    }
    return {dry, here, surf, wake, gusts, breaking, depth, standing, beach, sand, tilt, rough};
}

// (Seen flat, only the waves' near sides show: a slope that faces away is hidden.)
static float3 SeenSide(float3 n, float3 toEye) {
    const float facing = dot(n, toEye);
    return facing < 0.02 ? normalize(n + toEye * (0.02 - facing)) : n;
}

// How it lies, for the rays (rays.h BeginWaterMirror).
struct WaterLies {
    float4 face [[color(0)]];
    float ahead [[color(1)]];
};
fragment WaterLies water_lies(WaterOut in [[stage_in]], constant WaterUniforms& u [[buffer(0)]],
                              texture2d<float> map [[texture(0)]], texture2d_array<float> moved [[texture(1)]],
                              texture2d_array<float> slope [[texture(2)]], texture2d<float> pattern [[texture(3)]]) {
    const WaterFace w = WaterAt(in, u, map, moved, slope, pattern);
    if (w.dry) {
        discard_fragment();
    }
    const float3 n = SeenSide(normalize(float3(-w.tilt, 1.0)), normalize(u.eye.xyz - in.at));
    return {float4(n.xy, sqrt(w.rough), 1.0), -dot(u.view[2], float4(in.at, 1.0))};
}

// What's mirrored at a pixel that isn't the sky, as the rays found it (rays_water): its
// light, and how much of what's mirrored it is. Water too rough for the pixel to show
// smears it: up and down the most, and the more the farther behind the water it is.
static float4 Mirrored(texture2d<float> colors, texture2d<float> shows, float2 pixel, float away, float flat, float spread,
                       float across) {
    constexpr sampler s(filter::linear, mip_filter::linear, address::clamp_to_edge);
    const float2 one = 1.0 / float2(colors.get_width(), colors.get_height()), at = pixel * 0.5 * one;
    // (By a crate or a post some of the water around wasn't seen. Farther out, some was.)
    float least = 0.0;
    float2 there = shows.sample(s, at, level(0.0)).xy;
    while (there.x < 0.05 && least < 4.0) {
        least += 1.0;
        there = shows.sample(s, at, level(least)).xy;
    }
    if (there.x < 0.001) {
        return float4(0.0);
    }
    // (How far what's mirrored around here is, where that isn't the sky.)
    const float round = max(least, 3.0);
    const float far = shows.sample(s, at, level(round)).y / max(colors.sample(s, at, level(round)).a, 1e-3);
    const float tall = min(1.4 * spread * across * far / (far + away), 48.0), wide = tall * flat;
    float4 sum = 0.0;
    float share = 0.0;
    const float smaller = max(least, log2(max(max(wide * 1.5, tall * 0.5), 1.0)));
    for (int i = -3; i <= 3; i++) {
        const float2 from = at + float2(0.0, float(i) * tall * 0.5) * one;
        const float much = exp(-0.125 * float(i * i));
        sum += colors.sample(s, from, level(smaller)) * much;
        share += shows.sample(s, from, level(smaller)).x * much;
    }
    return sum / max(share, 1e-4);
}

fragment float4 water_fragment(WaterOut in [[stage_in]], constant WaterUniforms& u [[buffer(0)]],
                               texture2d<float> map [[texture(0)]], texture2d_array<float> moved [[texture(1)]],
                               texture2d_array<float> slope [[texture(2)]], texture2d<float> pattern [[texture(3)]],
                               texturecube<float> sky [[texture(4)]],
                               texture2d<float> mirrored [[texture(5), function_constant(kRays)]],
                               texture2d<float> mirrors [[texture(6), function_constant(kRays)]]) {
    const WaterFace w = WaterAt(in, u, map, moved, slope, pattern);
    if (w.dry) {
        discard_fragment();
    }
    const float4 here = w.here;
    const Surf surf = w.surf;
    const float2 tilt = w.tilt;
    const float wake = w.wake, gusts = w.gusts, breaking = w.breaking, depth = w.depth, standing = w.standing, rough = w.rough;
    const bool beach = w.beach, sand = w.sand;
    const float3 to = u.eye.xyz - in.at;
    const float away = length(to);
    const float3 toEye = to / away;
    const bool under = u.eye.z < in.level;
    float3 n = normalize(float3(-tilt, 1.0));
    if (under) {
        // From below: the sky through it, squeezed into a circle overhead, and
        // past that only the water mirrored in it.
        const float3 down = -n;
        const float3 bent = refract(-toEye, down, 1.33);
        const float3 fogged = u.fogColor.rgb * u.fogColor.rgb;
        float3 color = u.deep.rgb * u.deep.rgb * 0.8 + fogged * 0.4;
        if (dot(bent, bent) > 0.0) {
            const float3 sky3 = u.wind.w > 0.0 ? sky.sample(kWaveSampler, bent, level(2.0)).rgb : fogged;
            const float through = 1.0 - pow(1.0 - saturate(dot(bent, n)), 5.0);
            color = mix(color, sky3 * float3(0.75, 1.0, 1.0) * 2.2, through * 0.85);
        }
        const float2 lace = in.rest + tilt * 0.3;
        const float net = pattern.sample(kSlopeSampler, lace / 6.1).r * 0.6 + pattern.sample(kSlopeSampler, lace.yx / 15.7).r * 0.4;
        color = mix(color, color * 1.7 + 0.012, smoothstep(0.35, 0.75, net) * 0.7);
        const float3 shown = Tinted(float4(sqrt(saturate(color)), 1.0), u.tint).rgb;
        return float4(Fogged(shown, in.pos.z, u.fog, u.fogColor), 1.0);
    }
    n = SeenSide(n, toEye);

    // The sky in it (Bruneton's way of averaging over rough water).
    const float spread = sqrt(rough);
    const float seen = max(dot(n, toEye), 0.0);
    const float mirror = 0.02 + 0.98 * pow(1.0 - seen, 5.0 * exp(-2.69 * spread)) / (1.0 + 22.7 * pow(spread, 1.5));
    const float3 back = WaterMirrors(toEye, n, spread);
    const float3 fogLight = u.fogColor.rgb * u.fogColor.rgb;
    float3 above = fogLight * 0.8, all = above;
    if (u.wind.w > 0.0) {
        above = sky.sample(kWaveSampler, back, level(1.0 + 4.0 * saturate(spread * 2.5))).rgb;
        all = sky.sample(kWaveSampler, float3(0.0, 0.0, 1.0), level(5.0)).rgb;
        above = Dimmed(above, u.skyTint);
    }
    above *= u.crest.w;
    if (kRays) {
        // And what stands around the water before it. (Up close the slopes have no waves
        // finer than theirs, which would leave it suddenly sharp.)
        const float4 near = Mirrored(mirrored, mirrors, in.pos.xy, away, saturate(toEye.z), sqrt(rough + 0.0004),
                                     u.proj[3] * float(mirrored.get_height()) * 0.5);
        above = above * (1.0 - saturate(near.a)) + near.rgb * u.extra.y;
    }

    // The water's own color, by its depth; and the light through a crest that
    // stands against it.
    float3 body = mix(u.shallow.rgb, u.deep.rgb, saturate(depth / 4.0));
    body *= body;
    const float lifted = saturate((in.share.y + surf.height * in.lift * 1.5) / max(u.side.w, 0.01) * 1.2 + 0.25);
    body += u.crest.rgb * u.crest.rgb * lifted * lifted * (0.35 + 0.65 * pow(1.0 - abs(toEye.z), 2.0));
    // (The night's tint is the level's for the water and its foam, but the sky's
    // for what's mirrored.)
    float3 color = mix(Dimmed(body, u.tint), above, saturate(mirror));

    // Foam where crests have broken, and along a hull.
    const float2 wash = in.rest + tilt * 0.15;
    const float near = pattern.sample(kSlopeSampler, wash / 4.7).r;
    const float wide = pattern.sample(kSlopeSampler, (wash.yx + 3.1) / 13.3).r;
    const float fizz = pattern.sample(kSlopeSampler, (in.rest + tilt * 0.05) / 1.37).r;
    const float close = smoothstep(14.0, 2.0, away);
    const float net = mix(near, wide, 0.45) * (1.0 - 0.35 * close) + fizz * 0.35 * close;
    float white = breaking * mix(0.5, 1.2, gusts) * u.foam.w * in.share.x;
    white = max(white, wake);
    white = max(white, min(surf.white, 0.92) * smoothstep(-0.02, 0.05, standing));
    if (beach) {
        // The wash's edge.
        white = max(white, 0.8 * smoothstep(0.0, 0.02, standing) * smoothstep(0.11, 0.03, standing));
    }
    // (From far off the net is too fine to see: as much white, spread evenly.)
    const float fine = saturate(fwidth(in.rest.x + in.rest.y) * 1.5);
    const float covered = mix(smoothstep(0.8 - white * 0.8, 1.1 - white * 0.8, net + 0.1), white * 0.5, fine) * saturate(white * 6.0);
    const float3 lit = u.foam.rgb * u.foam.rgb * mix(float3(1.0), saturate(all * 6.0), 0.35);
    // (Thin at its edges, and shaded by the bubbles and the waves it lies on.)
    const float thick = mix(0.5, 1.12, smoothstep(0.05, 0.75, net * (0.35 + white * 0.65))) *
                        mix(1.0, 0.72 + 0.5 * fizz, close) * (0.55 + 0.45 * n.z);
    color = mix(color, Dimmed(lit * thick, u.tint), saturate(covered));

    // How much of what's under it shows.
    float solid = 1.0 - exp(-max(standing, 0.0) * u.extra.x / max(seen, 0.18)) * (1.0 - mirror);
    solid = max(solid, saturate(covered));
    if (sand && standing < 0.03) {
        // Wet sand: darker, and it shines, until it's dry higher up.
        const float wet = smoothstep(u.surf.w * 1.25, u.surf.w * 0.55, -here.y);
        const float shine = 0.02 + 0.98 * pow(1.0 - saturate(toEye.z), 5.0);
        const float3 sheen = above * shine;
        const float film = max(0.42, shine) * wet;
        const float share = smoothstep(0.0, 0.03, standing);
        color = mix(sheen / max(max(0.42, shine), 0.01), color, share);
        solid = mix(film, solid, share);
    } else if (here.y > 0.0 && !beach) {
        solid = max(solid, smoothstep(0.0, 0.15, here.y) * 0.3);
    }
    if (solid < 0.004) {
        discard_fragment();
    }
    return float4(Fogged(sqrt(saturate(color)), in.pos.z, u.fog, u.fogColor), solid);
}
)msl";

}  // namespace frontline::render
