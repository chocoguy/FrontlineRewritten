// HDR (render/hdr.h): what's over white fits the screen, and what isn't stays as it
// was, in the shaders too.

#import <Metal/Metal.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <vector>

#include "render/color_grade.h"
#include "render/hdr.h"
#include "scenetest.h"

using namespace frontline::render;

namespace frontline::render {
extern const char kEffectShaderSource[];
}

namespace {

constexpr int kSide = 64;

struct Color {
    float r, g, b, a;
};
struct Smoke {  // (effect_shader.cpp ParticleUniforms)
    uint32_t divisor, negative;
    float size[2];
};

float Most(const Color& c) { return std::max(c.r, std::max(c.g, c.b)); }
float Random(float to) { return to * (float)std::rand() / (float)RAND_MAX; }

id<MTLTexture> TextureOf(id<MTLDevice> device, const std::vector<Color>& colors) {
    MTLTextureDescriptor* desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA32Float
                                                                                    width:kSide
                                                                                   height:kSide
                                                                                mipmapped:NO];
    desc.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    desc.storageMode = MTLStorageModeShared;
    id<MTLTexture> texture = [device newTextureWithDescriptor:desc];
    [texture replaceRegion:MTLRegionMake2D(0, 0, kSide, kSide) mipmapLevel:0 withBytes:colors.data() bytesPerRow:kSide * 16];
    return texture;
}

// `there` after a fragment function that reads it is drawn over it.
std::vector<Color> DrawnOver(id<MTLLibrary> library, NSString* fragment, const std::vector<Color>& there,
                             const std::function<void(id<MTLRenderCommandEncoder>)>& bind) {
    id<MTLDevice> device = library.device;
    MTLRenderPipelineDescriptor* desc = [MTLRenderPipelineDescriptor new];
    desc.vertexFunction = [library newFunctionWithName:@"blit_vertex"];
    desc.fragmentFunction = [library newFunctionWithName:fragment];
    desc.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA32Float;
    NSError* error = nil;
    id<MTLRenderPipelineState> state = [device newRenderPipelineStateWithDescriptor:desc error:&error];
    EXPECT(state != nil, "%s: %s", fragment.UTF8String, error.localizedDescription.UTF8String);
    std::vector<Color> out(there.size());
    if (state == nil) {
        return out;
    }
    id<MTLTexture> target = TextureOf(device, there);
    id<MTLCommandBuffer> commands = [[device newCommandQueue] commandBuffer];
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = target;
    pass.colorAttachments[0].loadAction = MTLLoadActionLoad;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> e = [commands renderCommandEncoderWithDescriptor:pass];
    [e setRenderPipelineState:state];
    bind(e);
    [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [e endEncoding];
    [commands commit];
    [commands waitUntilCompleted];
    [target getBytes:out.data() bytesPerRow:kSide * 16 fromRegion:MTLRegionMake2D(0, 0, kSide, kSide) mipmapLevel:0];
    return out;
}

// The grade as it was before HDR.
Color Graded(const Color& c, const GradeUniforms& u) {
    const float from[3] = {c.r, c.g, c.b};
    float v[3];
    for (int i = 0; i < 3; i++) {
        v[i] = (from[i] * u.gain[i] - u.shape[2]) * u.gain[3] + u.shape[2];
    }
    const float l = v[0] * 0.2126f + v[1] * 0.7152f + v[2] * 0.0722f;
    const float chroma = std::max(v[0], std::max(v[1], v[2])) - std::min(v[0], std::min(v[1], v[2]));
    const float more = u.shape[0] * (1.0f + u.shape[1] * (1.0f - std::clamp(chroma, 0.0f, 1.0f)));
    const float t = std::clamp(l, 0.0f, 1.0f);
    for (int i = 0; i < 3; i++) {
        v[i] = l + (v[i] - l) * more + u.shadows[i] * (1 - t) * (1 - t) + u.highlights[i] * t * t;
        v[i] = std::clamp(v[i], 0.0f, 1.0f);
    }
    return {v[0], v[1], v[2], c.a};
}

float Apart(const Color& a, const Color& b) {
    return std::max(std::fabs(a.r - b.r), std::max(std::fabs(a.g - b.g), std::fabs(a.b - b.b)));
}

// Half of them as 8 bits could have them, half brighter.
std::vector<Color> Colors() {
    std::vector<Color> out(kSide * kSide);
    for (size_t i = 0; i < out.size(); i++) {
        const float to = i < out.size() / 2 ? 1.0f : 2.5f;
        out[i] = {Random(to), Random(to), Random(to), 1.0f};
    }
    return out;
}

void TestCurve() {
    std::printf("what's over white, on the screen\n");
    EXPECT(std::fabs(Coded(1.0f) - 1.0f) < 1e-6f && std::fabs(Light(1.0f) - 1.0f) < 1e-6f, "white is white");
    for (float v = 0.0f; v < 3.0f; v += 0.01f) {
        EXPECT(std::fabs(Coded(Light(v)) - v) < 1e-4f, "%.2f comes back as %.4f", v, Coded(Light(v)));
    }
    for (const float headroom : {1.0f, 1.0005f, 1.2f, 2.0f, 4.0f, 16.0f}) {
        float last = -1.0f;
        for (float v = 0.0f; v < 12.0f; v += 0.01f) {
            const float shown = RollOff(v, headroom);
            EXPECT(v > 1.0f || shown == v, "%.2f changes to %.4f with %.2f", v, shown, headroom);
            EXPECT(shown <= headroom && shown <= v, "%.2f gets to %.4f with %.2f", v, shown, headroom);
            EXPECT(shown > last || shown >= headroom * 0.998f, "%.2f isn't brighter than less, with %.2f", v, headroom);
            last = shown;
        }
    }
    EXPECT(RollOff(4.0f, 16.0f) > 3.5f, "with much headroom it's left nearly as it is");
}

void TestShaders() {
    std::printf("what's over white, in the shaders\n");
    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    NSError* error = nil;
    NSString* fit = [NSString stringWithFormat:@"%s%s%s", kHdrShaderSource, kHdrDisplaySource,
                                               "kernel void fit(device float4* c [[buffer(0)]], constant HdrUniforms& u [[buffer(1)]],\n"
                                               "                uint i [[thread_position_in_grid]]) {\n"
                                               "    c[i].rgb = HdrShown(c[i].rgb, float2(c[i].a, 0.75), u);\n}\n"];
    id<MTLLibrary> library = [device newLibraryWithSource:fit options:nil error:&error];
    EXPECT(library != nil, "%s", error.localizedDescription.UTF8String);
    id<MTLComputePipelineState> kernel = [device newComputePipelineStateWithFunction:[library newFunctionWithName:@"fit"] error:&error];
    std::vector<Color> colors = Colors();
    for (Color& c : colors) {
        c.a = Random(1.0f);  // (where it is across the picture)
    }
    for (const HdrUniforms u : {HdrUniforms{2.0f, kHdrAll, 0, 1.5f}, {1.0f, kHdrAll, 0, 1.5f}, {3.0f, kHdrSplit, 1, 1.5f}}) {
        id<MTLBuffer> buffer = [device newBufferWithBytes:colors.data()
                                                   length:colors.size() * 16
                                                  options:MTLResourceStorageModeShared];
        id<MTLCommandBuffer> commands = [[device newCommandQueue] commandBuffer];
        id<MTLComputeCommandEncoder> e = [commands computeCommandEncoder];
        [e setComputePipelineState:kernel];
        [e setBuffer:buffer offset:0 atIndex:0];
        [e setBytes:&u length:sizeof(u) atIndex:1];
        [e dispatchThreads:MTLSizeMake(colors.size(), 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)];
        [e endEncoding];
        [commands commit];
        [commands waitUntilCompleted];
        const Color* out = static_cast<const Color*>(buffer.contents);
        int changed = 0, wrong = 0;
        for (size_t i = 0; i < colors.size(); i++) {
            const Color& c = colors[i];
            const float most = Most(c), headroom = u.show == kHdrSplit && c.a < 0.5f ? 1.0f : u.headroom;
            if (most <= 1.0f) {
                changed += std::memcmp(&c, &out[i], 12) != 0;
                continue;
            }
            const float times = Coded(RollOff(Light(most), headroom)) / most;
            wrong += Apart(out[i], {c.r * times, c.g * times, c.b * times, 0}) > 2e-3f;  // (so its hue is kept)
        }
        EXPECT(changed == 0, "%d that aren't over white change, with %.1f", changed, (double)u.headroom);
        EXPECT(wrong == 0, "%d are wrong, with %.1f", wrong, (double)u.headroom);
    }

    library = [device newLibraryWithSource:@(kEffectShaderSource) options:nil error:&error];
    EXPECT(library != nil, "%s", error.localizedDescription.UTF8String);
    const std::vector<Color> there = Colors();
    Grade grade;
    grade.temperature = -0.03f, grade.tint = 0.015f, grade.exposure = 1.12f, grade.contrast = 1.05f;
    grade.saturation = 1.2f, grade.vibrance = 0.4f, grade.shadows[2] = 0.02f, grade.highlights[0] = 0.01f;
    const GradeUniforms g = MakeGradeUniforms(grade, 0.0f);
    std::vector<Color> out = DrawnOver(library, @"grade_fragment", there, [&](id<MTLRenderCommandEncoder> e) {
        [e setFragmentBytes:&g length:sizeof(g) atIndex:0];
    });
    int plain = 0, bright = 0;
    for (size_t i = 0; i < there.size(); i++) {
        const Color& c = there[i];
        const float over = std::max(Most(c), 1.0f);
        const Color base = Graded({c.r / over, c.g / over, c.b / over, 1.0f}, g);
        (over > 1.0f ? bright : plain) += Apart(out[i], {base.r * over, base.g * over, base.b * over, 1.0f}) > 1e-4f * over;
    }
    EXPECT(plain == 0, "%d up to white aren't graded as before", plain);
    EXPECT(bright == 0, "%d over white aren't graded as the color they are", bright);

    // The particle buffer over it: up to white as 8 bits have it, and never past the
    // brighter of the two.
    std::vector<Color> particles(there.size());
    for (size_t i = 0; i < particles.size(); i++) {
        const float to = i % 2 == 0 ? 1.0f : 2.0f;
        particles[i] = {Random(to), Random(to), Random(to), Random(1.0f)};
    }
    id<MTLTexture> buffer = TextureOf(device, particles);
    const Smoke s = {1, 0, {kSide, kSide}};
    out = DrawnOver(library, @"particle_over", there, [&](id<MTLRenderCommandEncoder> e) {
        [e setFragmentTexture:buffer atIndex:0];
        [e setFragmentBytes:&s length:sizeof(s) atIndex:0];
    });
    int wrong = 0, past = 0;
    for (size_t i = 0; i < there.size(); i++) {
        const Color &c = there[i], &p = particles[i];
        const Color sum = {p.r + c.r * p.a, p.g + c.g * p.a, p.b + c.b * p.a, 1.0f};
        if (Most(c) <= 1.0f && Most(p) <= 1.0f) {
            wrong += Apart(out[i], {std::min(sum.r, 1.0f), std::min(sum.g, 1.0f), std::min(sum.b, 1.0f), 1.0f}) > 1e-5f;
        }
        past += Most(out[i]) > std::max(1.0f, std::max(Most(c), Most(p))) + 1e-5f;
    }
    EXPECT(wrong == 0, "%d sums don't stop at white", wrong);
    EXPECT(past == 0, "%d sums are brighter than what they're of", past);
}

}  // namespace

void TestHdr() {
    TestCurve();
    TestShaders();
}
