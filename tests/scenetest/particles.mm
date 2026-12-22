// The particles: the scene renderer's shader and its CPU sampling against the
// loop they replace, for many made-up systems.

#import <Metal/Metal.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "render/particles.h"
#include "render/scene_shader.h"
#include "scenetest.h"

using namespace frontline::render;

namespace {

struct Particle {
    float corners[4][3];
    int color[4];
};

struct System {
    NativeEmitter emitter;
    std::vector<NativeEmission> emissions;
    float world[4][4];
};

float Random(float from, float to) { return from + (to - from) * ((float)std::rand() / (float)RAND_MAX); }

System MakeSystem() {
    System s = {};
    NativeEmitter& e = s.emitter;
    e.rate = 1 + std::rand() % 20;
    e.numEmissions = 1 + std::rand() % 40;
    e.turning = std::rand() % 2;
    // Axes at right angles, as a camera's in a system's space.
    float a = Random(0.0f, 6.28f), b = Random(-1.5f, 1.5f);
    const float right[3] = {std::cos(a), std::sin(a), 0.0f};
    const float forward[3] = {-std::sin(a) * std::cos(b), std::cos(a) * std::cos(b), std::sin(b)};
    for (int i = 0; i < 3; i++) {
        const int j = (i + 1) % 3, k = (i + 2) % 3;
        e.right[i] = right[i];
        e.forward[i] = forward[i];
        e.up[i] = right[j] * forward[k] - right[k] * forward[j];
        e.pos[i] = Random(-3.0f, 3.0f), e.posRange[i] = Random(0.0f, 4.0f);
        e.vel[i] = Random(-5.0f, 5.0f), e.velRange[i] = Random(0.0f, 6.0f);
        e.accel[i] = Random(-9.0f, 9.0f);
        e.emitterVel[i] = std::rand() % 3 == 0 ? Random(-4.0f, 4.0f) : 0.0f;
        e.emitterAccel[i] = std::rand() % 3 == 0 ? Random(-4.0f, 4.0f) : 0.0f;
    }
    e.width = Random(0.02f, 2.0f), e.widthRange = Random(0.0f, 2.0f);
    e.height = Random(0.02f, 2.0f), e.heightRange = Random(0.0f, 2.0f);
    e.growth = Random(-1.0f, 5.0f);
    e.angle = Random(-6.0f, 6.0f), e.angleRange = Random(-6.0f, 6.0f);
    for (int c = 0; c < 4; c++) {
        e.start[c] = (float)(std::rand() % 256), e.startRange[c] = (float)(std::rand() % 256) - e.start[c];
        e.end[c] = (float)(std::rand() % 256), e.endRange[c] = (float)(std::rand() % 256) - e.end[c];
    }
    NativeEmission from = {std::rand() * 2 + std::rand() % 2, Random(0.9f, 1.0f), 0.0f, Random(0.0f, 20.0f)};
    const float life = Random(0.2f, 6.0f), step = from.t / (float)e.numEmissions;
    from.age = from.t * life;
    for (int n = 0; n < e.numEmissions; n++) {
        s.emissions.push_back(from);
        // An emission's random numbers follow the last one's.
        for (int i = 0; i < e.rate * 11; i++) {
            from.seed = (int)((uint32_t)from.seed * 0x41C64E6Du + 0x3039u);
        }
        from.t -= step;
        from.age -= step * life;
        from.emitterAge += step * life;
    }
    return s;
}

#pragma clang fp contract(off)

// CParticleSystem::RenderSystem's loop as it was in the original, one random
// number after another through the whole system.
void RotateAboutAxis(float* out, const float* v, const float* axis, float s, float c) {
    float k = 1.0f - c;
    float m00 = k * axis[0] * axis[0] + c;
    float m01 = k * axis[0] * axis[1] - s * axis[2];
    float m02 = s * axis[1] + k * axis[0] * axis[2];
    float m10 = s * axis[2] + k * axis[0] * axis[1];
    float m11 = axis[1] * (k * axis[1]) + c;
    float m12 = axis[2] * (k * axis[1]) - s * axis[0];
    float m20 = k * axis[0] * axis[2] - s * axis[1];
    float m21 = s * axis[0] + axis[2] * (k * axis[1]);
    float m22 = axis[2] * (k * axis[2]) + c;
    out[0] = v[0] * m00 + v[1] * m01 + v[2] * m02;
    out[1] = v[0] * m10 + v[1] * m11 + v[2] * m12;
    out[2] = v[0] * m20 + v[1] * m21 + v[2] * m22;
}

std::vector<Particle> Original(const System& s) {
    const NativeEmitter& e = s.emitter;
    std::vector<Particle> out;
    uint32_t seed = (uint32_t)s.emissions[0].seed;
    auto unit = [&seed] {
        seed = seed * 0x41C64E6D + 0x3039;
        return (int)(seed & 0x7FFF) * 0.00003051851f;
    };
    for (const NativeEmission& from : s.emissions) {
        const float t = from.t, age = from.age, sysAge = from.emitterAge;
        const float sysAge2 = sysAge * sysAge, age2 = age * age, tInv = 1.0f - t;
        const float halfScale = 0.5f * (e.growth * t + 1.0f);
        for (int i = 0; i < e.rate; i++) {
            float p[3], v[3], color[4], center[3], r[3], u[3];
            for (int k = 0; k < 3; k++) {
                p[k] = e.posRange[k] * unit() + e.pos[k];
            }
            for (int k = 0; k < 3; k++) {
                v[k] = e.velRange[k] * unit() + e.vel[k];
            }
            const float mixStart = unit();
            const float mixEnd = unit();
            for (int c = 0; c < 4; c++) {
                color[c] = tInv * (e.startRange[c] * mixStart + e.start[c]) + t * (e.endRange[c] * mixEnd + e.end[c]);
            }
            const float width = e.widthRange * unit() + e.width;
            const float height = e.heightRange * unit() + e.height;
            const float angle = t * (e.angleRange * unit() + e.angle);
            const float w = halfScale * width, h = halfScale * height;
            float right[3], up[3];
            std::memcpy(right, e.right, sizeof(right));
            std::memcpy(up, e.up, sizeof(up));
            if (e.turning) {
                const float sine = (float)std::sin((double)angle), cosine = (float)std::cos((double)angle);
                RotateAboutAxis(right, e.right, e.forward, sine, cosine);
                RotateAboutAxis(up, e.up, e.forward, sine, cosine);
            }
            for (int k = 0; k < 3; k++) {
                const float sysPos = sysAge * e.emitterVel[k] + sysAge2 * e.emitterAccel[k];
                center[k] = sysPos + (p[k] + (v[k] * age + age2 * e.accel[k]));
                r[k] = right[k] * w;
                u[k] = up[k] * h;
            }
            Particle to;
            for (int k = 0; k < 3; k++) {
                to.corners[0][k] = center[k] - r[k] + u[k];
                to.corners[1][k] = center[k] + r[k] + u[k];
                to.corners[2][k] = center[k] + r[k] - u[k];
                to.corners[3][k] = center[k] - r[k] - u[k];
            }
            for (int c = 0; c < 4; c++) {
                to.color[c] = (uint8_t)(int)color[c];
            }
            out.push_back(to);
        }
    }
    return out;
}

// The shader's, by a kernel around the function its vertex stage calls.
const char kKernel[] = R"msl(
kernel void particle_corners(uint id [[thread_position_in_grid]], const device Emitter* emitters [[buffer(0)]],
                             const device Emission* emissions [[buffer(1)]], device packed_float3* positions [[buffer(2)]],
                             device float4* colors [[buffer(3)]]) {
    const uint particle = id / 4;
    const Corner c = ParticleCorner(emitters[0], emissions[particle / emitters[0].rate], particle % emitters[0].rate,
                                    id % 4);
    positions[id] = c.pos;
    colors[id] = c.color;
}
)msl";

struct Gpu {
    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    id<MTLCommandQueue> queue = [device newCommandQueue];
    id<MTLComputePipelineState> pipeline;

    Gpu() {
        MTLCompileOptions* options = [MTLCompileOptions new];
        options.mathMode = MTLMathModeSafe;  // as the vertex shaders (scene_gpu.mm)
        NSString* source = [[NSString stringWithUTF8String:kSceneShaderSource]
            stringByAppendingString:[NSString stringWithUTF8String:kKernel]];
        NSError* error = nil;
        id<MTLLibrary> library = [device newLibraryWithSource:source options:options error:&error];
        id<MTLFunction> kernel = [library newFunctionWithName:@"particle_corners"];
        pipeline = kernel != nil ? [device newComputePipelineStateWithFunction:kernel error:&error] : nil;
        EXPECT(pipeline != nil, "%s", error.localizedDescription.UTF8String);
    }

    std::vector<Particle> Run(const System& s) {
        const NativeEmitter& e = s.emitter;
        SceneEmitter to = {};
        const struct {
            float* into;
            const float* from;
            size_t count;
        } copies[] = {{to.right, e.right, 3},         {to.up, e.up, 3},
                      {to.forward, e.forward, 3},     {to.pos, e.pos, 3},
                      {to.posRange, e.posRange, 3},   {to.vel, e.vel, 3},
                      {to.velRange, e.velRange, 3},   {to.accel, e.accel, 3},
                      {to.emitterVel, e.emitterVel, 3}, {to.emitterAccel, e.emitterAccel, 3},
                      {to.start, e.start, 4},         {to.startRange, e.startRange, 4},
                      {to.end, e.end, 4},             {to.endRange, e.endRange, 4}};
        for (const auto& c : copies) {
            std::memcpy(c.into, c.from, c.count * sizeof(float));
        }
        to.size[0] = e.width, to.size[1] = e.widthRange, to.size[2] = e.height, to.size[3] = e.heightRange;
        to.growth = e.growth, to.angle = e.angle, to.angleRange = e.angleRange;
        to.turning = (uint32_t)e.turning;
        to.rate = (uint32_t)e.rate;
        const NSUInteger corners = s.emissions.size() * (size_t)e.rate * 4;
        id<MTLBuffer> positions = [device newBufferWithLength:corners * 12 options:MTLResourceStorageModeShared];
        id<MTLBuffer> colors = [device newBufferWithLength:corners * 16 options:MTLResourceStorageModeShared];
        id<MTLBuffer> emissions = [device newBufferWithBytes:s.emissions.data()
                                                      length:s.emissions.size() * sizeof(NativeEmission)
                                                     options:MTLResourceStorageModeShared];
        id<MTLCommandBuffer> commands = [queue commandBuffer];
        id<MTLComputeCommandEncoder> encoder = [commands computeCommandEncoder];
        [encoder setComputePipelineState:pipeline];
        [encoder setBytes:&to length:sizeof(to) atIndex:0];
        [encoder setBuffer:emissions offset:0 atIndex:1];
        [encoder setBuffer:positions offset:0 atIndex:2];
        [encoder setBuffer:colors offset:0 atIndex:3];
        [encoder dispatchThreads:MTLSizeMake(corners, 1, 1) threadsPerThreadgroup:MTLSizeMake(32, 1, 1)];
        [encoder endEncoding];
        [commands commit];
        [commands waitUntilCompleted];
        std::vector<Particle> out(corners / 4);
        const float* p = static_cast<const float*>(positions.contents);
        const float* c = static_cast<const float*>(colors.contents);
        for (size_t i = 0; i < corners; i++, p += 3, c += 4) {
            std::memcpy(out[i / 4].corners[i % 4], p, 12);
            for (int k = 0; k < 4; k++) {
                out[i / 4].color[k] = (int)c[k];
            }
        }
        return out;
    }
};

}  // namespace

void TestParticles() {
    std::printf("particles\n");
    std::srand(1);
    Gpu gpu;
    if (gpu.pipeline == nil) {
        return;
    }
    float worst = 0.0f, worstPlace = 0.0f, worstSize = 0.0f;
    size_t count = 0, colorsOff = 0, same = 0;
    for (int n = 0; n < 400; n++) {
        const System s = MakeSystem();
        const std::vector<Particle> want = Original(s), got = gpu.Run(s);
        for (size_t i = 0; i < want.size(); i++, count++) {
            const Particle &a = want[i], &b = got[i];
            float middle[3] = {}, width = 0.0f, height = 0.0f;
            bool exact = true;
            for (int c = 0; c < 4; c++) {
                for (int k = 0; k < 3; k++) {
                    worst = std::max(worst, std::fabs(a.corners[c][k] - b.corners[c][k]));
                    exact = exact && a.corners[c][k] == b.corners[c][k];
                    middle[k] += a.corners[c][k] * 0.25f;
                }
                colorsOff += a.color[c] != b.color[c];
            }
            same += exact;
            for (int k = 0; k < 3; k++) {
                width += (a.corners[1][k] - a.corners[0][k]) * (a.corners[1][k] - a.corners[0][k]);
                height += (a.corners[0][k] - a.corners[3][k]) * (a.corners[0][k] - a.corners[3][k]);
            }
            const uint32_t rate = (uint32_t)s.emitter.rate;
            const ParticlePlace p = PlaceParticle(s.emitter, s.emissions[i / rate], (uint32_t)i % rate);
            for (int k = 0; k < 3; k++) {
                worstPlace = std::max(worstPlace, std::fabs(p.center[k] - middle[k]));
            }
            worstSize = std::max({worstSize, std::fabs(std::fabs(p.halfWidth) * 2.0f - std::sqrt(width)),
                                  std::fabs(std::fabs(p.halfHeight) * 2.0f - std::sqrt(height))});
        }
    }
    // (sin and cos differ in the last bits, so a turning particle's corners do.)
    std::printf("  %zu particles, %zu with the very same corners, the worst %g off\n", count, same, worst);
    EXPECT(worst < 0.0001f, "a corner is %f off", worst);
    EXPECT(colorsOff == 0, "%zu colors differ", colorsOff);
    EXPECT(worstPlace < 0.001f && worstSize < 0.001f, "sampled: %f off, %f in size", worstPlace, worstSize);
}

void TestCover() {
    std::printf("what particles cover\n");
    const double viewport[4] = {0, 0, 200, 100}, scissor[4] = {0, 0, 200, 100}, left[4] = {0, 0, 50, 100};
    // Half the screen, at any distance.
    const float a[4] = {-1, 1, 0.5f, 1}, b[4] = {2, 2, 1, 2}, c[4] = {-1, -1, 0.5f, 1};
    double box[4] = {};
    EXPECT(std::fabs(CoveredPixels(a, b, c, viewport, scissor, box) - 10000) < 1, "%f",
           CoveredPixels(a, b, c, viewport, scissor));
    EXPECT(box[0] == 0 && box[1] == 0 && box[2] == 200 && box[3] == 100, "in %f %f %f %f", box[0], box[1], box[2],
           box[3]);
    EXPECT(std::fabs(CoveredPixels(a, b, c, viewport, left) - 2500) < 1, "in a quarter of it: %f",
           CoveredPixels(a, b, c, viewport, left));
    // Behind the camera.
    const float d[4] = {-1, 1, -1, -1}, e[4] = {1, 1, -1, -1}, f[4] = {-1, -1, -1, -1};
    EXPECT(CoveredPixels(d, e, f, viewport, scissor) == 0, "behind the camera");

    // A stream of particles in front of the camera, whole and sampled.
    float worst = 0.0f;
    for (int n = 0; n < 50; n++) {
        System s = MakeSystem();
        s.emitter.rate = 20;
        s.emitter.world = s.world;
        s.emitter.emissions = s.emissions.data();
        s.world[0][0] = s.world[1][1] = s.world[2][2] = s.world[3][3] = 1.0f;
        ParticleCover onto = {{0, 0, 1920, 1080}, {0, 0, 1920, 1080}, {0, 1.0f, 0, 1.78f, 0, -0.001f, -0.1f}, {}};
        onto.view[0][0] = onto.view[1][1] = onto.view[2][2] = 1.0f;
        onto.view[2][3] = -40.0f;
        uint32_t next = 0;
        const double all = EmitterCover(s.emitter, onto, 1, &next);
        EXPECT(next == 0, "%u left over", next);
        double sampled = 0;
        const uint32_t stride = 5, count = (uint32_t)s.emitter.numEmissions * 20;
        for (uint32_t from = 0; from < stride; from++) {
            next = from;
            sampled += EmitterCover(s.emitter, onto, stride, &next) / stride;
            EXPECT((count + next - from) % stride == 0, "from %u of %u the next is %u", from, count, next);
        }
        worst = std::max(worst, (float)std::fabs(all - sampled) / (float)std::max(all, 1.0));
    }
    EXPECT(worst < 0.001f, "every fifth, five times over, is %f off", worst);
}
