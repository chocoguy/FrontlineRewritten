// Upscaling the player's disc (job.h).
//
// The textures go through in batches of one size, since the model is made for a size. The
// processor's work on a batch (what the model made into a texture, then blocks) is done while the
// GPU has the next, on a queue that keeps the order, so the pack comes out the same every time.
#include "job.h"

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <mutex>
#include <thread>
#include <unordered_set>
#include <vector>

#include "disc_textures.h"
#include "encode.h"
#include "overlay.h"
#include "pack.h"
#include "prepare.h"
#include "render/texture_decode.h"
#include "span.h"

namespace frontline::upscale {
namespace {

// The most the model gets at once, in pixels: 16 of 128 x 128 with their padding.
constexpr uint32_t kBatchPixels = 16 * 144 * 144;
constexpr uint32_t kMostPictures = 64;
constexpr size_t kMostTiny = 256;  // textures no model is needed for
// Kept free on the disk, past what the pack needs.
constexpr uint64_t kSpareBytes = 500'000'000;

std::mutex s_lock;  // s_status, and starting and stopping
Status s_status;
std::thread& s_thread = *new std::thread;  // (never destroyed: the program may end while it works)
std::atomic<bool> s_stop;

void SetStage(Stage stage, Problem problem = Problem::kNone) {
    std::lock_guard lock(s_lock);
    s_status.stage = stage;
    s_status.problem = problem;
}

std::unordered_set<uint64_t> Skipped() {
    std::unordered_set<uint64_t> keys;
    const std::string path = overlay::ContentReadPath("../upscale/skip.json");
    NSData* data = path.empty() ? nil : [NSData dataWithContentsOfFile:@(path.c_str())];
    NSDictionary* file = data != nil ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil;
    NSDictionary* textures = [file isKindOfClass:NSDictionary.class] ? file[@"textures"] : nil;
    if (![textures isKindOfClass:NSDictionary.class]) {
        std::fprintf(stderr, "frontline: upscale: can't read skip.json (%s)\n", path.c_str());
        return keys;
    }
    for (NSString* key in textures) {
        keys.insert(std::strtoull(key.UTF8String, nullptr, 16));
    }
    return keys;
}

uint32_t Texels(const DiscTexture& t) { return t.width * t.height; }

// Textures of one size that go through together, and the pictures of them the model makes: the
// color's of each, and the alpha's of some.
struct Batch {
    std::vector<Prepared> textures;
    std::vector<uint64_t> keys;
    std::vector<int> color, alpha;  // which picture; -1 for none
    uint32_t pictures = 0;
    id<MTLBuffer> made;
};

// The processor's half: finished, encoded and in the pack.
bool Keep(const Batch& batch, PackWriter* pack) {
    const size_t count = batch.textures.size();
    __block std::vector<std::vector<uint8_t>> data(count);
    __block std::vector<PackedTexture> packed(count);
    const Batch* b = &batch;
    dispatch_apply(count, DISPATCH_APPLY_AUTO, ^(size_t i) {
        const Prepared& t = b->textures[i];
        const float* pictures = static_cast<const float*>(b->made.contents);
        const size_t size = (size_t)t.InputWidth() * t.InputHeight() * kModelScale * kModelScale * 3;
        std::vector<uint8_t> rgba = Finish(t, b->color[i] >= 0 ? pictures + size * (size_t)b->color[i] : nullptr,
                                           b->alpha[i] >= 0 ? pictures + size * (size_t)b->alpha[i] : nullptr);
        const uint32_t width = t.width * (uint32_t)t.scale, height = t.height * (uint32_t)t.scale;
        float error = 0;
        data[i] = Encode(std::move(rgba), width, height, t.alpha == Alpha::kOpaque, &error);
        packed[i] = {.key = b->keys[i], .width = (uint16_t)width, .height = (uint16_t)height,
                     .levels = (uint8_t)render::LevelsOf(width, height), .format = kAstc4x4};
    });
    for (size_t i = 0; i < count; i++) {
        if (data[i].empty()) {
            std::fprintf(stderr, "frontline: upscale: texture %016llx can't be encoded\n", batch.keys[i]);
            return false;
        }
    }
    return pack->Add(std::move(packed), data);
}

// What there is to do, sorted by size; what's done already counts.
std::vector<DiscTexture> LeftToDo(std::vector<DiscTexture>&& all, const PackIndex& have) {
    const std::unordered_set<uint64_t> skipped = Skipped();
    std::erase_if(all, [&](const DiscTexture& t) { return skipped.contains(t.key); });
    const size_t total = all.size();
    std::erase_if(all, [&](const DiscTexture& t) { return have.contains(t.key); });
    std::stable_sort(all.begin(), all.end(), [](const DiscTexture& a, const DiscTexture& b) {
        return a.height != b.height ? a.height < b.height : a.width < b.width;
    });
    uint64_t bytes = 0;
    for (const DiscTexture& t : all) {
        bytes += TextureBytes(t.width * (uint32_t)t.scale, t.height * (uint32_t)t.scale);
    }
    std::lock_guard lock(s_lock);
    s_status.total = total;
    s_status.done = s_status.before = total - all.size();
    s_status.bytesNeeded = bytes;
    return std::move(all);
}

void Work(const std::string& disc, const std::string& folder) {
    std::vector<DiscTexture> todo;
    if (!ReadDiscTextures(disc, &todo, &s_stop)) {
        return s_stop ? SetStage(Stage::kPaused) : SetStage(Stage::kFailed, Problem::kNoTextures);
    }
    PackWriter pack;
    PackWriter* const keep = &pack;
    if (!pack.Open(folder, kRecipe)) {
        return SetStage(Stage::kFailed, Problem::kCantWrite);
    }
    todo = LeftToDo(std::move(todo), pack.Index());
    pack.SetTotal(UpscalingStatus().total);
    if (todo.empty()) {
        return SetStage(Stage::kDone);
    }
    std::error_code error;
    const auto space = std::filesystem::space(folder, error);
    if (!error && space.available < UpscalingStatus().bytesNeeded + kSpareBytes) {
        return SetStage(Stage::kFailed, Problem::kNoSpace);
    }
    Span model;
    std::string why;
    if (!model.Load(overlay::ContentReadPath("../upscale/span.safetensors"), &why)) {
        std::fprintf(stderr, "frontline: upscale: %s\n", why.c_str());
        return SetStage(Stage::kFailed, Problem::kNoModel);
    }
    SetStage(Stage::kWorking);

    double texelsLeft = 0;
    for (const DiscTexture& t : todo) {
        texelsLeft += Texels(t);
    }
    const double texelsAll = texelsLeft;
    const auto start = std::chrono::steady_clock::now();
    static std::atomic<bool> cantWrite;  // (static: a block would copy it. One job runs at a time.)
    cantWrite = false;
    bool gpuFailed = false;
    dispatch_queue_t keeping = dispatch_queue_create(
        "frontline.upscale", dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INITIATED, 0));
    // Two batches at a time: one with the GPU, one with the processor.
    constexpr int kSlots = 2;
    dispatch_semaphore_t free = dispatch_semaphore_create(kSlots);
    id<MTLBuffer> in = nil, out[kSlots] = {};
    int slot = 0;

    for (size_t next = 0; next < todo.size() && !s_stop && !cantWrite && !gpuFailed;) {
        @autoreleasepool {
            // As many of the next ones as are this size and fit.
            const uint32_t width = todo[next].width, height = todo[next].height;
            auto batch = std::make_shared<Batch>();
            const uint32_t pixels = (width + 2 * kPad) * (height + 2 * kPad);
            size_t sameSize = next;
            while (sameSize < todo.size() && todo[sameSize].width == width && todo[sameSize].height == height) {
                sameSize++;
            }
            const uint32_t most = std::clamp(kBatchPixels / pixels, 2u, kMostPictures);
            const size_t first = next, last = std::min(sameSize, next + (width <= kTiny && height <= kTiny ? kMostTiny : most));
            __block std::vector<Prepared> prepared(last - first);
            const DiscTexture* textures = todo.data();
            dispatch_apply(last - first, DISPATCH_APPLY_AUTO, ^(size_t i) {
                prepared[i] = Prepare(textures[first + i]);
            });
            double texels = 0;
            for (Prepared& t : prepared) {
                const uint32_t needs = t.NeedsModel() + t.AlphaNeedsModel();
                if (batch->pictures + needs > most && needs != 0) {
                    break;  // (it goes with the next)
                }
                batch->color.push_back(t.NeedsModel() ? (int)batch->pictures++ : -1);
                batch->alpha.push_back(t.AlphaNeedsModel() ? (int)batch->pictures++ : -1);
                batch->keys.push_back(todo[next].key);
                texels += Texels(todo[next++]);
                batch->textures.push_back(std::move(t));
            }
            dispatch_semaphore_wait(free, DISPATCH_TIME_FOREVER);
            if (batch->pictures != 0) {
                // (The rest of a size's last batch is left as it was: the model is made for a number too.)
                const NSUInteger bytes = (NSUInteger)most * pixels * 3 * sizeof(float);
                if (in.length < bytes) {
                    in = [model.Device() newBufferWithLength:bytes options:MTLResourceStorageModeShared];
                }
                if (out[slot].length < bytes * kModelScale * kModelScale) {
                    out[slot] = [model.Device() newBufferWithLength:bytes * kModelScale * kModelScale
                                                            options:MTLResourceStorageModeShared];
                }
                float* pictures = static_cast<float*>(in.contents);
                Batch* b = batch.get();
                dispatch_apply(b->textures.size(), DISPATCH_APPLY_AUTO, ^(size_t i) {
                    if (b->color[i] >= 0) {
                        ColorInput(b->textures[i], pictures + (size_t)b->color[i] * pixels * 3);
                    }
                    if (b->alpha[i] >= 0) {
                        AlphaInput(b->textures[i], pictures + (size_t)b->alpha[i] * pixels * 3);
                    }
                });
                gpuFailed = in == nil || out[slot] == nil ||
                            !model.Run(most, width + 2 * kPad, height + 2 * kPad, in, out[slot]);
                batch->made = out[slot];
                slot = (slot + 1) % kSlots;
            }
            if (gpuFailed) {
                dispatch_semaphore_signal(free);
                break;
            }
            texelsLeft -= texels;
            const double left = texelsLeft;
            dispatch_async(keeping, ^{
                if (!cantWrite && !Keep(*batch, keep)) {
                    cantWrite = true;
                }
                if (!cantWrite) {
                    const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
                    std::lock_guard lock(s_lock);
                    s_status.done += batch->keys.size();
                    // (Not from the first few, which are small and wait for the model to be made.)
                    s_status.secondsLeft = texelsAll - left > texelsAll * 0.02 ? took * left / (texelsAll - left) : -1;
                }
                dispatch_semaphore_signal(free);
            });
        }
    }
    dispatch_sync(keeping, ^{});
    pack.Close();
    if (cantWrite) {
        const auto now = std::filesystem::space(folder, error);
        SetStage(Stage::kFailed, !error && now.available < kSpareBytes ? Problem::kNoSpace : Problem::kCantWrite);
    } else if (gpuFailed) {
        SetStage(Stage::kFailed, Problem::kNoModel);
    } else {
        SetStage(s_stop && UpscalingStatus().done != UpscalingStatus().total ? Stage::kPaused : Stage::kDone);
    }
}

}  // namespace

void StartUpscaling(const std::string& disc, const std::string& folder) {
    {
        std::lock_guard lock(s_lock);
        if (s_status.stage == Stage::kReading || s_status.stage == Stage::kWorking) {
            return;
        }
        s_status = {.stage = Stage::kReading};
    }
    if (s_thread.joinable()) {
        s_thread.join();
    }
    s_stop = false;
    s_thread = std::thread([disc, folder] {
        pthread_setname_np("frontline.upscale");
        pthread_set_qos_class_self_np(QOS_CLASS_USER_INITIATED, 0);
        @autoreleasepool {
            Work(disc, folder);
        }
    });
}

void StopUpscaling() {
    s_stop = true;
    if (s_thread.joinable()) {
        s_thread.join();
    }
}

Status UpscalingStatus() {
    std::lock_guard lock(s_lock);
    return s_status;
}

}  // namespace frontline::upscale
