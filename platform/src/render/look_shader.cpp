// How the particles with a look of ours are drawn (effect_looks.h), compiled
// after the scene's shaders, which place them, and the noise (flash_shader.cpp).

#include "effect_looks.h"

namespace frontline::render {

const char kLookShaderSource[] = R"msl(

// (EffectKind's, those drawn here.)
constant uint kLookFireball = 1, kLookFlame = 2, kLookSmoke = 3, kLookPuff = 4, kLookDirt = 5, kLookSplash = 6,
              kLookChunks = 7;
constant uint kFireFrames = 36, kSmokeFrames = 24, kThrownFrames = 24;  // (effect_sheets.h)

struct LookOut {
    float4 pos [[position]];
    float4 color;
    float2 at;      // -1 to 1 across it
    float age;      // how far through its life, 0 to 1
    float above;    // how high over the ground, in meters
    float2 off;     // how far from the camera, and how far before that it begins to thin
    float own [[SAME_ALL_OVER]];  // the particle's own number, 0 to 1
    float record [[SAME_ALL_OVER]];
};

vertex LookOut look_vertex(uint vid [[vertex_id]], uint iid [[instance_id]],
                           const device Emitter* emitters [[buffer(0)]],
                           const device Emission* emissions [[buffer(1)]],
                           constant ParticleUniforms& u [[buffer(2)]]) {
    const device Emitter& e = emitters[iid];
    const uint particle = vid / 4, corner = vid % 4, index = particle % e.rate;
    const Emission from = emissions[e.emission + particle / e.rate];
    // Flying out at once and slowing down, they end where the disc's do.
    Emission then = from;
    const float life = from.age / max(from.t, 1e-4);  // in seconds
    if (e.tint.w > 0.0 && from.t > 0.0) {
        then.t = mix(from.t, (1.0 - exp(-9.0 * from.age)) / (1.0 - exp(-9.0 * life)), e.tint.w);
        then.age = life * then.t;
    }
    const Corner at = ParticleCorner(e, then, index, corner);
    // Its corners, spread from its middle.
    const Corner across = ParticleCorner(e, then, index, (corner + 2) % 4);
    float3 middle = (at.pos + across.pos) * 0.5;
    if (e.tint.w > 0.0) {
        // From the blast's middle, not from where the disc's come out around it.
        Emission born = from;
        born.t = born.age = 0.0;
        const float3 out = (ParticleCorner(e, born, index, corner).pos + ParticleCorner(e, born, index, (corner + 2) % 4).pos) * 0.5;
        middle -= out * e.tint.w * exp(-11.0 * from.age);
    }
    const float3 half_ = at.pos - (at.pos + across.pos) * 0.5;
    const float2 side = float2(corner == 1 || corner == 2 ? 1.0 : -1.0, corner < 2 ? 1.0 : -1.0);
    LookOut o;
    o.own = FlashHash(float3(float(uint(from.seed) & 0xFFFFu), float(index), 7.0));
    float3 place = middle + half_ * e.look.x;
    o.at = side;
    if (e.kind == kLookFireball || e.kind == kLookSmoke) {
        // Upright but for a little, as they're lit from above, and as wide as high.
        const float reach = length(half_) * 0.7071 * e.look.x * (0.85 + 0.3 * fract(o.own * 53.0));
        const float lean = (fract(o.own * 17.0) - 0.5) * 0.9 + (fract(o.own * 29.0) - 0.5) * from.t;
        const float2 way = float2(side.x * cos(lean) - side.y * sin(lean), side.x * sin(lean) + side.y * cos(lean));
        place = middle + (e.right.xyz * way.x + e.up.xyz * way.y) * reach;
        o.at.x *= fract(o.own * 7.0) < 0.5 ? -1.0 : 1.0;
    } else if (e.kind == kLookFlame || e.kind == kLookDirt || e.kind == kLookSplash) {
        // As wide and as high as the disc's, whichever way that's turned.
        const float3 next = ParticleCorner(e, then, index, (corner + 1) % 4).pos;
        const float one = 0.5 * length(next - at.pos), other = 0.5 * length(across.pos - next);
        float wide = corner % 2 == 0 ? one : other, high = corner % 2 == 0 ? other : one;
        float2 up = float2(0.0, 1.0);
        if (e.kind == kLookFlame) {
            // Upright, and it stays on what's burning: the disc's go up in smoke one
            // over another, ours lick up as far as those get.
            Emission first = from, last = from;
            first.t = first.age = 0.0, last.t = 1.0, last.age = life;
            const float3 foot = (ParticleCorner(e, first, index, corner).pos + ParticleCorner(e, first, index, (corner + 2) % 4).pos) * 0.5;
            const float3 top = (ParticleCorner(e, last, index, corner).pos + ParticleCorner(e, last, index, (corner + 2) % 4).pos) * 0.5;
            const float small = min(high, 1.5 * wide);
            high = small + 0.25 * abs(dot(top - foot, e.up.xyz));
            wide = max(wide, 0.7 * high);
            middle = foot + 0.15 * (middle - foot) + e.up.xyz * (0.85 * high * e.look.x - small);
        } else if (e.more.y > 0.5) {
            high = wide = sqrt(high * wide);
            const float turned = o.own * 40.0;
            up = float2(sin(turned), cos(turned));
        } else {
            // Its way is out of the blast, more up than not.
            wide = max(wide, 0.65 * high);
            const float2 out = float2(dot(middle, e.right.xyz), dot(middle, e.up.xyz));
            up = normalize(float2(out.x, max(out.y, 0.0) + 0.6 * abs(out.x) + 0.25 * high + 1e-3));
        }
        const float2 along = side * float2(wide, high) * e.look.x;
        const float2 way = float2(along.x * up.y + along.y * up.x, along.y * up.y - along.x * up.x);
        place = middle + e.right.xyz * way.x + e.up.xyz * way.y;
        o.at.x *= fract(o.own * 7.0) < 0.5 ? -1.0 : 1.0;
    }
    float3 eye;
    o.pos = Placed(place, e.place, u.proj, eye);
    o.off = float2(-eye.z, 0.0);
    if (e.kind != kLookPuff && e.kind != kLookChunks && u.proj[0] == 0.0) {
        // A little nearer the camera, where it looks the same, so that the ground
        // or a wall it's at doesn't cut it off as sharply.
        o.off.y = min(0.4 * length(half_) * e.look.x, 0.4);
        eye *= 1.0 - min(o.off.y / max(length(eye), 1e-3), 0.5);
        o.pos = float4(o.pos.xy * (-eye.z / o.pos.w), u.proj[5] * eye.z + u.proj[6] - eye.z, -eye.z);
    }
    o.color = ParticleCorner(e, from, index, 0).color / 255.0;
    // (One that comes out late is as far burnt as the blast is by then: it's a part
    // of it, not one more.)
    const float late = e.kind == kLookFireball ? 0.7 * from.emitterAge : 0.0;
    o.age = (from.age + late) / (life + late);
    if (e.kind == kLookFireball) {
        // White-hot for no longer in a big one than in a small one.
        o.age = mix(0.32 * (1.0 - exp(-(from.age + late) * 13.0)), 1.0, o.age);
    }
    o.above = dot(place, e.height.xyz) + e.height.w;
    o.record = float(iid);
    return o;
}

// A gun's puff: soft, uneven, and a little lighter on top. As the disc's picture,
// half solid in the middle. One this near fills the view, and a machine gun's stand there a dozen
// deep: the fine folds can't be told apart in those, and cost the most. (So for all that go
// into the haze's buffer, `near`.)
constant float kPuffNear = 1.6;
static float4 Puff(float2 at, float age, float own, bool near) {
    const float3 p = float3(at * 1.5, own * 91.0 + age * 0.7);
    const float body = FlashTurbulence(p, near ? 2 : 4);
    const float r = length(at);
    const float cover = smoothstep(0.95, 0.15, r + 0.55 * body) * (0.62 + 0.5 * body);
    if (cover <= 0.0) {
        return float4(0.0);
    }
    const float above = near ? body - 0.1 : FlashTurbulence(p + float3(0.0, 0.35, 0.0), 2);
    const float shade = 0.53 + 0.16 * saturate(0.5 + 1.6 * (body - above)) + 0.06 * at.y;
    return float4(float3(shade) * float3(1.03, 1.0, 0.96), saturate(cover));
}

// A splinter: a few straight edges, and a facet along each, lit as it faces up.
static float4 Chunk(float2 at, float own) {
    float edge = -1.0, shade = 0.5;
    for (int i = 0; i < 5; i++) {
        const float which = FlashHash(float3(own * 311.0, float(i), 5.0)), turn = (float(i) + 0.8 * which) * 1.2566;
        const float2 way = float2(cos(turn), sin(turn));
        const float d = dot(at, way) / (0.45 + 0.5 * fract(which * 7.0));
        if (d > edge) {
            edge = d;
            shade = 0.55 + 0.35 * way.y + 0.3 * (fract(which * 13.0) - 0.5);
        }
    }
    const float soft = max(fwidth(edge), 0.02);
    return float4(float3(shade), smoothstep(1.0, 1.0 - 1.5 * soft, edge));
}

// A moment of one of a sheet's lives (effect_sheets.h), of `lives` of them from
// `first`: how hot, how lit, how much it covers.
static float4 MomentOf(texture2d_array<float> sheets, uint frames, float2 at, float age, float own, uint from, uint lives) {
    constexpr sampler smooth(filter::linear, mip_filter::linear, address::clamp_to_edge);
    const uint life = from + min(uint(fract(own * 5.0) * float(lives)), lives - 1);
    const float now = saturate(age) * float(frames) - 0.5;
    const uint first = uint(clamp(floor(now), 0.0, float(frames - 1))), next = min(first + 1, frames - 1);
    const float2 st = at * float2(0.5, -0.5) + 0.5;
    // (Its color doesn't count where it covers nothing.)
    const float4 a = sheets.sample(smooth, st, life * frames + first);
    const float4 b = sheets.sample(smooth, st, life * frames + next);
    return mix(a, b, saturate(now - float(first)));
}
static float4 Moment(texture2d_array<float> sheets, uint frames, float2 at, float age, float own) {
    return MomentOf(sheets, frames, at, age, own, 0, sheets.get_array_size() / frames);
}

// Burning fuel's color by its heat. (Paler than it ends up, as the flashes'.)
static float3 FireHeat(float heat) {
    const float k = 1.45 * max(heat, 0.0);
    return 1.0 - exp(-1.25 * float3(2.0, 1.12, 0.55) * pow(k, float3(1.5, 2.4, 3.9)));
}

static float4 LookColor(LookOut in, const device Emitter* emitters, constant ParticleUniforms& u,
                        texture2d_array<float> fires, texture2d_array<float> smokes, texture2d_array<float> thrown) {
    const device Emitter& e = emitters[uint(in.record + 0.5)];
    float3 color;
    float cover;
    float3 glow = float3(0.0);
    float hot = 0.0;  // with HDR, how much of it is brighter than white, and so hides what's behind it
    // The disc's own color was made for where it stands, in that light.
    const float3 tint = mix(e.tint.rgb * u.light.rgb, in.color.rgb * 2.0 * u.dim.rgb, e.more.x);
    if (e.kind == kLookFireball) {
        const float4 m = Moment(fires, kFireFrames, in.at, in.age, in.own);
        const float heat = m.x * (0.6 + 0.4 * e.look.y);
        const float3 fire = FireHeat(heat) * min(e.look.y, 1.0);
        cover = m.z * saturate(e.look.z);
        color = (0.02 + 0.19 * m.y * sqrt(m.y)) * float3(1.0, 0.92, 0.84) * (1.0 - fire) * e.tint.rgb * u.light.rgb;
        hot = e.more.w > 1.0 ? smoothstep(0.35, 0.95, heat) : 0.0;
        glow = Brighter(fire, e.more.w, hot);
    } else if (e.kind == kLookFlame) {
        const float heat = Moment(fires, kFireFrames, in.at, in.age, in.own).w;
        cover = 0.55 * saturate(1.5 * heat) * saturate(e.look.z);
        color = float3(0.0);
        glow = FireHeat(heat * (0.6 + 0.4 * e.look.y)) * min(e.look.y, 1.0) * e.tint.rgb;
        // (Its light goes with what it covers, so that many together are one fire, not a
        // white one.)
        glow *= smoothstep(0.0, 0.12, heat) * 1.35;
        hot = e.more.w > 1.0 ? smoothstep(0.3, 0.8, heat) : 0.0;
        glow = Brighter(glow, e.more.w, hot);
    } else if (e.kind == kLookDirt || e.kind == kLookSplash) {
        const bool water = e.kind == kLookSplash;
        const float4 m = MomentOf(thrown, kThrownFrames, in.at, in.age, in.own, e.more.y > 0.5 ? 2 : 0, 2);
        const float2 it = water ? m.zw : m.xy;
        // (Bits right at the camera would be as large as snowballs.)
        cover = saturate(it.y * e.look.z) * smoothstep(1.0, e.more.y > 0.5 ? 7.0 : 3.0, in.off.x);
        color = (water ? 0.50 + 0.34 * it.x : 0.05 + 0.33 * it.x) * (0.85 + 0.3 * fract(in.own * 11.0)) * tint;
    } else if (e.kind == kLookChunks) {
        const float4 it = Chunk(in.at, in.own);
        cover = it.a * saturate(4.0 * e.look.z * (1.0 - in.age));
        color = 0.30 * it.rgb * (0.6 + 0.8 * fract(in.own * 11.0)) * tint;
    } else if (e.kind == kLookSmoke) {
        // As thick as the disc's, whose particles come out some thicker than others.
        const float4 m = Moment(smokes, kSmokeFrames, in.at, in.age, in.own);
        cover = m.z * (1.0 - pow(1.0 - saturate(in.color.a * 4.0 * e.look.z), e.more.z));
        if (e.tint.w <= 0.0) {
            cover *= smoothstep(0.0, 0.15, in.age);  // (it gathers; a blast's is there at once)
        }
        color = (0.10 + 0.42 * m.y) * float3(1.03, 1.0, 0.96) * (0.8 + 0.4 * fract(in.own * 11.0)) * tint;
    } else {
        const float4 puff = Puff(in.at, in.age, in.own, u.haze != 0 || in.off.x < kPuffNear) * float4(e.tint.rgb, e.look.z);
        const float4 all = saturate(puff * in.color * float4(2.0, 2.0, 2.0, 4.0));
        // (Where it stands for all of a shot's, it's as thick as they'd be by then: the last comes
        // out as this one is an eighth through.)
        const float many = 1.0 + (e.more.z - 1.0) * saturate(in.age * 8.0);
        color = all.rgb * u.dim.rgb, cover = 1.0 - pow(1.0 - all.a, many);
    }
    cover = mix(cover, 1.0, hot);
    if (e.look.w > 0.0) {
        cover *= smoothstep(0.0, e.look.w, in.above);
    }
    // (Fire shows through the fog more than what's lit does, as the flashes do.)
    const float fogged = Fogged(float3(0.0), in.pos.z, u.fog, float4(1.0)).r;
    color = mix(saturate(color), u.fogColor.rgb, fogged) + glow * (1.0 - 0.6 * fogged);
    return float4(color * cover, cover);
}

fragment float4 look_fragment(LookOut in [[stage_in]], const device Emitter* emitters [[buffer(0)]],
                              constant ParticleUniforms& u [[buffer(2)]],
                              texture2d_array<float> fires [[texture(0)]], texture2d_array<float> smokes [[texture(1)]],
                              texture2d_array<float> thrown [[texture(3)]]) {
    return LookColor(in, emitters, u, fires, smokes, thrown);
}

// Into the buffer, where the scene's depth can be read: thinner the less room there
// is before what's behind it, down to nothing where that would cut it off.
static float Room(LookOut in, constant ParticleUniforms& u, float depth) {
    if (in.off.y <= 0.0) {
        return 1.0;
    }
    const float there = -u.proj[6] / (1.0 - u.proj[5] - depth);  // how far the scene is
    return smoothstep(-in.off.y, max(2.0 * in.off.y, 0.3), there - in.off.x);
}
fragment float4 look_soft(LookOut in [[stage_in]], const device Emitter* emitters [[buffer(0)]],
                          constant ParticleUniforms& u [[buffer(2)]],
                          texture2d_array<float> fires [[texture(0)]], texture2d_array<float> smokes [[texture(1)]],
                          texture2d_array<float> thrown [[texture(3)]], depth2d<float> scene [[texture(2)]]) {
    return LookColor(in, emitters, u, fires, smokes, thrown) * Room(in, u, scene.read(uint2(in.pos.xy) * u.divisor));
}
fragment float4 look_soft_ms(LookOut in [[stage_in]], const device Emitter* emitters [[buffer(0)]],
                             constant ParticleUniforms& u [[buffer(2)]],
                             texture2d_array<float> fires [[texture(0)]], texture2d_array<float> smokes [[texture(1)]],
                             texture2d_array<float> thrown [[texture(3)]], depth2d_ms<float> scene [[texture(2)]]) {
    return LookColor(in, emitters, u, fires, smokes, thrown) * Room(in, u, scene.read(uint2(in.pos.xy) * u.divisor, 0));
}
)msl";

}  // namespace frontline::render
