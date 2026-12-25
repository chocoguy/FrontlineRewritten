// Rays (platform/src/render/rays.h): the shaders' answers against triangles gone
// through one by one, and a character's vertices as the GPU poses them.

#import <Metal/Metal.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "render/geometry.h"
#include "render/hdr.h"
#include "render/rays.h"
#include "render/scene_shader.h"
#include "scenetest.h"

using namespace frontline::render;

namespace {

const char kTestSource[] = R"msl(
struct TestAnswer {
    uint any, row;
    float away, nx, ny, nz;
};
kernel void test_lights(uint2 at [[thread_position_in_grid]], texture2d<uint> places [[texture(0)]],
                        constant RayLights& u [[buffer(1)]], device float* out [[buffer(3)]]) {
    // As a pixel in the middle of a place is told, for the first light.
    const float ahead = as_type<float>(places.read(at).z);
    out[at.y * places.get_width() + at.x] = LightReaches(SeenFrom(places, float2(at) * 2.0 + 1.0, ahead), 0);
}
kernel void test_trace(uint i [[thread_position_in_grid]], constant RayScene& s [[buffer(0)]],
                       const device float4* rays [[buffer(1)]], device TestAnswer* out [[buffer(2)]],
                       RayTable holes [[buffer(kRayHolesAt)]]) {
    RayPlace place;
    TestAnswer o = {};
    const float3 dir = rays[i * 2 + 1].xyz;
    if (TraceSolid(s, holes, rays[i * 2].xyz, dir, 0.0, 1000.0, rays[i * 2].w != 0.0, place)) {
        const RaySurface at = RaySurfaceAt(s, place, rays[i * 2].xyz, dir, 0.01);
        o.any = 1;
        o.row = place.row;
        o.away = place.away;
        o.nx = at.normal.x, o.ny = at.normal.y, o.nz = at.normal.z;
    }
    out[i] = o;
}
)msl";

struct Answer {
    uint32_t any, row;
    float away, n[3];
};

float Random(float from, float to) { return from + (to - from) * ((float)std::rand() / (float)RAND_MAX); }

void Cross(const float a[3], const float b[3], float out[3]) {
    for (int i = 0; i < 3; i++) {
        out[i] = a[(i + 1) % 3] * b[(i + 2) % 3] - a[(i + 2) % 3] * b[(i + 1) % 3];
    }
}
float Dot(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

void Placed(const float m[3][4], const float p[3], float out[3]) {
    for (int r = 0; r < 3; r++) {
        out[r] = m[r][0] * p[0] + m[r][1] * p[1] + m[r][2] * p[2] + m[r][3];
    }
}

// Any affine place: turned, stretched and, for half of them, mirrored.
void RandomPlace(float m[3][4]) {
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) {
            m[r][c] = Random(-1.0f, 1.0f) + (r == c ? (std::rand() % 2 != 0 ? 1.5f : -1.5f) : 0.0f);
        }
        m[r][3] = Random(-6.0f, 6.0f);
    }
}

void TestTracing(id<MTLDevice> device, id<MTLCommandQueue> queue, id<MTLLibrary> library) {
    constexpr uint32_t kTriangles = 300, kRays = 20000;
    std::srand(7);
    std::vector<float> positions;
    std::vector<RigidVertex> vertices(kTriangles * 3);
    std::vector<uint32_t> indices;
    std::vector<float> places(kTriangles * 12), corners;  // (corners: placed)
    std::vector<uint8_t> kinds(kTriangles);
    uint32_t mirrored = 0;
    for (uint32_t t = 0; t < kTriangles; t++) {
        auto place = reinterpret_cast<float(*)[4]>(&places[t * 12]);
        RandomPlace(place);
        kinds[t] = (uint8_t)((std::rand() % 2 != 0 ? kRayCull : 0) | (std::rand() % 3 == 0 ? kRayHoles : 0));
        float p[3][3], n[3], a[3], b[3];
        for (int v = 0; v < 3; v++) {
            float at[3];
            for (float& x : p[v]) {
                x = Random(-2.0f, 2.0f);
                positions.push_back(x);
            }
            Placed(place, p[v], at);
            corners.insert(corners.end(), at, at + 3);
            indices.push_back((uint32_t)v);
        }
        for (int c = 0; c < 3; c++) {
            a[c] = p[1][c] - p[0][c], b[c] = p[2][c] - p[0][c];
        }
        Cross(a, b, n);
        const float length = std::sqrt(Dot(n, n));
        for (uint32_t v = 0; v < 3; v++) {
            for (int c = 0; c < 3; c++) {
                vertices[t * 3 + v].nrm[c] = (int8_t)std::lround(n[c] / length * 64.0f);
            }
        }
        float rows[3][3];
        for (int r = 0; r < 3; r++) {
            std::memcpy(rows[r], place[r], 12);
        }
        float bc[3];
        Cross(rows[1], rows[2], bc);
        mirrored += Dot(rows[0], bc) < 0.0f ? 1 : 0;
    }
    auto buffer = [&](const void* data, size_t size) {
        return [device newBufferWithBytes:data length:size options:MTLResourceStorageModeShared];
    };
    id<MTLBuffer> posBuffer = buffer(positions.data(), positions.size() * 4);
    id<MTLBuffer> vertexBuffer = buffer(vertices.data(), vertices.size() * sizeof(RigidVertex));
    id<MTLBuffer> indexBuffer = buffer(indices.data(), indices.size() * 4);
    SceneObject object = {};
    object.material[0] = object.material[1] = object.material[2] = object.material[3] = 1.0f;
    const SceneMaterial plain = {};
    id<MTLBuffer> objects = buffer(&object, sizeof(object)), materials = buffer(&plain, sizeof(plain));

    NSMutableArray<id<MTLAccelerationStructure>>* made = [NSMutableArray array];
    std::vector<MTLIndirectAccelerationStructureInstanceDescriptor> instances;
    std::vector<RayRow> rows;
    id<MTLCommandBuffer> commands = [queue commandBuffer];
    id<MTLAccelerationStructureCommandEncoder> builds = [commands accelerationStructureCommandEncoder];
    for (uint32_t t = 0; t < kTriangles; t++) {
        MTLAccelerationStructureTriangleGeometryDescriptor* g = [MTLAccelerationStructureTriangleGeometryDescriptor descriptor];
        g.vertexBuffer = posBuffer;
        g.vertexBufferOffset = t * 36;
        g.vertexFormat = MTLAttributeFormatFloat3;
        g.vertexStride = 12;
        g.indexBuffer = indexBuffer;
        g.indexBufferOffset = t * 12;
        g.indexType = MTLIndexTypeUInt32;
        g.triangleCount = 1;
        MTLPrimitiveAccelerationStructureDescriptor* d = [MTLPrimitiveAccelerationStructureDescriptor descriptor];
        d.geometryDescriptors = @[ g ];
        const MTLAccelerationStructureSizes sizes = [device accelerationStructureSizesWithDescriptor:d];
        id<MTLAccelerationStructure> s = [device newAccelerationStructureWithSize:sizes.accelerationStructureSize];
        id<MTLBuffer> scratch = [device newBufferWithLength:std::max<NSUInteger>(sizes.buildScratchBufferSize, 16)
                                                    options:MTLResourceStorageModePrivate];
        [builds buildAccelerationStructure:s descriptor:d scratchBuffer:scratch scratchBufferOffset:0];
        [made addObject:s];
        instances.push_back(RayInstance(s.gpuResourceID, kinds[t], reinterpret_cast<const float(*)[4]>(&places[t * 12]), t));
        RayRow row = {};
        row.positions = posBuffer.gpuAddress + t * 36;
        row.vertices = vertexBuffer.gpuAddress + t * 3 * sizeof(RigidVertex);
        row.indices = indexBuffer.gpuAddress + t * 12;
        row.what = kRayOfProp;
        rows.push_back(row);
    }
    [builds endEncoding];
    [commands commit];
    [commands waitUntilCompleted];

    MTLInstanceAccelerationStructureDescriptor* all = [MTLInstanceAccelerationStructureDescriptor descriptor];
    all.instanceDescriptorType = MTLAccelerationStructureInstanceDescriptorTypeIndirect;
    all.instanceDescriptorStride = sizeof(instances[0]);
    all.instanceCount = kTriangles;
    id<MTLBuffer> placed = buffer(instances.data(), instances.size() * sizeof(instances[0]));
    all.instanceDescriptorBuffer = placed;
    const MTLAccelerationStructureSizes sizes = [device accelerationStructureSizesWithDescriptor:all];
    id<MTLAccelerationStructure> scene = [device newAccelerationStructureWithSize:sizes.accelerationStructureSize];
    id<MTLBuffer> rowBuffer = buffer(rows.data(), rows.size() * sizeof(RayRow));
    RaySceneUniforms u = {};
    u.scene = scene.gpuResourceID._impl;
    u.rows = rowBuffer.gpuAddress;
    u.placed = placed.gpuAddress;
    u.objects = objects.gpuAddress;
    u.materials = u.levelMaterials = materials.gpuAddress;
    std::vector<float> rays;
    for (uint32_t i = 0; i < kRays; i++) {
        float d[3] = {Random(-1, 1), Random(-1, 1), Random(-1, 1)};
        const float length = std::sqrt(Dot(d, d)) + 1e-9f;
        rays.insert(rays.end(), {Random(-9, 9), Random(-9, 9), Random(-9, 9), i % 2 != 0 ? 1.0f : 0.0f, d[0] / length,
                                 d[1] / length, d[2] / length, 0.0f});
    }
    id<MTLBuffer> rayBuffer = buffer(rays.data(), rays.size() * 4);
    id<MTLBuffer> answers = [device newBufferWithLength:kRays * sizeof(Answer) options:MTLResourceStorageModeShared];
    NSError* error = nil;
    const RayPipeline pipeline = MakeRayPipeline(device, library, @"test_trace", &error);
    EXPECT(pipeline.state != nil, "%s", error.localizedDescription.UTF8String);
    if (pipeline.state == nil) {
        return;
    }
    commands = [queue commandBuffer];
    builds = [commands accelerationStructureCommandEncoder];
    for (id<MTLAccelerationStructure> s in made) {
        [builds useResource:s usage:MTLResourceUsageRead];
    }
    [builds buildAccelerationStructure:scene
                            descriptor:all
                         scratchBuffer:[device newBufferWithLength:sizes.buildScratchBufferSize options:MTLResourceStorageModePrivate]
                   scratchBufferOffset:0];
    [builds endEncoding];
    id<MTLComputeCommandEncoder> e = [commands computeCommandEncoder];
    pipeline.Set(e);
    [e setBytes:&u length:sizeof(u) atIndex:0];
    [e setBuffer:rayBuffer offset:0 atIndex:1];
    [e setBuffer:answers offset:0 atIndex:2];
    for (id<MTLAccelerationStructure> s in made) {
        [e useResource:s usage:MTLResourceUsageRead];
    }
    const id<MTLResource> used[] = {scene, rowBuffer, objects, materials, posBuffer, vertexBuffer, indexBuffer, placed};
    [e useResources:used count:8 usage:MTLResourceUsageRead];
    [e dispatchThreads:MTLSizeMake(kRays, 1, 1) threadsPerThreadgroup:MTLSizeMake(32, 1, 1)];
    [e endEncoding];
    [commands commit];
    [commands waitUntilCompleted];
    EXPECT(commands.error == nil, "%s", commands.error.localizedDescription.UTF8String);

    // The same, one triangle after another. (Those a ray only grazes may go either way.)
    const Answer* got = static_cast<const Answer*>(answers.contents);
    uint32_t hits = 0, close = 0, wrong = 0, culled = 0;
    float worst = 0.0f, worstNormal = 0.0f;
    for (uint32_t i = 0; i < kRays; i++) {
        const float *from = &rays[i * 8], *dir = from + 4;
        const bool culls = from[3] != 0.0f;
        float best = 1000.0f, bestN[3] = {};
        uint32_t row = 0;
        bool any = false, grazes = false, hid = false;
        for (uint32_t t = 0; t < kTriangles; t++) {
            const float* c = &corners[t * 9];
            float a[3], b[3], n[3], to[3], q[3];
            for (int k = 0; k < 3; k++) {
                a[k] = c[3 + k] - c[k], b[k] = c[6 + k] - c[k], to[k] = from[k] - c[k];
            }
            Cross(a, b, n);
            const float det = -Dot(dir, n);
            Cross(to, dir, q);
            const float away = Dot(to, n) / det, s = Dot(b, q) / det, r = -Dot(a, q) / det;
            const float least = std::min(std::min(s, r), 1.0f - s - r);
            if (std::fabs(det) < 1e-4f || away <= 0.0f || least < -1e-3f || away > best + 1e-3f) {
                continue;
            }
            // Its front is the side its corners go round anticlockwise from, as
            // the picture has it.
            const bool front = Dot(n, dir) < 0.0f;
            if (culls && (kinds[t] & kRayCull) != 0 && !front) {
                hid = true;
                continue;
            }
            grazes = grazes || least < 1e-3f || std::fabs(away - best) < 1e-3f;
            if (least >= 0.0f && away < best) {
                best = away, row = t, any = true;
                const float length = std::sqrt(Dot(n, n)) * (front ? 1.0f : -1.0f);
                for (int k = 0; k < 3; k++) {
                    bestN[k] = n[k] / length;
                }
            }
        }
        if (grazes) {
            close++;
            continue;
        }
        hits += any ? 1 : 0;
        culled += hid ? 1 : 0;
        if ((got[i].any != 0) != any || (any && got[i].row != row)) {
            wrong++;
            continue;
        }
        if (any) {
            worst = std::max(worst, std::fabs(got[i].away - best));
            worstNormal = std::max(worstNormal, 1.0f - Dot(got[i].n, bestN));
        }
    }
    std::printf("  rays: %u triangles, %u mirrored; %u rays, %u hits, %u past a side that doesn't show, %u too close to call; "
                "off by %.5f at most\n",
                kTriangles, mirrored, kRays, hits, culled, close, worst);
    EXPECT(hits > kRays / 20 && culled > 100 && mirrored > kTriangles / 4, "too few to tell");
    EXPECT(close < kRays / 10, "%u of %u too close to call", close, kRays);
    EXPECT(wrong == 0, "%u rays meet something else", wrong);
    EXPECT(worst < 0.002f, "a place %.5f off", worst);
    EXPECT(worstNormal < 0.01f, "a normal off by a cosine of %.4f", 1.0f - worstNormal);

    // Which places a small light reaches, seen from the middle, against the same.
    constexpr uint32_t kSide = 160;
    RayLightsUniforms lights = {};
    lights.proj[1] = lights.proj[3] = 0.6f;  // (a wide view)
    lights.rect[2] = lights.rect[3] = kSide * 2;
    lights.count = 2;
    const float at[4] = {1.5f, 1.0f, -0.5f, 0.1f}, other[4] = {-3.0f, 0.0f, -4.0f, 0.1f};
    std::memcpy(lights.lights[0].at, at, sizeof(at));
    std::memcpy(lights.lights[1].at, other, sizeof(other));
    lights.lights[0].reach = 40.0f;  // (more than there is)
    lights.lights[1].reach = 40.0f;
    for (int i = 0; i < 3; i++) {
        u.toRays[i][i] = 1.0f;
    }
    MTLTextureDescriptor* desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRG32Uint
                                                                                    width:kSide
                                                                                   height:kSide
                                                                                mipmapped:NO];
    desc.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
    desc.storageMode = MTLStorageModeShared;
    id<MTLTexture> asked = [device newTextureWithDescriptor:desc];
    desc.pixelFormat = MTLPixelFormatRGBA32Uint;
    id<MTLTexture> even = [device newTextureWithDescriptor:desc];
    id<MTLBuffer> hand = [device newBufferWithLength:8 options:MTLResourceStorageModeShared];
    id<MTLBuffer> told = [device newBufferWithLength:kSide * kSide * 4 options:MTLResourceStorageModeShared];
    commands = [queue commandBuffer];
    e = [commands computeCommandEncoder];
    [e setBytes:&u length:sizeof(u) atIndex:0];
    [e setBytes:&lights length:sizeof(lights) atIndex:1];
    [e setBuffer:hand offset:0 atIndex:2];
    [e setBuffer:told offset:0 atIndex:3];
    for (id<MTLAccelerationStructure> s in made) {
        [e useResource:s usage:MTLResourceUsageRead];
    }
    [e useResources:used count:8 usage:MTLResourceUsageRead];
    for (NSString* name in @[ @"rays_lights", @"rays_lights_hand", @"rays_lights_even", @"test_lights" ]) {
        const RayPipeline kernel = MakeRayPipeline(device, library, name, &error);
        EXPECT(kernel.state != nil, "%s: %s", name.UTF8String, error.localizedDescription.UTF8String);
        if (kernel.state == nil) {
            return;
        }
        const bool once = [name hasSuffix:@"hand"];
        kernel.Set(e);
        [e setTexture:[name isEqual:@"test_lights"] ? even : asked atIndex:0];
        [e setTexture:even atIndex:1];
        [e dispatchThreads:once ? MTLSizeMake(1, 1, 1) : MTLSizeMake(kSide, kSide, 1) threadsPerThreadgroup:MTLSizeMake(once ? 1 : 8, once ? 1 : 8, 1)];
    }
    [e endEncoding];
    [commands commit];
    [commands waitUntilCompleted];
    EXPECT(commands.error == nil, "%s", commands.error.localizedDescription.UTF8String);
    std::vector<uint32_t> bits(kSide * kSide * 2);
    [asked getBytes:bits.data() bytesPerRow:kSide * 8 fromRegion:MTLRegionMake2D(0, 0, kSide, kSide) mipmapLevel:0];
    // The nearest triangle on a line before `most`, and whether one that's only
    // grazed might be nearer.
    auto meets = [&](const float* from, const float* dir, float most, bool culls, uint32_t* row, bool* close) {
        float best = most, grazed = most;
        *row = ~0u;
        for (uint32_t t = 0; t < kTriangles; t++) {
            const float* c = &corners[t * 9];
            float a[3], b[3], n[3], to[3], q[3];
            for (int k = 0; k < 3; k++) {
                a[k] = c[3 + k] - c[k], b[k] = c[6 + k] - c[k], to[k] = from[k] - c[k];
            }
            Cross(a, b, n);
            const float det = -Dot(dir, n);
            Cross(to, dir, q);
            const float away = Dot(to, n) / det, s = Dot(b, q) / det, r = -Dot(a, q) / det;
            const float least = std::min(std::min(s, r), 1.0f - s - r);
            if (std::fabs(det) < 1e-4f || away < -0.02f || least < -0.005f || away > most + 0.02f ||
                (culls && (kinds[t] & kRayCull) != 0 && Dot(n, dir) >= 0.0f)) {
                continue;
            }
            if (least < 0.005f || std::fabs(away) < 0.02f || std::fabs(away - most) < 0.02f) {
                grazed = std::min(grazed, away);
            } else if (away < best) {
                best = away, *row = t;
            }
        }
        *close = grazed < most && grazed < (culls ? best + 0.02f : best) && (culls || *row == ~0u);
        return best;
    };
    uint32_t compared = 0, dark = 0, off = 0, offEven = 0, inside = 0;
    std::vector<int> expected(kSide * kSide, -1);
    for (uint32_t y = 0; y < kSide; y++) {
        for (uint32_t x = 0; x < kSide; x++) {
            float dir[3] = {((float)x + 0.5f) / (kSide * 0.5f) - 1.0f, 1.0f - ((float)y + 0.5f) / (kSide * 0.5f), -1.0f};
            dir[0] /= 0.6f, dir[1] /= 0.6f;
            const float length = std::sqrt(Dot(dir, dir)), none[3] = {0, 0, 0};
            for (float& d : dir) {
                d /= length;
            }
            uint32_t row, by;
            bool close, close2;
            const float away = meets(none, dir, 100.0f, true, &row, &close);
            if (row == ~0u || close) {
                continue;
            }
            const float* c = &corners[row * 9];
            float a[3], b[3], n[3], way[3], from[3];
            for (int k = 0; k < 3; k++) {
                a[k] = c[3 + k] - c[k], b[k] = c[6 + k] - c[k];
            }
            Cross(a, b, n);
            const float flat = std::sqrt(Dot(n, n)) * (Dot(n, dir) > 0.0f ? -1.0f : 1.0f);
            for (int k = 0; k < 3; k++) {
                n[k] /= flat;
                from[k] = dir[k] * away + n[k] * (0.015f + 0.0006f * away);
                way[k] = at[k] - from[k];
            }
            const float far = std::sqrt(Dot(way, way));
            for (float& w : way) {
                w /= far;
            }
            bool reaches = true;
            if (Dot(n, way) < 0.03f) {
                // (It fades as it turns away.)
                if (Dot(n, way) > -0.03f || (Dot(n, way) < -0.14f && Dot(n, way) > -0.46f)) {
                    continue;
                }
                reaches = Dot(n, way) > -0.3f;
            } else if (far > at[3]) {
                meets(from, way, far - at[3], false, &by, &close2);
                reaches = by == ~0u;
                if (close2) {
                    continue;
                }
            }
            compared++;
            dark += reaches ? 0 : 1;
            const uint32_t i = y * kSide + x;
            expected[i] = reaches ? 1 : 0;
            off += (bits[i * 2] & 3) == (reaches ? 3u : 0u) ? 0 : 1;
        }
    }
    // Where all around agree, so must what a pixel is told.
    const float* tells = static_cast<const float*>(told.contents);
    for (uint32_t y = 2; y + 2 < kSide; y++) {
        for (uint32_t x = 2; x + 2 < kSide; x++) {
            const int want = expected[y * kSide + x];
            bool all = want >= 0;
            for (uint32_t k = 0; k < 25 && all; k++) {
                all = expected[(y + k / 5 - 2) * kSide + x + k % 5 - 2] == want;
            }
            if (all) {
                inside++;
                offEven += std::fabs(tells[y * kSide + x] - (float)want) > 0.01f ? 1 : 0;
            }
        }
    }
    std::printf("  lights: %u places compared, %u in shadow, %u off; %u told, %u off\n", compared, dark, off, inside, offEven);
    EXPECT(dark > 800 && compared - dark > 500 && inside > 1000, "too few to tell");
    EXPECT(off == 0, "%u places are lit wrongly", off);
    EXPECT(offEven == 0, "%u pixels are told wrongly", offEven);

    // What water under most of them mirrors, waves and all, against the same.
    u.far = 1000.0f;
    constexpr float kDown = 2.0f;
    const float eye[3] = {0.0f, -6.0f, 12.0f};
    for (int i = 0; i < 3; i++) {
        u.toRays[i][3] = eye[i];
    }
    RayWaterUniforms water = {};
    water.view[0][0] = water.view[1][2] = 1.0f, water.view[2][1] = -1.0f;  // (z is up in the level)
    water.proj[1] = water.proj[3] = 0.6f;
    water.rect[2] = water.rect[3] = kSide;
    std::vector<float> faces(kSide * kSide * 4), aheads(kSide * kSide);
    for (uint32_t i = 0; i < kSide * kSide; i++) {
        const float down = (((float)(i / kSide) + 0.5f) / (kSide * 0.5f) - 1.0f) / 0.6f;
        if (down > 0.05f) {
            aheads[i] = kDown / down;
            faces[i * 4] = Random(-0.1f, 0.1f), faces[i * 4 + 1] = Random(-0.1f, 0.1f), faces[i * 4 + 3] = 1.0f;
        }
    }
    const MTLRegion whole = MTLRegionMake2D(0, 0, kSide, kSide);
    desc.pixelFormat = MTLPixelFormatRGBA32Float;
    id<MTLTexture> lies = [device newTextureWithDescriptor:desc], colors = [device newTextureWithDescriptor:desc];
    [lies replaceRegion:whole mipmapLevel:0 withBytes:faces.data() bytesPerRow:kSide * 16];
    desc.pixelFormat = MTLPixelFormatR32Float;
    id<MTLTexture> ahead = [device newTextureWithDescriptor:desc];
    [ahead replaceRegion:whole mipmapLevel:0 withBytes:aheads.data() bytesPerRow:kSide * 4];
    desc.pixelFormat = MTLPixelFormatRG32Float;
    id<MTLTexture> shows = [device newTextureWithDescriptor:desc];
    const RayPipeline mirror = MakeRayPipeline(device, library, @"rays_water", &error);
    EXPECT(mirror.state != nil, "%s", error.localizedDescription.UTF8String);
    if (mirror.state == nil) {
        return;
    }
    commands = [queue commandBuffer];
    e = [commands computeCommandEncoder];
    mirror.Set(e);
    [e setBytes:&u length:sizeof(u) atIndex:0];
    [e setBytes:&water length:sizeof(water) atIndex:1];
    for (id<MTLAccelerationStructure> each in made) {
        [e useResource:each usage:MTLResourceUsageRead];
    }
    [e useResources:used count:8 usage:MTLResourceUsageRead];
    [e setTexture:lies atIndex:0];
    [e setTexture:ahead atIndex:1];
    [e setTexture:colors atIndex:2];
    [e setTexture:shows atIndex:3];
    [e dispatchThreads:MTLSizeMake(kSide, kSide, 1) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)];
    [e endEncoding];
    [commands commit];
    [commands waitUntilCompleted];
    EXPECT(commands.error == nil, "%s", commands.error.localizedDescription.UTF8String);
    std::vector<float> seen(kSide * kSide * 2);
    [shows getBytes:seen.data() bytesPerRow:kSide * 8 fromRegion:whole mipmapLevel:0];
    uint32_t hidden = 0, sky = 0, met = 0, astray = 0;
    for (uint32_t i = 0; i < kSide * kSide; i++) {
        if (faces[i * 4 + 3] == 0.0f) {
            astray += seen[i * 2] != 0.0f ? 1 : 0;
            continue;
        }
        float dir[3] = {(((float)(i % kSide) + 0.5f) / (kSide * 0.5f) - 1.0f) / 0.6f, -kDown / aheads[i], -1.0f};
        const float length = std::sqrt(Dot(dir, dir)), away = aheads[i] * length;
        for (float& d : dir) {
            d /= length;
        }
        uint32_t row;
        bool close, close2;
        const float before = away * 0.998f - 0.03f;
        const bool under = (meets(eye, dir, before, true, &row, &close), row != ~0u);
        const float x = faces[i * 4], y = faces[i * 4 + 1], n[3] = {x, std::sqrt(1.0f - x * x - y * y), -y};
        const float in = 2.0f * Dot(dir, n);
        float back[3], from[3];
        for (int k = 0; k < 3; k++) {
            back[k] = dir[k] - in * n[k];
            from[k] = eye[k] + dir[k] * away;
        }
        from[1] += 0.02f;
        if (close || back[1] < 0.03f) {
            continue;
        }
        if (under) {
            hidden++;
            astray += seen[i * 2] != 0.0f ? 1 : 0;
            continue;
        }
        const float far = meets(from, back, 900.0f, true, &row, &close2);
        if (close2) {
            continue;
        }
        (row == ~0u ? sky : met)++;
        astray += seen[i * 2] != 1.0f || std::fabs(seen[i * 2 + 1] - (row == ~0u ? 0.0f : far)) > 0.01f + far * 0.002f * (row != ~0u) ? 1 : 0;
    }
    std::printf("  water: %u places hidden, %u mirror the sky, %u something; %u wrong\n", hidden, sky, met, astray);
    EXPECT(hidden > 100 && sky > 300 && met > 300, "too few to tell");
    EXPECT(astray == 0, "%u places mirror wrongly", astray);
}

void TestSkin(id<MTLDevice> device, id<MTLCommandQueue> queue, id<MTLLibrary> library) {
    constexpr uint32_t kVertices = 500, kBones = 20;
    std::vector<SkinVertex> vertices(kVertices);
    std::vector<BlendedVertex> blended(kVertices);
    std::vector<float> bones(kBones * 12);
    for (uint32_t b = 0; b < kBones; b++) {
        RandomPlace(reinterpret_cast<float(*)[4]>(&bones[b * 12]));
    }
    for (uint32_t i = 0; i < kVertices; i++) {
        for (int c = 0; c < 3; c++) {
            vertices[i].pos[c] = (int16_t)(std::rand() % 60000 - 30000);
            vertices[i].nrm[c] = (int16_t)(std::rand() % 32000 - 16000);
            blended[i].pos[c] = (int16_t)(std::rand() % 60000 - 30000);
        }
        vertices[i].bone = (uint8_t)(std::rand() % kBones);
    }
    NSError* error = nil;
    id<MTLComputePipelineState> pipeline =
        [device newComputePipelineStateWithFunction:[library newFunctionWithName:@"rays_skin"] error:&error];
    EXPECT(pipeline != nil, "%s", error.localizedDescription.UTF8String);
    if (pipeline == nil) {
        return;
    }
    id<MTLBuffer> in = [device newBufferWithBytes:vertices.data() length:kVertices * sizeof(SkinVertex) options:0];
    id<MTLBuffer> face = [device newBufferWithBytes:blended.data() length:kVertices * sizeof(BlendedVertex) options:0];
    id<MTLBuffer> boneBuffer = [device newBufferWithBytes:bones.data() length:bones.size() * 4 options:0];
    id<MTLBuffer> out = [device newBufferWithLength:kVertices * 48 options:0];
    id<MTLCommandBuffer> commands = [queue commandBuffer];
    id<MTLComputeCommandEncoder> e = [commands computeCommandEncoder];
    [e setComputePipelineState:pipeline];
    const id<MTLResource> read[] = {in, face, boneBuffer};
    [e useResources:read count:3 usage:MTLResourceUsageRead];
    [e useResource:out usage:MTLResourceUsageWrite];
    for (uint32_t way = 0; way < 2; way++) {
        const uint64_t to = out.gpuAddress + way * kVertices * 24;
        const RaySkinJob job = {in.gpuAddress, way != 0 ? face.gpuAddress : 0, boneBuffer.gpuAddress, to,
                                to + kVertices * 12, kVertices, 0};
        [e setBytes:&job length:sizeof(job) atIndex:0];
        [e dispatchThreads:MTLSizeMake(kVertices, 1, 1) threadsPerThreadgroup:MTLSizeMake(32, 1, 1)];
    }
    [e endEncoding];
    [commands commit];
    [commands waitUntilCompleted];
    const float* got = static_cast<const float*>(out.contents);
    float worst = 0.0f;
    for (uint32_t way = 0; way < 2; way++) {
        for (uint32_t i = 0; i < kVertices; i++) {
            const int16_t* from = way != 0 ? blended[i].pos : vertices[i].pos;
            const float p[3] = {(float)from[0] / 16384.0f, (float)from[1] / 16384.0f, (float)from[2] / 16384.0f};
            float at[3];
            Placed(reinterpret_cast<const float(*)[4]>(&bones[vertices[i].bone * 12u]), p, at);
            for (int c = 0; c < 3; c++) {
                worst = std::max(worst, std::fabs(at[c] - got[way * kVertices * 6 + i * 3 + (uint32_t)c]));
            }
        }
    }
    EXPECT(worst < 1e-4f, "a posed vertex %.6f off", worst);
}

}  // namespace

void TestRays() {
    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    std::printf("rays\n");
    NSError* error = nil;
    MTLCompileOptions* options = [MTLCompileOptions new];
    options.mathMode = MTLMathModeFast;
    NSString* source = [NSString stringWithFormat:@"%s%s%s%s%s", kHdrShaderSource, kSceneShaderSource, kRaysShaderSource, kSurfaceShaderSource, kTestSource];
    id<MTLLibrary> library = [device newLibraryWithSource:source options:options error:&error];
    EXPECT(library != nil, "%s", error.localizedDescription.UTF8String);
    if (library == nil || !device.supportsRaytracing) {
        return;
    }
    id<MTLCommandQueue> queue = [device newCommandQueue];
    TestTracing(device, queue, library);
    TestSkin(device, queue, library);
}
