// The shaders that trace rays (rays.h), compiled after the scene's, whose
// materials, vertices and lights they read.

namespace frontline::render {

extern const char kRaysShaderSource[] = R"msl(
#include <metal_raytracing>

struct RayRow {
    const device packed_float3* positions;
    const device packed_float3* normals;
    const device void* vertices;
    const device uint* indices;
    uint what, material, object, flags;  // (1: its vertices have colors; 2: it's seen through)
};

// How an instance is placed, as the structure over all of them was made of it.
struct RayPlaced {
    packed_float3 turn[3], at;
    uint options, mask, table, row;
    ulong structure;
};

struct RayScene {
    raytracing::instance_acceleration_structure scene;
    const device RayRow* rows;
    const device Object* objects;
    const device Material* materials;
    const device Material* levelMaterials;  // by chunk
    const device RayPlaced* placed;
    float4 toRays[3];
    float4 fogColor;
    float4 fog;
    float2 depth;
    uint fogType, tint;
    float far;
    uint numLights, pad0, pad1;
    float4 lights[16][2];  // the scene's, as the rays have them: where, how far; the color
};

constant uint kRaySolid = 1, kRayBlended = 2;  // instances' masks
constant uint kRayHolesAt = 5, kRayLeavesAt = 6;  // where kernels have the tables of these functions
constant float kSoftLight = 0.6;  // lights this big have soft shadows
constant float kLampsOver = 12.0;  // how much brighter than painted a lamp is, mirrored

using RayQuery = raytracing::intersection_query<raytracing::triangle_data, raytracing::instancing>;
using RaySearch = raytracing::intersector<raytracing::triangle_data, raytracing::instancing>;
using RayTable = raytracing::intersection_function_table<raytracing::triangle_data, raytracing::instancing>;

// A place on a triangle that a ray met.
struct RayPlace {
    uint row, triangle;
    float2 at;    // how much of its second and third corners
    float away;   // along the ray
    float3x3 turn;  // from its own space to the rays'
};

// What's there: its color as the picture would have it without fog, and how much
// it hides.
struct RaySurface {
    float4 color;
    float3 normal;  // to the side the ray came from
    float flash;    // how much of the light on it is the scene's lights'
};

// What an instance says it is: its first row, whether it's seen through, and whether its
// triangles have a RayLeaf each.
constant uint kRayRowBits = 0x3fffffff, kRayThrough = 1u << 30, kRayLeafy = 1u << 31;

static uint RowOf(uint instance, uint geometry) { return (instance & kRayRowBits) + geometry; }

static float3x3 TurnOf(constant RayScene& s, uint instance) {
    const device RayPlaced& p = s.placed[instance];
    return float3x3(p.turn[0], p.turn[1], p.turn[2]);
}

struct RayCorners {
    uint v[3];
    float share[3];
};

static RayCorners CornersOf(const device RayRow& row, uint triangle, float2 at) {
    RayCorners c;
    for (uint i = 0; i < 3; i++) {
        c.v[i] = row.indices[triangle * 3 + i];
    }
    c.share[0] = 1.0 - at.x - at.y;
    c.share[1] = at.x;
    c.share[2] = at.y;
    return c;
}

static float2 RayCoordinate(const device RayRow& row, uint v) {
    switch (row.what) {
    case 0: return float2(((const device Vertex*)row.vertices)[v].st);
    case 1: return float2(((const device RigidVertex*)row.vertices)[v].st);
    default: {
        const SkinVertex s = ((const device SkinVertex*)row.vertices)[v];
        return float2(short2(s.st)) * (float(1u << s.stShift) / 16384.0);
    }
    }
}

static const device Material& RayMaterialOf(constant RayScene& s, const device RayRow& row, uint v) {
    return row.what == 0 ? s.levelMaterials[((const device Vertex*)row.vertices)[v].chunk] : s.materials[row.material];
}

// The alpha of what's at a place that may be a hole.
static float RayAlpha(constant RayScene& s, uint which, uint triangle, float2 at) {
    const device RayRow& row = s.rows[which];
    const RayCorners c = CornersOf(row, triangle, at);
    float2 st = 0.0;
    float alpha = 0.0;
    for (uint i = 0; i < 3; i++) {
        st += RayCoordinate(row, c.v[i]) * c.share[i];
        alpha += c.share[i] * (row.what == 0   ? float(((const device Vertex*)row.vertices)[c.v[i]].color.a) / 255.0
                               : row.what == 1 && (row.flags & 1) != 0
                                   ? float(((const device RigidVertex*)row.vertices)[c.v[i]].color.a) / 255.0
                                   : s.objects[row.object].material.a);
    }
    const device Material& m = RayMaterialOf(s, row, c.v[0]);
    return m.textured != 0 ? m.texture.sample(m.s, st, level(0.0)).a * alpha : alpha;
}

// What a ray has to know of a triangle of the level that may be a leaf: it's kept with it
// in the structure, since a ray through a wood asks dozens.
struct RayLeaf {
    packed_float2 st[3];
    packed_uchar3 alpha;
    uchar pad;
    uint chunk;
};

static float LeafAlpha(constant RayScene& s, const device RayLeaf& leaf, float2 at) {
    const float3 share = float3(1.0 - at.x - at.y, at);
    const float alpha = dot(float3(uchar3(leaf.alpha)), share) / 255.0;
    const device Material& m = s.levelMaterials[leaf.chunk];
    if (m.textured == 0) {
        return alpha;
    }
    const float2 st = float2(leaf.st[0]) * share.x + float2(leaf.st[1]) * share.y + float2(leaf.st[2]) * share.z;
    return m.texture.sample(m.s, st, level(0.0)).a * alpha;
}

// Searches ask these about each triangle that may be a hole there, or is seen through:
// whether it stops the ray. (An intersector with functions like these takes far less time
// than an intersection_query that has the shader itself look.)
struct RayHoles {
    constant RayScene* scene;
};

[[intersection(triangle, raytracing::triangle_data, raytracing::instancing)]]
bool rays_hole(uint triangle [[primitive_id]], uint geometry [[geometry_id]], uint instance [[user_instance_id]],
               float2 at [[barycentric_coord]], const device void* leaf [[primitive_data]],
               ray_data RayHoles& search [[payload]]) {
    constant RayScene& s = *search.scene;
    const float alpha = (instance & kRayLeafy) != 0 ? LeafAlpha(s, *(const device RayLeaf*)leaf, at)
                                                    : RayAlpha(s, RowOf(instance, geometry), triangle, at);
    return alpha > 160.5 / 255.0;
}

// For what's mirrored: what's solid, with the leaves that nearly are (woods have dozens in
// a row, all of which would have to be looked at to lay them over each other), and the
// nearest two that are seen through before it: a lamp's glow.
struct RayGlows {
    constant RayScene* scene;
    uint count;
    uint row[2], placed[2], triangle[2];
    float2 at[2];
    float away[2];
};

[[intersection(triangle, raytracing::triangle_data, raytracing::instancing)]]
bool rays_leaf(uint triangle [[primitive_id]], uint geometry [[geometry_id]], uint instance [[user_instance_id]],
               uint placed [[instance_id]], float2 at [[barycentric_coord]], float away [[distance]],
               const device void* leaf [[primitive_data]], ray_data RayGlows& search [[payload]]) {
    constant RayScene& s = *search.scene;
    const uint row = RowOf(instance, geometry);
    const float alpha = (instance & kRayLeafy) != 0 ? LeafAlpha(s, *(const device RayLeaf*)leaf, at)
                                                    : RayAlpha(s, row, triangle, at);
    const bool through = (instance & kRayThrough) != 0;
    if (alpha > (through ? 0.5 : 160.5 / 255.0)) {
        return true;
    }
    if (through && alpha > 0.03) {
        const uint n = search.count;
        // (A triangle may be asked about twice.)
        if ((n > 0 && search.triangle[0] == triangle && search.row[0] == row) ||
            (n > 1 && search.triangle[1] == triangle && search.row[1] == row)) {
            return false;
        }
        uint to = 2;
        if (n == 0 || away < search.away[0]) {
            search.row[1] = search.row[0];
            search.placed[1] = search.placed[0];
            search.triangle[1] = search.triangle[0];
            search.at[1] = search.at[0];
            search.away[1] = search.away[0];
            to = 0;
        } else if (n == 1 || away < search.away[1]) {
            to = 1;
        }
        if (to < 2) {
            search.row[to] = row;
            search.placed[to] = placed;
            search.triangle[to] = triangle;
            search.at[to] = at;
            search.away[to] = away;
        }
        search.count = min(n + 1, 2u);
    }
    return false;
}

// With ray tracing, what the lights add to what's there: a flash close by outshines the
// painted light, up to 1.7. Past that it mostly keeps its color, and goes a little white.
static float3 Outshone(float3 there, float3 more) {
    const float3 sum = there + more;
    const float3 kept = sum * min(1.0, 1.7 / max3(sum.r, sum.g, sum.b));
    return max(min(there, 1.0), mix(kept, min(sum, 1.7), 0.4));
}

// What the scene's lights add at a place, as the picture has them (world_fragment,
// ObjectLit) but for their shadows.
static float3 RayLit(constant RayScene& s, float3 at, float3 n, bool level) {
    float3 sum = 0.0;
    for (uint l = 0; l < s.numLights; l++) {
        const float3 to = s.lights[l][0].xyz - at;
        const float radius = s.lights[l][0].w, part2 = dot(to, to) / (radius * radius);
        if (part2 >= 2.25 || part2 <= 0.0) {
            continue;
        }
        const float left = 1.0 - part2 * part2 / 5.0625;
        const float much = level ? left * left / (1.0 + 6.0 * part2) : max(1.0 - part2, 0.0);
        sum += s.lights[l][1].rgb * much * max(dot(to * rsqrt(dot(to, to)), n), 0.0);
    }
    return sum;
}

// `wide`: how wide the ray is where it meets it, for the texture's level.
static RaySurface RaySurfaceAt(constant RayScene& s, RayPlace p, float3 from, float3 dir, float wide) {
    const device RayRow& row = s.rows[p.row];
    const RayCorners c = CornersOf(row, p.triangle, p.at);
    float2 st[3];
    float3 pos[3], n = 0.0;
    float4 painted = 0.0;
    for (uint i = 0; i < 3; i++) {
        const uint v = c.v[i];
        st[i] = RayCoordinate(row, v);
        pos[i] = p.turn * float3(row.positions[v]);
        if (row.what == 0) {
            const Vertex w = ((const device Vertex*)row.vertices)[v];
            n += c.share[i] * float3(w.nrm);
            painted += c.share[i] * float4(w.color) / 255.0;
        } else if (row.what == 1) {
            const RigidVertex w = ((const device RigidVertex*)row.vertices)[v];
            n += c.share[i] * float3(char3(w.nrm));
            painted += c.share[i] * float4(w.color) / 255.0;
        } else {
            n += c.share[i] * float3(row.normals[v]);
        }
    }
    // Normals go by the inverse transpose.
    const float3 a = float3(p.turn[0][0], p.turn[1][0], p.turn[2][0]), b = float3(p.turn[0][1], p.turn[1][1], p.turn[2][1]),
                 d = float3(p.turn[0][2], p.turn[1][2], p.turn[2][2]);
    const float side = dot(a, cross(b, d)) < 0.0 ? -1.0 : 1.0;
    n = float3(dot(cross(b, d), n), dot(cross(d, a), n), dot(cross(a, b), n)) * side;
    const float length2 = dot(n, n);
    n = length2 > 0.0 ? n * rsqrt(length2) : -dir;

    float4 ras;
    float flash = 0.0;
    if (row.what == 0) {
        ras = Tinted(painted, s.tint);
    } else if ((row.flags & 1) != 0) {
        ras = painted;
    } else {
        const device Object& object = s.objects[row.object];
        ras = object.material;
        if (object.numLights != 0) {
            float4 sum = object.ambient;
            for (uint l = 0; l < object.numLights; l++) {
                sum += object.lightColor[l] * max(dot(normalize(object.lightDir[l].xyz), n), 0.0);
            }
            ras.rgb *= saturate(sum.rgb);
        }
    }
    if (s.numLights != 0 && (row.what == 0 || ((row.flags & 1) == 0 && s.objects[row.object].numLights != 0))) {
        const float3 more = RayLit(s, from + dir * p.away, n, row.what == 0);
        flash = max3(more.r, more.g, more.b);
        ras.rgb = Outshone(ras.rgb, row.what == 0 ? more : more * s.objects[row.object].material.rgb);
    }

    RaySurface o;
    const device Material& m = RayMaterialOf(s, row, c.v[0]);
    const float3 across = cross(pos[1] - pos[0], pos[2] - pos[0]);
    if (m.textured != 0) {
        const float2 size = float2(m.texture.get_width(), m.texture.get_height());
        const float2 s1 = (st[1] - st[0]) * size, s2 = (st[2] - st[0]) * size;
        const float area = length(across), texels = abs(s1.x * s2.y - s1.y * s2.x);
        const float facing = max(abs(dot(across, dir)) / max(area, 1e-9), 0.05);
        const float lod = 0.5 * log2(max(texels / max(area, 1e-9), 1e-9)) + log2(max(wide, 1e-6)) - 0.5 * log2(facing);
        const float2 at = st[0] * c.share[0] + st[1] * c.share[1] + st[2] * c.share[2];
        o.color = saturate(m.texture.sample(m.s, at, level(max(lod, 0.0))) * ras);
    } else {
        o.color = float4(ras.rgb * 0.5, ras.a);
    }
    o.normal = dot(n, dir) > 0.0 ? -n : n;
    o.flash = flash;
    return o;
}

// The fog over what's `away`: what the picture has over something that far ahead,
// by the depth it would have there (Fogged).
static float RayFog(constant RayScene& s, float away) {
    if (s.fogType < 2) {
        return 0.0;
    }
    const float depth = s.depth.x + s.depth.y / max(away, 1e-3);
    const float z = clamp(floor(depth * 16777216.0), 0.0, 16777215.0);
    const float ze = s.fog.x * 16777216.0 / (s.fog.y - floor(z / exp2(s.fog.w)));
    const float f = clamp(ze - s.fog.z, 0.0, 1.0);
    switch (s.fogType) {
    case 4: return 1.0 - exp2(-8.0 * f);
    case 5: return 1.0 - exp2(-8.0 * f * f);
    case 6: return exp2(-8.0 * (1.0 - f));
    case 7: return exp2(-8.0 * (1.0 - f) * (1.0 - f));
    default: return f;
    }
}

static float3x3 TurnOf(float4x3 m) { return float3x3(m[0], m[1], m[2]); }

static RaySearch SearchFor(bool culled) {
    RaySearch search;
    search.assume_geometry_type(raytracing::geometry_type::triangle);
    search.set_triangle_cull_mode(culled ? raytracing::triangle_cull_mode::back : raytracing::triangle_cull_mode::none);
    return search;
}

static RayPlace PlaceOf(constant RayScene& s, RaySearch::result_type met) {
    RayPlace place;
    place.row = RowOf(met.user_instance_id, met.geometry_id);
    place.triangle = met.primitive_id;
    place.at = met.triangle_barycentric_coord;
    place.away = met.distance;
    place.turn = TurnOf(s, met.instance_id);
    return place;
}

// What a ray meets first that's solid. `culled`: a wall with one side is only there
// from its front, as the picture has it. `holes`: rays_hole.
static bool TraceSolid(constant RayScene& s, RayTable holes, float3 from, float3 dir, float least, float most,
                       bool culled, thread RayPlace& place) {
    RayHoles look = {&s};
    const auto met = SearchFor(culled).intersect(raytracing::ray(from, dir, least, most), s.scene, kRaySolid, holes, look);
    if (met.type == raytracing::intersection_type::none) {
        return false;
    }
    place = PlaceOf(s, met);
    return true;
}

// How far ahead the picture begins: what's nearer than that to the camera isn't drawn,
// like the corner of a wall one stands against, so rays from there begin there too.
static float NearOf(constant RayScene& s) { return max(-s.depth.y / s.depth.x, 0.0); }

// Whether anything solid is between two places.
static bool Blocked(constant RayScene& s, RayTable holes, float3 from, float3 dir, float most, bool culled = false,
                    float least = 0.0) {
    RaySearch search = SearchFor(culled);
    search.accept_any_intersection(true);
    RayHoles look = {&s};
    return search.intersect(raytracing::ray(from, dir, least, max(most, least)), s.scene, kRaySolid, holes, look).type !=
           raytracing::intersection_type::none;
}

static float3 ToRays(constant RayScene& s, float4 eye) {
    return float3(dot(s.toRays[0], eye), dot(s.toRays[1], eye), dot(s.toRays[2], eye));
}

// Which lights reach what's seen. Worked out before the picture is drawn, for every
// second pixel each way: a ray from the camera finds what's there, and from that one
// goes to each light. (Asked while drawing, it would be for all that's hidden too,
// many times the work.) A place has two bits for each light, how much of it is seen
// in thirds, and how far ahead it is, so that a pixel can tell its own.
struct RayLight {
    float4 at;     // in the camera's eye space; and its size: what's nearer to its
                   // middle than that doesn't shade (the lamp around it, the barrel
                   // that blew up)
    float reach;   // how far it's bright enough to tell
    float pad0, pad1, pad2;
};

struct RayLights {
    float proj[8];
    float4 rect;
    uint count, big, pad1, pad2;  // (big: how many of them have soft edges)
    RayLight lights[16];
};

// 0 to 3 thirds. `face`: along the normal there, either way, or 0.
static uint LightSeen(constant RayScene& s, RayTable holes, float3 eye, float3 face, RayLight light, uint cell,
                      bool once) {
    const float3 way = light.at.xyz - eye;
    const float away = length(way), size = light.at.w;
    // Where the surface faces away a little, its smoothed normal fades the light by
    // itself, and a shadow would show the corners. Farther round it's dark, whatever the
    // normal says: some of the level's say little, and a light in a hill lit its outside.
    if (away >= light.reach || away <= size) {
        return 3;
    }
    const float turned = -dot(face, way) / away;
    if (turned >= 0.0) {
        return uint(clamp(3.5 - (turned - 0.1) * 7.5, 0.0, 3.0));  // (all to 0.17, none from 0.43)
    }
    const float3 start = eye + face * (0.015 + 0.0006 * length(eye));
    const float3 from = ToRays(s, float4(start, 1.0));
    const float3 to = ToRays(s, float4(light.at.xyz, 1.0)) - from;
    const float far = length(to);
    const float3 dir = to / far;
    if (far <= size) {
        return 3;
    }
    if (size < kSoftLight) {
        return Blocked(s, holes, from, dir, far - size) ? 0 : 3;
    }
    // A big one's edge is soft: three rays, to different parts of it. A pixel is
    // told by blocks of two by two (rays_lights_even), which always have one of each
    // `cell`: so those have twelve parts between them, and no pattern shows.
    const float3 side = normalize(abs(dir.y) < 0.9 ? cross(dir, float3(0.0, 1.0, 0.0)) : cross(dir, float3(1.0, 0.0, 0.0)));
    const float3 up = cross(side, dir);
    if (once) {  // (there are several: one each, to any part of it)
        const float a = (float(cell) + 0.5) * 1.5707963, r = size * 0.42;
        const float3 part = to + (side * cos(a) + up * sin(a)) * r;
        const float most = length(part);
        return Blocked(s, holes, from, part / most, most - size) ? 0 : 3;
    }
    uint seen = 0;
    for (uint i = 0; i < 3; i++) {
        const float part12 = float(i * 4 + ((cell + i) & 3));
        const float a = part12 * 2.3999632, r = size * 0.6 * sqrt((part12 + 0.5) / 12.0);
        const float3 part = to + (side * cos(a) + up * sin(a)) * r;
        const float most = length(part);
        seen += Blocked(s, holes, from, part / most, most - size) ? 0 : 1;
    }
    return seen;
}

kernel void rays_lights(uint2 at [[thread_position_in_grid]], constant RayScene& s [[buffer(0)]],
                        constant RayLights& u [[buffer(1)]], RayTable holes [[buffer(kRayHolesAt)]],
                        texture2d<uint, access::write> out [[texture(0)]]) {
    const float2 ndc = (float2(at) * 2.0 + 1.0 - u.rect.xy) / u.rect.zw * float2(2.0, -2.0) + float2(-1.0, 1.0);
    const float3 eye = float3((ndc.x + u.proj[2]) / u.proj[1], (ndc.y + u.proj[4]) / u.proj[3], -1.0);
    const float ahead = rsqrt(dot(eye, eye));
    const float3 to = eye * ahead, dir = ToRays(s, float4(to, 0.0)), from = ToRays(s, float4(0.0, 0.0, 0.0, 1.0));
    // No farther than any light reaches.
    float most = 0.0;
    for (uint l = 0; l < u.count; l++) {
        const float along = dot(u.lights[l].at.xyz, to), reach = u.lights[l].reach;
        const float off2 = dot(u.lights[l].at.xyz, u.lights[l].at.xyz) - along * along;
        if (off2 < reach * reach) {
            most = max(most, along + sqrt(reach * reach - off2));
        }
    }
    RayPlace place;
    const float least = NearOf(s) / ahead;
    if (most <= least || !TraceSolid(s, holes, from, dir, least, most, true, place)) {
        out.write(uint4(~0u, as_type<uint>(1e9), 0, 0), at);
        return;
    }
    const device RayRow& row = s.rows[place.row];
    const RayCorners c = CornersOf(row, place.triangle, place.at);
    const float3 p0 = float3(row.positions[c.v[0]]);
    float3 face = cross(place.turn * (float3(row.positions[c.v[1]]) - p0), place.turn * (float3(row.positions[c.v[2]]) - p0));
    // (Into eye space, by the transpose: it's only a turn. To the side it's seen from.)
    face = normalize(face.x * s.toRays[0].xyz + face.y * s.toRays[1].xyz + face.z * s.toRays[2].xyz);
    face = dot(face, to) > 0.0 ? -face : face;
    const uint cell = (at.x & 1) + (at.y & 1) * 2;
    const float3 here = to * place.away;
    uint seen = ~0u;
    for (uint l = 0; l < u.count; l++) {
        seen &= ~((3 - LightSeen(s, holes, here, face, u.lights[l], cell, u.big > 1)) << (l * 2));
    }
    out.write(uint4(seen, as_type<uint>(place.away * ahead), 0, 0), at);
}

// The same for the weapon in hand, which isn't in the scene: it's where the eye is.
kernel void rays_lights_hand(constant RayScene& s [[buffer(0)]], constant RayLights& u [[buffer(1)]],
                             device uint2& out [[buffer(2)]], RayTable holes [[buffer(kRayHolesAt)]]) {
    uint2 seen = uint2(~0u);
    for (uint l = 0; l < u.count; l++) {
        const float3 to = ToRays(s, float4(u.lights[l].at.xyz, 0.0));
        const float away = length(to), size = u.lights[l].at.w;
        if (away > size && Blocked(s, holes, ToRays(s, float4(0.0, 0.0, 0.0, 1.0)), to / away, away - size)) {
            seen[l >> 3] &= ~(15u << ((l & 7) * 4));
        }
    }
    out = seen;
}

static float Alike(float a, float b) {
    const float off = (a - b) / (0.02 + 0.02 * b), off2 = off * off;
    return 1.0 / (1.0 + off2 * off2);
}

// Evens them out: each with the next across and down, which lie on the same thing.
// So what's left has all four cells' parts of a big light in it everywhere. Four
// bits a light.
kernel void rays_lights_even(uint2 at [[thread_position_in_grid]], constant RayLights& u [[buffer(1)]],
                             texture2d<uint> places [[texture(0)]],
                             texture2d<uint, access::write> out [[texture(1)]]) {
    const uint2 last = uint2(places.get_width() - 1, places.get_height() - 1);
    uint4 seen;
    float4 share;
    const uint2 here = places.read(at).xy;
    for (uint i = 0; i < 4; i++) {
        const uint2 place = places.read(min(at + uint2(i & 1, i >> 1), last)).xy;
        seen[i] = place.x;
        share[i] = Alike(as_type<float>(place.y), as_type<float>(here.y));
    }
    share *= 5.0 / dot(share, float4(1.0));  // (three thirds are fifteen)
    uint2 even = uint2(~0u);
    for (uint l = 0; l < u.count; l++) {
        const uint much = uint(dot(float4((seen >> (l * 2)) & 3), share) + 0.5);
        even[l >> 3] &= ~((15 - min(much, 15u)) << ((l & 7) * 4));
    }
    out.write(uint4(even, here.y, 0), at);
}

// What a pixel being drawn is told of them: its four nearest places', by how near
// they are and whether they're as far ahead as it.
struct LightsSeen {
    uint4 seen[2];
    float4 share;
};

static LightsSeen SeenFrom(texture2d<uint> places, float2 pixel, float ahead) {
    // (Each stands for itself and the next, so its middle is between the two.)
    const float2 at = pixel * 0.5 - 1.0, base = floor(at), part = at - base;
    const float2 last = float2(places.get_width() - 1, places.get_height() - 1);
    const float4 near = float4((1.0 - part.x) * (1.0 - part.y), part.x * (1.0 - part.y), (1.0 - part.x) * part.y, part.x * part.y);
    LightsSeen o;
    for (uint i = 0; i < 4; i++) {
        const uint3 place = places.read(uint2(clamp(base + float2(i & 1, i >> 1), 0.0, last))).xyz;
        o.seen[0][i] = place.x;
        o.seen[1][i] = place.y;
        o.share[i] = (near[i] + 0.02) * Alike(as_type<float>(place.z), ahead);
    }
    o.share /= max(dot(o.share, float4(1.0)), 1e-12);
    return o;
}

static float LightReaches(LightsSeen from, uint light) {
    return dot(float4((from.seen[light >> 3] >> ((light & 7) * 4)) & 15) * (1.0 / 15.0), from.share);
}

// (For the check, below.) What's seen through before that, laid over `color`: the nearest four, as far as
// one that hides nearly all behind it (a leaf: woods have dozens in a row). `ahead`:
// how far ahead of the eye a step along the ray goes, for the fog; `before`: how far
// it was before the ray began. `cone`: how much wider the ray gets with each step.
static float3 OverBlended(constant RayScene& s, float3 color, float3 from, float3 dir, float least, float most,
                          float before, float ahead, float cone) {
    constexpr int kMost = 4;
    RayPlace near[kMost];
    int count = 0;
    raytracing::intersection_params params;
    params.assume_geometry_type(raytracing::geometry_type::triangle);
    params.set_triangle_cull_mode(raytracing::triangle_cull_mode::back);
    RayQuery query;
    query.reset(raytracing::ray(from, dir, least, most), s.scene, kRayBlended, params);
    while (query.next()) {
        const float away = query.get_candidate_triangle_distance();
        if (count == kMost && away >= near[kMost - 1].away) {
            continue;
        }
        const uint row = RowOf(query.get_candidate_user_instance_id(), query.get_candidate_geometry_id());
        const float alpha = RayAlpha(s, row, query.get_candidate_primitive_id(),
                                     query.get_candidate_triangle_barycentric_coord());
        if (alpha > 0.9) {
            query.commit_triangle_intersection();
            continue;
        }
        if (alpha < 0.03) {
            continue;
        }
        int at = count < kMost ? count++ : kMost - 1;
        for (; at > 0 && near[at - 1].away > away; at--) {
            near[at] = near[at - 1];
        }
        near[at].row = row;
        near[at].triangle = query.get_candidate_primitive_id();
        near[at].at = query.get_candidate_triangle_barycentric_coord();
        near[at].away = away;
        near[at].turn = TurnOf(query.get_candidate_object_to_world_transform());
    }
    float end = most;
    if (query.get_committed_intersection_type() != raytracing::intersection_type::none) {
        RayPlace last;
        last.row = RowOf(query.get_committed_user_instance_id(), query.get_committed_geometry_id());
        last.triangle = query.get_committed_primitive_id();
        last.at = query.get_committed_triangle_barycentric_coord();
        last.away = end = query.get_committed_distance();
        last.turn = TurnOf(query.get_committed_object_to_world_transform());
        const RaySurface o = RaySurfaceAt(s, last, from, dir, end * cone);
        color = mix(color, mix(o.color.rgb, s.fogColor.rgb, RayFog(s, before + end * ahead)), o.color.a);
    }
    for (int i = count - 1; i >= 0; i--) {
        if (near[i].away > end) {
            continue;
        }
        const RaySurface o = RaySurfaceAt(s, near[i], from, dir, near[i].away * cone);
        const float3 shown = mix(o.color.rgb, s.fogColor.rgb, RayFog(s, before + near[i].away * ahead));
        color = mix(color, shown, o.color.a);
    }
    return color;
}

// What the water mirrors (water_shader.cpp). It has drawn how its surface lies at every
// second pixel each way: from each that shows, one ray goes the way it mirrors. (The
// water's own shader asking would be for hidden waves too, and for every pixel.)
struct RayWater {
    float4 view[3];  // from the level's space to the eye's
    float proj[8];
    float4 rect;     // the viewport, in these pixels
};

static float3 ToEye(constant RayWater& u, float3 dir) {
    return float3(dot(u.view[0].xyz, dir), dot(u.view[1].xyz, dir), dot(u.view[2].xyz, dir));
}

// The light that comes to a place against `dir`: how much, times how much of it isn't
// the sky's, and that; and from how far. The place is `ahead` and `away` from the eye, and
// its own fog, `before`, comes over it later: so only what there's more of. `pixel`: how
// wide one is, a unit away; `spread`: how much wider the ray gets with each. `water`: a
// wall that a blast lights up is as bright as a lamp in it. (A gun would be blinding.)
// `pane`: it's flat, and mirrors sharply, as glass does. `leaves`: rays_leaf.
static float4 Comes(constant RayScene& s, RayTable leaves, float3 from, float3 dir, float least, float ahead, float away,
                    float pixel, float spread, bool water, bool pane, thread float& far) {
    const float step = ahead / max(away, 1e-6);
    const float before = RayFog(s, ahead), most = max((s.far - ahead) / max(step, 1e-3), 0.0);
    float4 sum = 0.0;  // (light, times how much)
    far = 0.0;
    if (before < 0.98 && most > 0.05) {
        RayGlows look;
        look.scene = &s;
        look.count = 0;
        const auto met = SearchFor(true).intersect(raytracing::ray(from, dir, least, most), s.scene, kRaySolid | kRayBlended,
                                                   leaves, look);
        const auto shown = [&](RayPlace p) {
            const RaySurface o = RaySurfaceAt(s, p, from, dir, (away + p.away) * pixel + p.away * spread);
            const float fog = (RayFog(s, ahead + p.away * step) - before) / (1.0 - before);
            const float3 c = mix(saturate(o.color.rgb), s.fogColor.rgb, saturate(fog));
            // (A lamp is painted no brighter than a white wall, but it is, by far, and
            // that's what's seen of it in water, or a helmet.)
            const bool glow = (s.rows[p.row].flags & 2) != 0 && o.color.a <= 0.5;
            // (In a pane, its thin outer part isn't: that would be a disc with a hard edge.)
            const float dense = pane ? smoothstep(0.05, 0.35, o.color.a) : 1.0;
            float bright = glow ? dense : smoothstep(0.8, 1.0, max3(c.r, c.g, c.b));
            bright *= water ? 1.0 : saturate(1.0 - o.flash * 4.0);
            return float4(c * c * (1.0 + kLampsOver * bright * (1.0 - saturate(fog))), o.color.a);
        };
        float end = most;
        if (met.type != raytracing::intersection_type::none) {
            far = end = met.distance;
            sum = float4(shown(PlaceOf(s, met)).rgb, 1.0);
        }
        for (uint i = look.count; i-- > 0;) {
            if (look.away[i] < end) {
                RayPlace p;
                p.row = look.row[i];
                p.triangle = look.triangle[i];
                p.at = look.at[i];
                p.away = look.away[i];
                p.turn = TurnOf(s, look.placed[i]);
                const float4 c = shown(p);
                sum = mix(sum, float4(c.rgb, 1.0), c.a);
                far = p.away;
            }
        }
    }
    return sum;
}

// Out: the light that's mirrored, by how much of it isn't the sky's, and that; whether
// the water shows there at all, and how far away what's mirrored is.
kernel void rays_water(uint2 at [[thread_position_in_grid]], constant RayScene& s [[buffer(0)]],
                       constant RayWater& u [[buffer(1)]], RayTable holes [[buffer(kRayHolesAt)]],
                       RayTable leaves [[buffer(kRayLeavesAt)]], texture2d<float> faces [[texture(0)]],
                       texture2d<float> aheads [[texture(1)]], texture2d<float, access::write> colors [[texture(2)]],
                       texture2d<float, access::write> shows [[texture(3)]]) {
    const float4 face = faces.read(at);
    if (face.w < 0.5) {
        colors.write(float4(0.0), at);
        shows.write(float4(0.0), at);
        return;
    }
    const float2 ndc = (float2(at) + 0.5 - u.rect.xy) / u.rect.zw * float2(2.0, -2.0) + float2(-1.0, 1.0);
    const float3 way = float3((ndc.x + u.proj[2]) / u.proj[1], (ndc.y + u.proj[4]) / u.proj[3], -1.0);
    const float ahead = aheads.read(at).x, step = rsqrt(dot(way, way)), away = ahead / step;
    const float3 to = way * step;
    const float3 eye = ToRays(s, float4(0.0, 0.0, 0.0, 1.0)), there = ToRays(s, float4(to, 0.0));
    if (Blocked(s, holes, eye, there, max(away * 0.998 - 0.03, 0.0), true, NearOf(s) / step)) {
        colors.write(float4(0.0), at);
        shows.write(float4(0.0), at);
        return;
    }
    const float3 toEye = -(u.view[0].xyz * to.x + u.view[1].xyz * to.y + u.view[2].xyz * to.z);
    const float3 n = float3(face.xy, sqrt(max(1.0 - dot(face.xy, face.xy), 0.0)));
    const float spread = face.z;
    const float3 dir = ToRays(s, float4(ToEye(u, WaterMirrors(toEye, n, spread)), 0.0));
    const float3 from = eye + there * away + ToRays(s, float4(ToEye(u, float3(0.0, 0.0, 1.0)), 0.0)) * 0.02;
    float far;
    const float4 sum = Comes(s, leaves, from, dir, 0.0, ahead, away, 2.0 / (u.proj[3] * u.rect.w) * step, spread, true, false, far);
    colors.write(sum, at);
    shows.write(float4(1.0, far * sum.a, 0.0, 0.0), at);
}

// What's shiny mirrors, the same way (scene_shader.cpp ShineLies). Out: the light, the
// sky's too; whether it shows there, which of the smaller copies to read, for its blur,
// and how much of the light it mirrors.
kernel void rays_shine(uint2 at [[thread_position_in_grid]], constant RayScene& s [[buffer(0)]],
                       constant RayWater& u [[buffer(1)]], constant uint& skyTint [[buffer(2)]],
                       RayTable holes [[buffer(kRayHolesAt)]], RayTable leaves [[buffer(kRayLeavesAt)]],
                       texture2d<float> ways [[texture(0)]], texture2d<float> aheads [[texture(1)]],
                       texture2d<float, access::write> colors [[texture(2)]],
                       texture2d<float, access::write> shows [[texture(3)]], texturecube<float> sky [[texture(4)]]) {
    constexpr sampler linear(filter::linear, mip_filter::linear);
    const float4 lies = ways.read(at);
    const float2 much = aheads.read(at).xy;
    const float2 ndc = (float2(at) + 0.5 - u.rect.xy) / u.rect.zw * float2(2.0, -2.0) + float2(-1.0, 1.0);
    const float3 way = float3((ndc.x + u.proj[2]) / u.proj[1], (ndc.y + u.proj[4]) / u.proj[3], -1.0);
    const float ahead = much.x, step = rsqrt(dot(way, way)), away = ahead / step;
    const float3 eye = ToRays(s, float4(0.0, 0.0, 0.0, 1.0)), there = ToRays(s, float4(way * step, 0.0));
    if (lies.w < 0.5 || Blocked(s, holes, eye, there, max(away * 0.998 - 0.02, 0.0), true, NearOf(s) / step)) {
        colors.write(float4(0.0), at);
        shows.write(float4(0.0), at);
        return;
    }
    float3 mirrored = float3(lies.xy, 1.0 - abs(lies.x) - abs(lies.y));
    const float under = saturate(-mirrored.z);
    mirrored.xy += select(float2(under), float2(-under), mirrored.xy >= 0.0);
    mirrored = normalize(mirrored);
    const float3 dir = ToRays(s, float4(mirrored, 0.0));
    const float pixel = 2.0 / (u.proj[3] * u.rect.w) * step, blur = (lies.w - 1.0) * 2.0, turns = max(lies.z, pixel),
                spread = blur * 0.5;
    float far;
    float4 sum = Comes(s, leaves, eye + there * away, dir, 0.01 + away * 0.001, ahead, away, pixel, max(spread, turns), false,
                       blur < 0.1, far);
    if (sum.a < 1.0) {
        float3 light = s.fogColor.rgb * s.fogColor.rgb * 0.8;
        if (!is_null_texture(sky)) {
            const float3 up = u.view[0].xyz * mirrored.x + u.view[1].xyz * mirrored.y + u.view[2].xyz * mirrored.z;
            light = Tinted(float4(sqrt(sky.sample(linear, up, level(1.0 + 5.0 * blur)).rgb), 1.0), skyTint).rgb;
            light *= light;
        }
        sum.rgb += light * (1.0 - sum.a);
        far = sum.a > 0.0 ? far : 1000.0;
    }
    // (How many pixels it's blurred over: on what's round, each sees much farther round.)
    // (And there a lamp is smaller than one: spread over a few, and not too bright, so it's
    // a glint and not a row of dots.)
    const float wide = max(spread * far / (away * pixel + far * turns), 1.0 + 2.0 * saturate(turns / pixel / 8.0));
    colors.write(float4(min(sum.rgb, 2.5), 1.0), at);
    shows.write(float4(1.0, clamp(log2(max(wide, 1.0)), 0.0, 6.0), much.y, 0.0), at);
}

// What's around the weapon in hand, or something small, all of which mirrors it as if from
// one place (scene_shader.cpp ShoneAround): cubes, whose ways are the world's.
struct RayAround {
    float4 place;  // in the scene's space; and how near is still a part of itself
    float4 ahead;  // how far ahead of the eye, and away
};
struct RayArounds {
    float4 turn[3];  // from the world's ways to the scene's
    RayAround all[32];
};

static float3 AroundWay(uint face, float2 p) {
    switch (face) {
    case 0: return normalize(float3(1.0, -p.y, -p.x));
    case 1: return normalize(float3(-1.0, -p.y, p.x));
    case 2: return normalize(float3(p.x, 1.0, p.y));
    case 3: return normalize(float3(p.x, -1.0, -p.y));
    case 4: return normalize(float3(p.x, -p.y, 1.0));
    default: return normalize(float3(-p.x, -p.y, -1.0));
    }
}

kernel void rays_around(uint3 at [[thread_position_in_grid]], constant RayScene& s [[buffer(0)]],
                        constant RayArounds& u [[buffer(1)]], constant uint& skyTint [[buffer(2)]],
                        RayTable leaves [[buffer(kRayLeavesAt)]],
                        texture2d_array<float, access::write> to [[texture(0)]], texturecube<float> sky [[texture(1)]]) {
    constexpr sampler linear(filter::linear, mip_filter::linear);
    const float size = float(to.get_width());
    const float3 way = AroundWay(at.z % 6, (float2(at.xy) + 0.5) / size * 2.0 - 1.0);
    const RayAround from = u.all[at.z / 6];
    const float3 dir = float3(dot(u.turn[0].xyz, way), dot(u.turn[1].xyz, way), dot(u.turn[2].xyz, way));
    float far;
    float4 sum = Comes(s, leaves, from.place.xyz, dir, from.place.w, from.ahead.x, from.ahead.y, 0.0, 2.0 / size, false, false, far);
    if (sum.a < 1.0) {
        float3 light = s.fogColor.rgb * s.fogColor.rgb * 0.8;
        if (!is_null_texture(sky)) {
            const float smaller = log2(max(float(sky.get_width()) / size, 1.0));
            light = Tinted(float4(sqrt(sky.sample(linear, way, level(smaller)).rgb), 1.0), skyTint).rgb;
            light *= light;
        }
        sum.rgb += light * (1.0 - sum.a);
    }
    to.write(float4(min(sum.rgb, 2.5), 1.0), at.xy, at.z);
}

// A smaller copy of them from the last: each texel from as far as two around it, so what's
// read between them is smooth, not squares.
kernel void rays_around_smaller(uint3 at [[thread_position_in_grid]], texturecube_array<float> from [[texture(0)]],
                                texture2d_array<float, access::write> to [[texture(1)]]) {
    constexpr sampler s(filter::linear);
    const float size = float(to.get_width());
    float4 sum = 0.0;
    for (int i = 0; i < 25; i++) {
        const float2 off = float2(i % 5 - 2, i / 5 - 2) * 0.8;
        const float weight = exp(dot(off, off) * -0.67);
        const float3 way = AroundWay(at.z % 6, (float2(at.xy) + 0.5 + off) / size * 2.0 - 1.0);
        sum += float4(from.sample(s, way, at.z / 6).rgb, 1.0) * weight;
    }
    to.write(float4(sum.rgb / sum.a, 1.0), at.xy, at.z);
}

// Which texture the camera sees at places in the picture (rays.mm LookAt), and where in it.
struct RaySeenAt {
    ulong texture;
    packed_float2 st;
};

kernel void rays_seen(uint i [[thread_position_in_grid]], constant RayScene& s [[buffer(0)]],
                      constant float* proj [[buffer(1)]], const device float2* places [[buffer(2)]],
                      device RaySeenAt* out [[buffer(3)]]) {
    const float2 ndc = places[i] * float2(2.0, -2.0) + float2(-1.0, 1.0);
    const float3 to = normalize(float3((ndc.x + proj[2]) / proj[1], (ndc.y + proj[4]) / proj[3], -1.0));
    const float3 from = ToRays(s, float4(0.0, 0.0, 0.0, 1.0)), dir = ToRays(s, float4(to, 0.0));
    raytracing::intersection_params params;
    params.assume_geometry_type(raytracing::geometry_type::triangle);
    params.set_triangle_cull_mode(raytracing::triangle_cull_mode::back);
    RayQuery query;
    query.reset(raytracing::ray(from, dir, NearOf(s) / -to.z, s.far), s.scene, kRaySolid | kRayBlended, params);
    while (query.next()) {
        const uint row = RowOf(query.get_candidate_user_instance_id(), query.get_candidate_geometry_id());
        const float alpha = RayAlpha(s, row, query.get_candidate_primitive_id(), query.get_candidate_triangle_barycentric_coord());
        if (alpha > ((s.rows[row].flags & 2) != 0 ? 0.1 : 160.5 / 255.0)) {
            query.commit_triangle_intersection();
        }
    }
    out[i].texture = 0;
    out[i].st = float2(0.0);
    if (query.get_committed_intersection_type() == raytracing::intersection_type::none) {
        return;
    }
    const device RayRow& row = s.rows[RowOf(query.get_committed_user_instance_id(), query.get_committed_geometry_id())];
    const RayCorners c = CornersOf(row, query.get_committed_primitive_id(), query.get_committed_triangle_barycentric_coord());
    const device Material& m = RayMaterialOf(s, row, c.v[0]);
    if (m.textured != 0) {
        out[i].texture = *(const device ulong*)&m;  // (its first member, as an id)
        out[i].st = RayCoordinate(row, c.v[0]) * c.share[0] + RayCoordinate(row, c.v[1]) * c.share[1] +
                    RayCoordinate(row, c.v[2]) * c.share[2];
    }
}

// A character's vertices as its bones have them, in its own space.
struct RaySkinJob {
    const device SkinVertex* vertices;
    const device BlendedVertex* blended;  // instead of them, or null
    const device Transform* bones;
    device packed_float3* positions;
    device packed_float3* normals;
    uint count, pad;
};

kernel void rays_skin(uint i [[thread_position_in_grid]], constant RaySkinJob& job [[buffer(0)]]) {
    const SkinVertex v = job.vertices[i];
    float3 p = float3(short3(v.pos)), n = float3(short3(v.nrm));
    if (job.blended != nullptr) {
        const BlendedVertex b = job.blended[i];
        p = float3(short3(b.pos));
        n = float3(short3(b.nrm));
    }
    p /= 16384.0;
    n /= 16384.0;
    const Transform m = job.bones[v.bone];
    const float3 a = m.rows[0].xyz, b = m.rows[1].xyz, c = m.rows[2].xyz;
    job.positions[i] = float3(dot(a, p) + m.rows[0].w, dot(b, p) + m.rows[1].w, dot(c, p) + m.rows[2].w);
    const float3 bc = cross(b, c);
    const float det = dot(a, bc);
    job.normals[i] = float3(dot(bc, n), dot(cross(c, a), n), dot(cross(a, b), n)) * (det != 0.0 ? 1.0 / det : 0.0);
}

// The picture by rays from the camera (rays.h).
struct RayCheckUniforms {
    float proj[8];
    float4 rect;
    uint differences, pad0, pad1, pad2;
};

struct RaySeen {
    bool any;
    float ahead;
    float3 color;
};

static float3 RayFromPixel(uint2 at, constant RayCheckUniforms& u) {
    const float2 ndc = (float2(at) + 0.5 - u.rect.xy) / u.rect.zw * float2(2.0, -2.0) + float2(-1.0, 1.0);
    return float3((ndc.x + u.proj[2]) / u.proj[1], (ndc.y + u.proj[4]) / u.proj[3], -1.0);
}

static RaySeen SeenByRay(uint2 at, constant RayScene& s, RayTable holes, constant RayCheckUniforms& u) {
    const float3 eye = RayFromPixel(at, u);
    const float ahead = rsqrt(dot(eye, eye));
    const float3 to = eye * ahead;
    const float3 dir = float3(dot(s.toRays[0].xyz, to), dot(s.toRays[1].xyz, to), dot(s.toRays[2].xyz, to));
    const float3 from = float3(s.toRays[0].w, s.toRays[1].w, s.toRays[2].w);
    const float cone = 2.0 / (u.proj[3] * u.rect.w) * ahead;
    RaySeen o;
    RayPlace place;
    o.any = TraceSolid(s, holes, from, dir, 0.02, s.far / ahead, true, place);
    o.ahead = o.any ? place.away * ahead : 1e9;
    o.color = float3(0.0, 0.0, 0.2);
    if (o.any) {
        const RaySurface surface = RaySurfaceAt(s, place, from, dir, place.away * cone);
        o.color = mix(surface.color.rgb, s.fogColor.rgb, RayFog(s, o.ahead));
    }
    // (What lies on a wall is as far as the wall.)
    o.color = OverBlended(s, o.color, from, dir, 0.02, o.any ? place.away * 1.0002 + 0.002 : s.far / ahead, 0.0, ahead, cone);
    return o;
}

static float PictureAhead(float depth, constant RayCheckUniforms& u) {
    return -u.proj[6] / (1.0 - depth - u.proj[5]);
}

// How the two compare at a pixel: 0 it's not for comparing (the sky, the weapon in
// hand), 1 the same, 2 the rays meet something nearer, 3 farther or nothing, 4 the
// same place in another color.
static uint RayAgrees(RaySeen seen, float depth, float3 picture, constant RayCheckUniforms& u) {
    if (depth < 1.0 / 1024.0) {
        return 0;
    }
    if (depth >= 1.0) {
        return seen.any ? 2 : 0;
    }
    const float ahead = PictureAhead(depth, u);
    const float off = seen.ahead - ahead;
    if (abs(off) > 0.01 + ahead * 0.01) {
        return off < 0.0 ? 2 : 3;
    }
    const float3 d = abs(saturate(seen.color) - picture);
    return max(d.r, max(d.g, d.b)) > 24.0 / 255.0 ? 4 : 1;
}

fragment float4 rays_show(CoverOut in [[stage_in]], constant RayScene& s [[buffer(0)]],
                          constant RayCheckUniforms& u [[buffer(1)]], RayTable holes [[buffer(kRayHolesAt)]],
                          texture2d<float> picture [[texture(0)]],
                          depth2d<float> depth [[texture(1)]]) {
    const uint2 at = uint2(in.pos.xy);
    const RaySeen seen = SeenByRay(at, s, holes, u);
    if (u.differences == 0) {
        return float4(saturate(seen.color), 1.0);
    }
    const float3 there = saturate(picture.read(at).rgb);
    const float gray = dot(there, float3(0.3, 0.6, 0.1)) * 0.5;
    switch (RayAgrees(seen, depth.read(at), there, u)) {
    case 2: return float4(1.0, gray, gray, 1.0);
    case 3: return float4(gray, gray, 1.0, 1.0);
    case 4: return float4(0.9, 0.9, gray, 1.0);
    default: return float4(float3(gray), 1.0);
    }
}

kernel void rays_check(uint2 at [[thread_position_in_grid]], constant RayScene& s [[buffer(0)]],
                       constant RayCheckUniforms& u [[buffer(1)]], device atomic_uint* counts [[buffer(2)]],
                       RayTable holes [[buffer(kRayHolesAt)]],
                       texture2d<float> picture [[texture(0)]], depth2d<float> depth [[texture(1)]]) {
    const RaySeen seen = SeenByRay(at, s, holes, u);
    const uint how = RayAgrees(seen, depth.read(at), saturate(picture.read(at).rgb), u);
    atomic_fetch_add_explicit(&counts[how], 1, memory_order_relaxed);
}
)msl";

}  // namespace frontline::render
