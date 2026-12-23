// The water's shaders (water.h). They're compiled as one with the scene's
// (scene_shader.cpp), whose Placed, Fogged and Tinted they use.

#include "water.h"

namespace frontline::render {

const char kWaterShaderSource[] = R"msl(
struct WaterUniforms {
    float4 view[3];
    float proj[8];
    float4 fog, fogColor;
    float4 map;      // its corner, and one over its size
    float4 eye;      // the camera; the water's level
    float4 shallow, deep;
    uint tint, pad0, pad1, pad2;
};

struct WaterRing {
    float2 middle;
    float cell, span;
};

struct WaterOut {
    float4 pos [[position]];
    float3 at;
};

constexpr sampler kMapSampler(filter::linear, address::clamp_to_edge);

// The grid (water.mm): squares around the camera, each with cells twice the
// size of the one's inside it. Towards its edge a square's corners slide onto
// the next one's, so there's no crack between them.
vertex WaterOut water_vertex(uint vid [[vertex_id]], constant WaterUniforms& u [[buffer(0)]],
                             constant WaterRing& ring [[buffer(1)]]) {
    const uint across = uint(ring.span) * 2 + 1;
    const float2 cell = float2(vid % across, vid / across) - ring.span;
    const float out = max(abs(cell.x), abs(cell.y)) / ring.span;
    const float slide = saturate((out - 0.75) / 0.2);
    const float2 odd = fract(cell * 0.5) * 2.0;
    const float2 at = ring.middle + (cell - odd * slide) * ring.cell;
    WaterOut o;
    o.at = float3(at, u.eye.w);
    float3 eye;
    o.pos = Placed(o.at, u.view, u.proj, eye);
    return o;
}

fragment float4 water_fragment(WaterOut in [[stage_in]], constant WaterUniforms& u [[buffer(0)]],
                               texture2d<float> map [[texture(0)]]) {
    const float4 here = map.sample(kMapSampler, (in.at.xy - u.map.xy) * u.map.zw);
    if (here.x < 0.0) {
        discard_fragment();
    }
    const float3 color = mix(u.shallow.rgb, u.deep.rgb, saturate(here.y / 4.0));
    return float4(Fogged(Tinted(float4(color, 1.0), u.tint).rgb, in.pos.z, u.fog, u.fogColor), 1.0);
}
)msl";

}  // namespace frontline::render
