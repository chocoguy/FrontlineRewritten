// Drawing the muzzle flashes (flashes.h).

#include "flashes.h"

#import <Metal/Metal.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <utility>

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "effect_looks.h"
#include "frontline/scene.h"
#include "perf.h"
#include "outputs.h"
#include "scene_gpu.h"
#undef BOOL

namespace frontline::render {
namespace {

// Half a flash's least width in the scene, over its distance.
constexpr float kLeastSize = 0.0035f;

std::vector<FlashLook> g_looks;
std::mutex g_previewLock;  // of these two
std::vector<FlashLook> g_preview;
bool g_asked;
std::vector<NativeShot> g_shots;  // given for the view being drawn

const FlashLook* LookOfGun(int gun) {
    if (EffectsHidden()) {
        return nullptr;
    }
    const FlashLook* others = nullptr;
    for (const FlashLook& look : g_looks) {
        if (std::find(look.guns.begin(), look.guns.end(), gun) != look.guns.end()) {
            return &look;
        }
        others = look.guns.empty() ? &look : others;
    }
    return others;
}

// How much weaker a shot's flash is, 0 to 1. (By the shot's own number, stirred,
// so that a shape doesn't always come as strong.)
float WeakerBy(const FlashLook& look, float shot) { return look.vary * (1.0f - std::fmod(shot * 977.0f, 1.0f)); }

void Fill(float (&to)[4], float a, float b, float c = 0.0f, float d = 0.0f) { to[0] = a, to[1] = b, to[2] = c, to[3] = d; }

}  // namespace

void SetFlashLooks(std::vector<FlashLook> looks) { g_looks = std::move(looks); }

void PreviewFlashLooks(std::vector<FlashLook> looks) {
    std::lock_guard lock(g_previewLock);
    g_preview = std::move(looks);
    g_asked = true;
}
void TakeFlashLooksPreview() {
    std::lock_guard lock(g_previewLock);
    if (g_asked) {
        g_looks = std::move(g_preview);
        g_asked = false;
    }
}

bool PlaceShot(const FlashLook& look, const NativeShot& shot, const float view[3][4], ShotUniforms* to) {
    const float age = shot.age / std::max(look.frames, 1.0f);
    if (age >= 1.0f) {
        return false;
    }
    float eye[3], way[3];
    for (int r = 0; r < 3; r++) {
        eye[r] = view[r][3], way[r] = 0.0f;
        for (int c = 0; c < 3; c++) {
            eye[r] += view[r][c] * shot.muzzle[c], way[r] += view[r][c] * shot.barrel[c];
        }
    }
    const float length = std::hypot(way[0], way[1], way[2]);
    for (float& w : way) {
        w /= std::max(length, 1e-6f);  // (none: a flash without a way, round)
    }
    const float weaker = WeakerBy(look, shot.shot);
    const float side = std::hypot(way[0], way[1]);
    // (Far off it glares: never too small to see who's firing.)
    const float size = std::max(look.world * (1.0f - 0.5f * weaker), kLeastSize * std::hypot(eye[0], eye[1], eye[2]));
    // Its middle's ahead of the muzzle, the more so the longer it's seen to be.
    const float ahead = look.ahead + 0.5f * look.jet * size;
    float distance = 0.0f;
    for (int i = 0; i < 3; i++) {
        eye[i] += way[i] * ahead;
        distance += eye[i] * eye[i];
    }
    distance = std::sqrt(distance);
    // Nearer the camera, and as much smaller, so that it looks the same but the
    // gun, or a wall beside it, doesn't cut it in two; not if it points away, when
    // the gun's in front of it.
    // (A blast's is on the ground, which would.)
    const float nearer = length > 0.0f ? 0.6f * (1.0f - std::max(-way[2], 0.0f)) : 1.3f;
    const float pull = 1.0f - std::min(nearer * size / std::max(distance, 1e-3f), 0.5f);
    std::memcpy(to->proj, g_view.projection, sizeof(g_view.projection));
    std::memcpy(to->fog, g_view.fog, sizeof(to->fog));
    std::memcpy(to->fogColor, g_view.fogColor, sizeof(to->fogColor));
    Fill(to->at, eye[0] * pull, eye[1] * pull, eye[2] * pull, size * pull);
    Fill(to->along, side > 1e-3f ? way[0] / side : 1.0f, side > 1e-3f ? way[1] / side : 0.0f, side, look.jet);
    Fill(to->shot, age, shot.shot, -ahead / (std::max(size, 1e-3f) * (1.0f + look.jet)));
    Fill(to->shape, look.core, look.tongues, look.reach, look.ball);
    Fill(to->look, look.light * (1.0f - weaker), look.smoke, FloatPicture() ? look.over : 0.0f);
    std::memcpy(to->tint, look.tint, sizeof(look.tint));
    if (eye[2] >= 0.0f) {
        return false;
    }
    static const bool trace = std::getenv("FRONTLINE_EFFECTS_TRACE") != nullptr;
    if (trace && shot.age < 1.0f) {
        const float* p = to->proj;
        std::fprintf(stderr, "[flash] frame %u: gun %d, %.1f m off at %.2f %.2f, %.0f%% from the side\n", FrameNumber(), shot.gun,
                     (double)-eye[2], (double)(p[1] * eye[0] / -eye[2]), (double)(p[3] * eye[1] / -eye[2]), (double)(100.0f * side));
    }
    return true;
}

void TakeShots(const float view[3][4], std::vector<ShotUniforms>& to) {
    to.clear();
    for (const NativeShot& shot : g_shots) {
        const FlashLook* look = LookOfGun(shot.gun);
        ShotUniforms u = {};
        if (look != nullptr && PlaceShot(*look, shot, view, &u)) {
            to.push_back(u);
        }
    }
    g_shots.clear();
    std::sort(to.begin(), to.end(), [](const ShotUniforms& a, const ShotUniforms& b) { return a.at[2] < b.at[2]; });
}

}  // namespace frontline::render

using namespace frontline::render;

extern "C" int NativeFlashOurs(int gun) { return LookOfGun(gun) != nullptr ? 1 : 0; }

extern "C" float NativeFlashAhead(int gun) {
    const FlashLook* look = LookOfGun(gun);
    return look != nullptr ? look->ahead : 0.0f;
}

extern "C" void NativeShotAdd(const NativeShot* shot) { g_shots.push_back(*shot); }

extern "C" int NativeShotsWaiting(void) { return !g_shots.empty(); }

extern "C" void NativeFlashDraw(const NativeFlash* flash, const float view[3][4]) {
    const FlashLook* look = LookOfGun(flash->gun);
    MTLViewport viewport = {};
    MTLScissorRect scissor = {};
    const float age = look != nullptr ? flash->age / std::max(look->frames, 1.0f) : 1.0f;
    if (age >= 1.0f || InOtherView() || !ViewRect(&viewport, &scissor)) {
        return;
    }
    const uint64_t start = PartStart();
    FlashUniforms u = {};
    std::memcpy(u.view, view, sizeof(u.view));
    std::memcpy(u.proj, g_view.projection, sizeof(g_view.projection));
    const float weaker = WeakerBy(*look, flash->shot);
    const float size = look->size * (1.0f - 0.5f * weaker);
    const float at[4] = {flash->x, flash->y, flash->halfWidth * size, flash->halfHeight * size};
    const float shot[4] = {age, flash->shot};
    const float shape[4] = {look->core, look->tongues, look->reach, look->ball};
    const float light[4] = {look->light * (1.0f - weaker), look->smoke, FloatPicture() ? look->over : 0.0f};
    std::memcpy(u.at, at, sizeof(u.at));
    std::memcpy(u.shot, shot, sizeof(u.shot));
    std::memcpy(u.shape, shape, sizeof(u.shape));
    std::memcpy(u.look, light, sizeof(u.look));
    std::memcpy(u.tint, look->tint, sizeof(look->tint));
    PipelineKey key;
    key.blend = Blend::kGlow;
    id<MTLRenderCommandEncoder> e = OpenPicture(For::kFlash);
    [e setRenderPipelineState:ScenePipeline(key, @"flash_vertex", @"flash_fragment")];
    [e setDepthStencilState:DepthState(false, false)];
    [e setCullMode:MTLCullModeNone];
    [e setViewport:viewport];
    [e setScissorRect:scissor];
    [e setVertexBytes:&u length:sizeof(u) atIndex:0];
    [e setFragmentBytes:&u length:sizeof(u) atIndex:0];
    [e drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
    PerfDrew(2);
    PartEnd(NATIVE_PART_FLASH, start);
}
