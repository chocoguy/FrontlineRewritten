// The upscaling model (span.h).
#include "span.h"

#include <TargetConditionals.h>

// The tvOS simulator has no MPSGraph: there it's a model that never loads.
#if TARGET_OS_TV && TARGET_OS_SIMULATOR

namespace frontline::upscale {

struct Span::Impl {};
Span::Span() = default;
Span::~Span() = default;
id<MTLDevice> Span::Device() const { return nil; }
bool Span::Load(const std::string&, std::string* error) {
    *error = "the tvOS simulator can't run the model";
    return false;
}
bool Span::Run(uint32_t, uint32_t, uint32_t, id<MTLBuffer>, id<MTLBuffer>) { return false; }

}  // namespace frontline::upscale

#else

#import <Foundation/Foundation.h>
#import <MetalPerformanceShadersGraph/MetalPerformanceShadersGraph.h>

#include <cstring>

namespace frontline::upscale {
namespace {

constexpr NSUInteger kChannels = 48, kBlocks = 6, kLarger = 4;

// The tensors of a .safetensors file: the length of its header (8 bytes, little-endian), the
// header (JSON: each tensor's type, shape and place), and the data.
struct Weights {
    NSData* file;
    NSDictionary* tensors;
    NSUInteger data = 0;

    bool Read(const std::string& path) {
        file = [NSData dataWithContentsOfFile:@(path.c_str())];
        uint64_t size = 0;
        if (file.length < 8) {
            return false;
        }
        std::memcpy(&size, file.bytes, 8);
        if (size > file.length - 8) {
            return false;
        }
        data = 8 + (NSUInteger)size;
        id header = [NSJSONSerialization JSONObjectWithData:[file subdataWithRange:NSMakeRange(8, (NSUInteger)size)] options:0 error:nil];
        tensors = [header isKindOfClass:NSDictionary.class] ? header : nil;
        return tensors != nil;
    }

    // The 16-bit tensor of this name and shape, or nil.
    NSData* Named(NSString* name, NSArray<NSNumber*>* shape) const {
        NSDictionary* t = tensors[name];
        NSArray<NSNumber*>* at = [t isKindOfClass:NSDictionary.class] ? t[@"data_offsets"] : nil;
        NSUInteger bytes = 2;
        for (NSNumber* n in shape) {
            bytes *= n.unsignedIntegerValue;
        }
        if (![t[@"dtype"] isEqual:@"F16"] || ![t[@"shape"] isEqual:shape] || at.count != 2) {
            return nil;
        }
        const NSUInteger from = at[0].unsignedIntegerValue, to = at[1].unsignedIntegerValue;
        return to >= from && to - from == bytes && to <= file.length - data
                   ? [file subdataWithRange:NSMakeRange(data + from, bytes)] : nil;
    }
};

// The model as a graph, for `count` pictures of one size.
class Builder {
public:
    Builder(const Weights& weights) : m_weights(weights), m_graph([MPSGraph new]) {}

    MPSGraph* Graph() const { return m_graph; }
    NSString* Missing() const { return m_missing; }

    MPSGraphTensor* Build(MPSGraphTensor* picture) {
        MPSGraphTensor* x = [m_graph castTensor:picture toType:MPSDataTypeFloat16 name:nil];
        MPSGraphTensor* first = Convolve(x, @"conv_1", 3, kChannels, 3);
        MPSGraphTensor *afterOne = nil, *insideLast = nil;
        x = first;
        for (NSUInteger b = 1; b <= kBlocks; b++) {
            x = Block(x, b, &insideLast);
            afterOne = b == 1 ? x : afterOne;
        }
        x = Convolve(x, @"conv_2", kChannels, kChannels, 3);
        x = [m_graph concatTensors:@[first, x, afterOne, insideLast] dimension:3 name:nil];
        x = Convolve(x, @"conv_cat", kChannels * 4, kChannels, 1);
        x = Convolve(x, @"upsampler", kChannels, 3 * kLarger * kLarger, 3);
        x = [m_graph depthToSpace2DTensor:x widthAxis:2 heightAxis:1 depthAxis:3 blockSize:kLarger
                     usePixelShuffleOrder:YES name:nil];
        return [m_graph castTensor:x toType:MPSDataTypeFloat32 name:nil];
    }

private:
    // Three convolutions; what they make also says how much of it, and of what came in, goes on.
    MPSGraphTensor* Block(MPSGraphTensor* in, NSUInteger number, MPSGraphTensor** inside) {
        NSString* name = [NSString stringWithFormat:@"block_%lu", (unsigned long)number];
        MPSGraphTensor* x = Swish(Convolve(in, [name stringByAppendingString:@".c1_r"], kChannels, kChannels, 3));
        *inside = x;
        x = Swish(Convolve(x, [name stringByAppendingString:@".c2_r"], kChannels, kChannels, 3));
        x = Convolve(x, [name stringByAppendingString:@".c3_r"], kChannels, kChannels, 3);
        MPSGraphTensor* half = [m_graph constantWithScalar:0.5 dataType:MPSDataTypeFloat16];
        MPSGraphTensor* gate = [m_graph subtractionWithPrimaryTensor:[m_graph sigmoidWithTensor:x name:nil]
                                                     secondaryTensor:half name:nil];
        return [m_graph multiplicationWithPrimaryTensor:[m_graph additionWithPrimaryTensor:x secondaryTensor:in name:nil]
                                        secondaryTensor:gate name:nil];
    }

    MPSGraphTensor* Swish(MPSGraphTensor* x) {
        return [m_graph multiplicationWithPrimaryTensor:x secondaryTensor:[m_graph sigmoidWithTensor:x name:nil] name:nil];
    }

    MPSGraphTensor* Convolve(MPSGraphTensor* x, NSString* name, NSUInteger from, NSUInteger to, NSUInteger size) {
        MPSGraphTensor* weights = Constant([name stringByAppendingString:@".weight"], @[@(to), @(from), @(size), @(size)], nil);
        MPSGraphTensor* bias = Constant([name stringByAppendingString:@".bias"], @[@(to)], @[@1, @1, @1, @(to)]);
        if (weights == nil || bias == nil) {
            return x;
        }
        MPSGraphConvolution2DOpDescriptor* how =
            [MPSGraphConvolution2DOpDescriptor descriptorWithStrideInX:1 strideInY:1 dilationRateInX:1 dilationRateInY:1
                                                                groups:1 paddingStyle:MPSGraphPaddingStyleTF_SAME
                                                            dataLayout:MPSGraphTensorNamedDataLayoutNHWC
                                                         weightsLayout:MPSGraphTensorNamedDataLayoutOIHW];
        x = [m_graph convolution2DWithSourceTensor:x weightsTensor:weights descriptor:how name:nil];
        return [m_graph additionWithPrimaryTensor:x secondaryTensor:bias name:nil];
    }

    MPSGraphTensor* Constant(NSString* name, NSArray<NSNumber*>* shape, NSArray<NSNumber*>* as) {
        NSData* data = m_weights.Named(name, shape);
        if (data == nil) {
            m_missing = m_missing ?: name;
            return nil;
        }
        return [m_graph constantWithData:data shape:as ?: shape dataType:MPSDataTypeFloat16];
    }

    const Weights& m_weights;
    MPSGraph* m_graph;
    NSString* m_missing = nil;
};

}  // namespace

struct Span::Impl {
    id<MTLDevice> device;
    id<MTLCommandQueue> queue;
    Weights weights;
    // For the size it last ran at: the textures come sorted by size, so one is enough.
    uint32_t count = 0, width = 0, height = 0;
    MPSGraphExecutable* executable;
};

Span::Span() : m(std::make_unique<Impl>()) {}
Span::~Span() = default;

id<MTLDevice> Span::Device() const { return m->device; }

bool Span::Load(const std::string& path, std::string* error) {
    @autoreleasepool {
        m->device = MTLCreateSystemDefaultDevice();
        m->queue = [m->device newCommandQueue];
        if (m->queue == nil) {
            *error = "there's no GPU to use";
            return false;
        }
        if (!m->weights.Read(path)) {
            *error = "can't read " + path;
            return false;
        }
        Builder all(m->weights);
        all.Build([all.Graph() placeholderWithShape:@[@1, @16, @16, @3] dataType:MPSDataTypeFloat32 name:nil]);
        if (all.Missing() != nil) {
            *error = path + " has no " + all.Missing().UTF8String + " as the model needs it";
            return false;
        }
        return true;
    }
}

bool Span::Run(uint32_t count, uint32_t width, uint32_t height, id<MTLBuffer> in, id<MTLBuffer> out) {
    @autoreleasepool {
        MPSShape* inShape = @[@(count), @(height), @(width), @3];
        MPSShape* outShape = @[@(count), @(height * kLarger), @(width * kLarger), @3];
        const NSUInteger inBytes = (NSUInteger)count * height * width * 3 * sizeof(float);
        if (in.length < inBytes || out.length < inBytes * kLarger * kLarger) {
            return false;
        }
        if (m->executable == nil || m->count != count || m->width != width || m->height != height) {
            Builder model(m->weights);
            MPSGraphTensor* picture = [model.Graph() placeholderWithShape:inShape dataType:MPSDataTypeFloat32 name:nil];
            MPSGraphTensor* made = model.Build(picture);
            MPSGraphShapedType* type = [[MPSGraphShapedType alloc] initWithShape:inShape dataType:MPSDataTypeFloat32];
            m->executable = [model.Graph() compileWithDevice:[MPSGraphDevice deviceWithMTLDevice:m->device]
                                                      feeds:@{picture: type}
                                              targetTensors:@[made]
                                           targetOperations:nil
                                      compilationDescriptor:nil];
            m->count = count, m->width = width, m->height = height;
        }
        MPSGraphTensorData* from = [[MPSGraphTensorData alloc] initWithMTLBuffer:in shape:inShape dataType:MPSDataTypeFloat32];
        MPSGraphTensorData* to = [[MPSGraphTensorData alloc] initWithMTLBuffer:out shape:outShape dataType:MPSDataTypeFloat32];
        MPSGraphExecutableExecutionDescriptor* how = [MPSGraphExecutableExecutionDescriptor new];
        how.waitUntilCompleted = YES;
        __block NSError* failed = nil;
        how.completionHandler = ^(NSArray<MPSGraphTensorData*>*, NSError* error) {
            failed = error;
        };
        [m->executable runWithMTLCommandQueue:m->queue inputsArray:@[from] resultsArray:@[to] executionDescriptor:how];
        if (failed != nil) {
            NSLog(@"frontline: upscale: the GPU failed: %@", failed);
        }
        return failed == nil;
    }
}

}  // namespace frontline::upscale

#endif
