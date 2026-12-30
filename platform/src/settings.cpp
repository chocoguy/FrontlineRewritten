// The run's settings: the picture (render resolution, widescreen, MSAA, draw
// distance, lighting and shadows) and Unfair AI. The app sets them from its
// setup screen before the game starts; environment variables override them,
// for headless runs. The field of view, Full Auto Springfield and the compass
// come from the app's Settings and can change while the game runs.

#include <TargetConditionals.h>
#include <sys/stat.h>

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "frontline/platform.h"
#include "frontline/hooks.h"
#include "os/os_internal.h"

namespace {

int g_lines = 480;
float g_aspect;
int g_msaa = 1;
float g_drawDistance = 1.0f;
bool g_correctedLighting, g_blobShadows;
bool g_fastSmoke = true;
bool g_bicubicTextures = true;
bool g_ambientOcclusion;
bool g_realisticSky = true;
bool g_realisticWater = true;
bool g_realisticEffects = true;
bool g_flashLights;
bool g_rayTracing;
bool g_hdr;
bool g_unfairAI;
bool g_mode1999;
// Degrees across at 4:3; the app's Settings change it while the game runs.
std::atomic<float> g_fieldOfView{70.0f};
// The app's Settings change it while the game runs too.
std::atomic<bool> g_fullAutoSpringfield{false};
// Slam fire (GPM7): the app's Settings, or the O key, change it while the game runs.
std::atomic<bool> g_slamFire{false};
// The carrot rifle (GPM8): the app's Settings; read as a stage starts.
std::atomic<bool> g_carrotRifle{false};
// FRONTLINE_TIME_OF_DAY's, or the level editor's while it runs.
std::atomic<int> g_timeOfDay{frontline::kTimeOfDayOriginal};
std::atomic<int> g_heldTimeOfDay{-1};  // the menus' (NativeChooseTime) or a saved level's (NativeHoldLevel); -1 none

// FRONTLINE_FOV=<degrees across>, or 0.
float FieldOfViewOverride() {
    static const float degrees = [] {
        const char* fov = std::getenv("FRONTLINE_FOV");
        return fov != nullptr ? (float)std::atof(fov) : 0.0f;
    }();
    return degrees;
}
bool g_overridden;

// FRONTLINE_FULL_AUTO=0|1: 0 off, 1 on, -1 when unset.
int FullAutoOverride() {
    static const int on = [] {
        const char* full = std::getenv("FRONTLINE_FULL_AUTO");
        return full != nullptr ? (std::atoi(full) != 0 ? 1 : 0) : -1;
    }();
    return on;
}

// FRONTLINE_SLAM_FIRE=0|1: 0 off, 1 on, -1 when unset.
int SlamFireOverride() {
    static const int on = [] {
        const char* slam = std::getenv("FRONTLINE_SLAM_FIRE");
        return slam != nullptr ? (std::atoi(slam) != 0 ? 1 : 0) : -1;
    }();
    return on;
}

// FRONTLINE_CARROT_RIFLE=0|1: 0 off, 1 on, -1 when unset.
int CarrotRifleOverride() {
    static const int on = [] {
        const char* carrot = std::getenv("FRONTLINE_CARROT_RIFLE");
        return carrot != nullptr ? (std::atoi(carrot) != 0 ? 1 : 0) : -1;
    }();
    return on;
}

// FRONTLINE_RESOLUTION, FRONTLINE_WIDESCREEN, FRONTLINE_MSAA,
// FRONTLINE_DRAW_DISTANCE, FRONTLINE_LIGHTING=original|corrected, FRONTLINE_SHADOWS=off|blob,
// FRONTLINE_TEXTURE_FILTER=bilinear|bicubic, FRONTLINE_AO=0|1,
// FRONTLINE_FLASH_LIGHTS=0|1, FRONTLINE_RAYS=0|1, FRONTLINE_HDR=0|1 (or split or show,
// render/hdr.h), FRONTLINE_SKY=original|realistic,
// FRONTLINE_WATER=original|realistic, FRONTLINE_EFFECTS=original|realistic,
// FRONTLINE_UNFAIR_AI=0|1, FRONTLINE_TIME_OF_DAY=original|day|night, FRONTLINE_1999=0|1,
// once, over whatever the app set.
void ApplyOverrides() {
    if (g_overridden) {
        return;
    }
    g_overridden = true;
    if (const char* lines = std::getenv("FRONTLINE_RESOLUTION")) {
        g_lines = std::atoi(lines);
    }
    if (const char* aspect = std::getenv("FRONTLINE_WIDESCREEN")) {
        float w = 0, h = 0;
        g_aspect = std::sscanf(aspect, "%f:%f", &w, &h) == 2 && h > 0 ? w / h : 0;
    }
    if (const char* msaa = std::getenv("FRONTLINE_MSAA")) {
        g_msaa = std::atoi(msaa);
    }
    if (const char* distance = std::getenv("FRONTLINE_DRAW_DISTANCE")) {
        g_drawDistance = (float)std::atof(distance);
    }
    if (const char* lighting = std::getenv("FRONTLINE_LIGHTING")) {
        g_correctedLighting = std::strcmp(lighting, "corrected") == 0;
    }
    if (const char* shadows = std::getenv("FRONTLINE_SHADOWS")) {
        g_blobShadows = std::strcmp(shadows, "blob") == 0;
    }
    if (const char* smoke = std::getenv("FRONTLINE_FAST_SMOKE")) {
        g_fastSmoke = std::atoi(smoke) != 0;
    }
    if (const char* flash = std::getenv("FRONTLINE_FLASH_LIGHTS")) {
        g_flashLights = std::atoi(flash) != 0;
    }
    if (const char* rays = std::getenv("FRONTLINE_RAYS")) {
        g_rayTracing = std::strcmp(rays, "0") != 0;
    }
    if (const char* hdr = std::getenv("FRONTLINE_HDR")) {
        g_hdr = std::strcmp(hdr, "0") != 0;
    }
    if (const char* ao = std::getenv("FRONTLINE_AO")) {
        g_ambientOcclusion = std::strcmp(ao, "0") != 0;
    }
    if (const char* sky = std::getenv("FRONTLINE_SKY")) {
        g_realisticSky = std::strcmp(sky, "original") != 0;
    }
    if (const char* water = std::getenv("FRONTLINE_WATER")) {
        g_realisticWater = std::strcmp(water, "original") != 0;
    }
    if (const char* effects = std::getenv("FRONTLINE_EFFECTS")) {
        g_realisticEffects = std::strcmp(effects, "original") != 0;
    }
    if (const char* filter = std::getenv("FRONTLINE_TEXTURE_FILTER")) {
        g_bicubicTextures = std::strcmp(filter, "bilinear") != 0;
    }
    if (const char* unfair = std::getenv("FRONTLINE_UNFAIR_AI")) {
        g_unfairAI = std::atoi(unfair) != 0;
    }
    if (const char* old = std::getenv("FRONTLINE_1999")) {
        g_mode1999 = std::strcmp(old, "0") != 0;
    }
    if (const char* time = std::getenv("FRONTLINE_TIME_OF_DAY")) {
        g_timeOfDay = std::strcmp(time, "night") == 0 ? frontline::kTimeOfDayNight
                      : std::strcmp(time, "day") == 0 ? frontline::kTimeOfDayDay
                                                      : frontline::kTimeOfDayOriginal;
    }
}

// The setup screen's settings, with the environment's over them.
bool Settled() {
    ApplyOverrides();
    return true;
}

// The same for what 1999 mode goes without, whatever was chosen for it.
bool Modern() { return Settled() && !g_mode1999; }

}  // namespace

void frontline::SetRenderLines(int lines) { g_lines = lines; }
void frontline::SetWidescreen(float aspect) { g_aspect = aspect; }
void frontline::SetMsaa(int samples) { g_msaa = samples; }
void frontline::SetDrawDistance(float times) { g_drawDistance = times; }
void frontline::SetTimeOfDay(int time) {
    ApplyOverrides();  // (so a later override doesn't undo the editor's choice)
    g_timeOfDay = time;
    g_heldTimeOfDay = -1;
}
int frontline::TimeOfDay() {
    if (const int held = g_heldTimeOfDay; held >= 0) {
        return held;
    }
    ApplyOverrides();
    return g_timeOfDay;
}
void frontline::SetCorrectedLighting(bool on) { g_correctedLighting = on; }
void frontline::SetBlobShadows(bool on) { g_blobShadows = on; }
void frontline::SetFastSmoke(bool on) { g_fastSmoke = on; }
void frontline::SetBicubicTextures(bool on) { g_bicubicTextures = on; }
void frontline::SetAmbientOcclusion(bool on) { g_ambientOcclusion = on; }
void frontline::SetRealisticSky(bool on) { g_realisticSky = on; }
void frontline::SetRealisticWater(bool on) { g_realisticWater = on; }
void frontline::SetRealisticEffects(bool on) { g_realisticEffects = on; }
void frontline::SetFlashLights(bool on) { g_flashLights = on; }
void frontline::SetRayTracing(bool on) { g_rayTracing = on; }
void frontline::SetHdr(bool on) { g_hdr = on; }
void frontline::SetUnfairAI(bool on) { g_unfairAI = on; }
void frontline::SetMode1999(bool on) { g_mode1999 = on; }

void frontline::SetFieldOfView(float degrees) { g_fieldOfView.store(degrees, std::memory_order_relaxed); }
void frontline::SetFullAutoSpringfield(bool on) { g_fullAutoSpringfield.store(on, std::memory_order_relaxed); }
void frontline::SetSlamFire(bool on) { g_slamFire.store(on, std::memory_order_relaxed); }
void frontline::SetCarrotRifle(bool on) { g_carrotRifle.store(on, std::memory_order_relaxed); }

bool frontline::Mode1999() { return Settled() && g_mode1999; }

bool frontline::FastSmoke() { return Settled() && g_fastSmoke; }

bool frontline::BicubicTextures() { return Modern() && g_bicubicTextures; }

bool frontline::AmbientOcclusion() { return Modern() && g_ambientOcclusion; }

bool frontline::RayTracing() { return Modern() && g_rayTracing && RayTracingSupported(); }

bool frontline::Hdr() { return Modern() && g_hdr; }

bool frontline::RealisticSky() { return Modern() && g_realisticSky; }

bool frontline::RealisticWater() { return Modern() && g_realisticWater; }

bool frontline::RealisticEffects() { return Modern() && g_realisticEffects; }

int frontline::MsaaSamples() { return Modern() && g_msaa >= 4 ? 4 : 1; }

// The lines on the 480-line screen at 4:3. In widescreen a level's 448 drawn
// lines fill the screen's height (NativeRenderWidth), so they are what the
// resolution's lines count. 1999 mode has half the console's: 320 x 224.
float frontline::RenderScale() {
    if (Mode1999()) {
        return 0.5f;
    }
    int screen = g_aspect > 4.0f / 3.0f ? 448 : 480;
    if (!Settled() || g_lines <= screen) {
        return 1.0f;
    }
    return (g_lines > 2160 ? 2160 : g_lines) / (float)screen;
}

// The aspect's width on the game's 448 drawn lines, to a multiple of 16 (the
// frame buffer's stride), between 4:3 and about 21:9. The display stretches
// those lines over the whole height, past the 16-line overscan bands the
// console leaves at the top and bottom of its 480.
extern "C" int NativeRenderWidth(void) {
    if (!Modern() || g_aspect <= 4.0f / 3.0f) {
        return 640;
    }
    int width = (int)std::lround(448 * g_aspect / 16) * 16;
    return width < 640 ? 640 : width > 1136 ? 1136 : width;
}

extern "C" float NativeBaseFov(void) {
    float degrees = FieldOfViewOverride() > 0 ? FieldOfViewOverride() : g_fieldOfView.load(std::memory_order_relaxed);
    return 0.5f * std::fmin(std::fmax(degrees, frontline::kMinFieldOfView), frontline::kMaxFieldOfView);
}

// (Ray tracing needs every light by itself at each pixel, and the flashes' lights
// to trace to: it has both on.)
extern "C" int NativeCorrectedLighting(void) {
    return Modern() && (g_correctedLighting || frontline::RayTracing()) ? 1 : 0;
}

extern "C" int NativeBlobShadows(void) { return Modern() && g_blobShadows ? 1 : 0; }

extern "C" int NativeFlashLights(void) { return Modern() && (g_flashLights || frontline::RayTracing()) ? 1 : 0; }

extern "C" int NativeRayTracing(void) { return frontline::RayTracing() ? 1 : 0; }

extern "C" int NativeMode1999(void) { return frontline::Mode1999() ? 1 : 0; }

extern "C" int NativeUnfairAI(void) { return Settled() && g_unfairAI ? 1 : 0; }

extern "C" int NativeFullAutoSpringfield(void) {
    return FullAutoOverride() >= 0 ? FullAutoOverride() : g_fullAutoSpringfield.load(std::memory_order_relaxed) ? 1 : 0;
}

extern "C" int NativeSlamFire(void) {
    return SlamFireOverride() >= 0 ? SlamFireOverride() : g_slamFire.load(std::memory_order_relaxed) ? 1 : 0;
}

extern "C" int NativeCarrotRifle(void) {
    return CarrotRifleOverride() >= 0 ? CarrotRifleOverride() : g_carrotRifle.load(std::memory_order_relaxed) ? 1 : 0;
}

// Enemy grenades (GP13) are parked for now: every enemy keeps the original
// grenade behavior, the blast radius is the original's and the danger
// indicator stays hidden. The code is kept (game/weapons/EnemyGrenades.cpp,
// grenade_indicator.cpp); return 1 here to bring it back.
extern "C" int NativeEnemyGrenades(void) { return 0; }

extern "C" const char* NativeCacheFolder(void) {
    static char folder[1024];
    if (folder[0] == 0) {
        const char* env = std::getenv("FRONTLINE_NAV_CACHE");
        const char* home = std::getenv("HOME");
        if (env != nullptr && env[0] != 0 && std::strcmp(env, "0") != 0 && std::strcmp(env, "1") != 0) {
            std::snprintf(folder, sizeof(folder), "%s", env);
        } else if (home != nullptr) {
#if TARGET_OS_OSX
            std::snprintf(folder, sizeof(folder), "%s/Library/Caches/FrontlineRewritten", home);
#else
            std::snprintf(folder, sizeof(folder), "%s/Library/Caches", home);
#endif
        } else {
            std::snprintf(folder, sizeof(folder), ".");
        }
        mkdir(folder, 0755);
    }
    return folder;
}

extern "C" float NativeDrawDistance(void) {
    if (!Modern() || !(g_drawDistance > 1.0f)) {
        return 1.0f;
    }
    return g_drawDistance < 4.0f ? g_drawDistance : 4.0f;
}

extern "C" void NativeHoldLevel(unsigned int mods, int time) {
    frontline::os::HoldMods(mods);
    g_heldTimeOfDay = time;
}
extern "C" int NativeTimeOfDay(void) { return frontline::TimeOfDay(); }
extern "C" void NativeChooseTime(int time) { g_heldTimeOfDay = time; }

void frontline::os::ResetLevelHold() {
    HoldMods(-1);
    g_heldTimeOfDay = -1;
}
