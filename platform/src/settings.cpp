// The run's settings: Classic or Rewritten, and Rewritten's picture (render
// resolution, widescreen, high frame rate, MSAA, draw distance, renderer,
// lighting and shadows) and Unfair AI. The app sets them from its
// setup screen before the game starts; environment variables override them,
// for headless runs. Rewritten's field of view, Full Auto Springfield and Iron
// sights come from the app's Settings and can change while the game runs.

#include <TargetConditionals.h>
#include <sys/stat.h>

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "frontline/platform.h"
#include "native/hooks.h"

namespace {

int g_mode = NATIVE_MODE_CLASSIC;
int g_lines = 480;
float g_aspect;
bool g_highFrameRate;
int g_msaa = 1;
float g_drawDistance = 1.0f;
bool g_modernRenderer, g_correctedLighting, g_blobShadows;
bool g_fastSmoke = true;
bool g_bicubicTextures = true;
bool g_ambientOcclusion;
bool g_flashLights;
bool g_unfairAI;
// Degrees across at 4:3; the app's Settings change it while the game runs.
std::atomic<float> g_fieldOfView{70.0f};
// The app's Settings change it while the game runs too.
std::atomic<bool> g_fullAutoSpringfield{false};
// Rewritten aims down the guns' sights unless the app's Settings turn it off.
std::atomic<bool> g_ironSights{true};
// Rewritten regenerates the player's health unless the app's Settings turn
// it off.
std::atomic<bool> g_regenHealth{true};
// Rewritten shows the compass and its health meter unless the app's Settings
// hide them.
std::atomic<bool> g_showCompass{true};
// Rewritten arms every enemy with grenades (GP13) unless the app's Settings
// turn it off.
std::atomic<bool> g_enemyGrenades{true};
// Rewritten's enemies fight as squads (GP9) unless the app's Settings turn it
// off.
std::atomic<bool> g_squadAI{true};
// Rewritten's guns (GPM1-6 and the faster, semi-automatic guns) unless the
// app's Settings turn them off.
std::atomic<bool> g_rewrittenWeapons{true};
// Rewritten's picture is color graded outside D-Day (GR7, gx_grade.h) unless
// the app's Settings choose the original palette.
std::atomic<bool> g_colorPalette{true};
// The setup screen's, or the level editor's while it runs.
std::atomic<int> g_timeOfDay{frontline::kTimeOfDayOriginal};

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

// FRONTLINE_IRON_SIGHTS=0|1: 0 off, 1 on, -1 when unset.
int IronSightsOverride() {
    static const int on = [] {
        const char* sights = std::getenv("FRONTLINE_IRON_SIGHTS");
        return sights != nullptr ? (std::atoi(sights) != 0 ? 1 : 0) : -1;
    }();
    return on;
}

// FRONTLINE_COMPASS=0|1: 0 hidden, 1 shown, -1 when unset.
int CompassOverride() {
    static const int on = [] {
        const char* compass = std::getenv("FRONTLINE_COMPASS");
        return compass != nullptr ? (std::atoi(compass) != 0 ? 1 : 0) : -1;
    }();
    return on;
}

// FRONTLINE_REGEN_HEALTH=0|1: 0 off, 1 on, -1 when unset.
int RegenHealthOverride() {
    static const int on = [] {
        const char* regen = std::getenv("FRONTLINE_REGEN_HEALTH");
        return regen != nullptr ? (std::atoi(regen) != 0 ? 1 : 0) : -1;
    }();
    return on;
}

// FRONTLINE_ENEMY_GRENADES=0|1: 0 off, 1 on, -1 when unset.
int EnemyGrenadesOverride() {
    static const int on = [] {
        const char* grenades = std::getenv("FRONTLINE_ENEMY_GRENADES");
        return grenades != nullptr ? (std::atoi(grenades) != 0 ? 1 : 0) : -1;
    }();
    return on;
}

// FRONTLINE_REWRITTEN_WEAPONS=0|1: 0 off, 1 on, -1 when unset.
int RewrittenWeaponsOverride() {
    static const int on = [] {
        const char* weapons = std::getenv("FRONTLINE_REWRITTEN_WEAPONS");
        return weapons != nullptr ? (std::atoi(weapons) != 0 ? 1 : 0) : -1;
    }();
    return on;
}

// FRONTLINE_GRADE=0|1|split|alternate: 0 off, 1 on (split and alternate are
// on too: gx_metal.mm reads them), -1 when unset.
int ColorPaletteOverride() {
    static const int on = [] {
        const char* grade = std::getenv("FRONTLINE_GRADE");
        return grade != nullptr ? (std::strcmp(grade, "0") != 0 ? 1 : 0) : -1;
    }();
    return on;
}

// FRONTLINE_SQUAD_AI=0|1: 0 off, 1 on, -1 when unset.
int SquadAIOverride() {
    static const int on = [] {
        const char* squad = std::getenv("FRONTLINE_SQUAD_AI");
        return squad != nullptr ? (std::atoi(squad) != 0 ? 1 : 0) : -1;
    }();
    return on;
}

// FRONTLINE_MODE, FRONTLINE_RESOLUTION, FRONTLINE_WIDESCREEN, FRONTLINE_HFR,
// FRONTLINE_MSAA, FRONTLINE_DRAW_DISTANCE, FRONTLINE_RENDERER=gx|modern,
// FRONTLINE_LIGHTING=original|corrected, FRONTLINE_SHADOWS=off|blob,
// FRONTLINE_TEXTURE_FILTER=bilinear|bicubic, FRONTLINE_AO=0|1,
// FRONTLINE_FLASH_LIGHTS=0|1,
// FRONTLINE_UNFAIR_AI=0|1, FRONTLINE_TIME_OF_DAY=original|night, once,
// over whatever the app set.
void ApplyOverrides() {
    if (g_overridden) {
        return;
    }
    g_overridden = true;
    if (const char* mode = std::getenv("FRONTLINE_MODE")) {
        g_mode = std::strcmp(mode, "rewritten") == 0 ? NATIVE_MODE_REWRITTEN : NATIVE_MODE_CLASSIC;
    }
    if (const char* lines = std::getenv("FRONTLINE_RESOLUTION")) {
        g_lines = std::atoi(lines);
    }
    if (const char* aspect = std::getenv("FRONTLINE_WIDESCREEN")) {
        float w = 0, h = 0;
        g_aspect = std::sscanf(aspect, "%f:%f", &w, &h) == 2 && h > 0 ? w / h : 0;
    }
    if (const char* hfr = std::getenv("FRONTLINE_HFR")) {
        g_highFrameRate = std::atoi(hfr) != 0;
    }
    if (const char* msaa = std::getenv("FRONTLINE_MSAA")) {
        g_msaa = std::atoi(msaa);
    }
    if (const char* distance = std::getenv("FRONTLINE_DRAW_DISTANCE")) {
        g_drawDistance = (float)std::atof(distance);
    }
    if (const char* renderer = std::getenv("FRONTLINE_RENDERER")) {
        g_modernRenderer = std::strcmp(renderer, "modern") == 0;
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
    if (const char* ao = std::getenv("FRONTLINE_AO")) {
        g_ambientOcclusion = std::strcmp(ao, "0") != 0;
    }
    if (const char* filter = std::getenv("FRONTLINE_TEXTURE_FILTER")) {
        g_bicubicTextures = std::strcmp(filter, "bilinear") != 0;
    }
    if (const char* unfair = std::getenv("FRONTLINE_UNFAIR_AI")) {
        g_unfairAI = std::atoi(unfair) != 0;
    }
    if (const char* time = std::getenv("FRONTLINE_TIME_OF_DAY")) {
        g_timeOfDay = std::strcmp(time, "night") == 0 ? frontline::kTimeOfDayNight : frontline::kTimeOfDayOriginal;
    }
}

bool Rewritten() {
    ApplyOverrides();
    return g_mode == NATIVE_MODE_REWRITTEN;
}

}  // namespace

void frontline::SetGameMode(int mode) { g_mode = mode; }
void frontline::SetRenderLines(int lines) { g_lines = lines; }
void frontline::SetWidescreen(float aspect) { g_aspect = aspect; }
void frontline::SetHighFrameRate(bool on) { g_highFrameRate = on; }
void frontline::SetMsaa(int samples) { g_msaa = samples; }
void frontline::SetDrawDistance(float times) { g_drawDistance = times; }
void frontline::SetTimeOfDay(int time) {
    ApplyOverrides();  // (so a later override doesn't undo the editor's choice)
    g_timeOfDay = time;
}
int frontline::TimeOfDay() {
    ApplyOverrides();
    return g_timeOfDay;
}
void frontline::SetModernRenderer(bool on) { g_modernRenderer = on; }
void frontline::SetCorrectedLighting(bool on) { g_correctedLighting = on; }
void frontline::SetBlobShadows(bool on) { g_blobShadows = on; }
void frontline::SetFastSmoke(bool on) { g_fastSmoke = on; }
void frontline::SetBicubicTextures(bool on) { g_bicubicTextures = on; }
void frontline::SetAmbientOcclusion(bool on) { g_ambientOcclusion = on; }
void frontline::SetFlashLights(bool on) { g_flashLights = on; }
void frontline::SetUnfairAI(bool on) { g_unfairAI = on; }

void frontline::SetFieldOfView(float degrees) { g_fieldOfView.store(degrees, std::memory_order_relaxed); }
void frontline::SetFullAutoSpringfield(bool on) { g_fullAutoSpringfield.store(on, std::memory_order_relaxed); }
void frontline::SetIronSights(bool on) { g_ironSights.store(on, std::memory_order_relaxed); }
void frontline::SetRegenHealth(bool on) { g_regenHealth.store(on, std::memory_order_relaxed); }
void frontline::SetShowCompass(bool on) { g_showCompass.store(on, std::memory_order_relaxed); }
void frontline::SetEnemyGrenades(bool on) { g_enemyGrenades.store(on, std::memory_order_relaxed); }
void frontline::SetSquadAI(bool on) { g_squadAI.store(on, std::memory_order_relaxed); }
void frontline::SetRewrittenWeapons(bool on) { g_rewrittenWeapons.store(on, std::memory_order_relaxed); }
void frontline::SetColorPalette(bool vivid) { g_colorPalette.store(vivid, std::memory_order_relaxed); }

bool frontline::ColorPalette() {
    if (!Rewritten()) {
        return false;
    }
    return ColorPaletteOverride() >= 0 ? ColorPaletteOverride() != 0 : g_colorPalette.load(std::memory_order_relaxed);
}

// The Modern renderer draws as the game does, at 60: it has no recorded
// frames to draw between the game's.
bool frontline::HighFrameRate() { return Rewritten() && g_highFrameRate && NativeModernRender() == 0; }

bool frontline::FastSmoke() { return Rewritten() && g_fastSmoke; }

bool frontline::BicubicTextures() { return Rewritten() && g_bicubicTextures; }

// The high frame rate only records frames, and the occlusion isn't recorded.
bool frontline::AmbientOcclusion() { return Rewritten() && g_ambientOcclusion && !HighFrameRate(); }

int frontline::MsaaSamples() { return Rewritten() && g_msaa >= 4 ? 4 : 1; }

float frontline::RenderScale() {
    if (!Rewritten() || g_lines <= 480) {
        return 1.0f;
    }
    return (g_lines > 2160 ? 2160 : g_lines) / 480.0f;
}

extern "C" int NativeGameMode(void) { return Rewritten() ? NATIVE_MODE_REWRITTEN : NATIVE_MODE_CLASSIC; }

// The aspect's width on the 480-line screen, to a multiple of 16 (the frame
// buffer's stride), between 4:3 and about 21:9.
extern "C" int NativeRenderWidth(void) {
    if (!Rewritten() || g_aspect <= 4.0f / 3.0f) {
        return 640;
    }
    int width = (int)std::lround(480 * g_aspect / 16) * 16;
    return width < 640 ? 640 : width > 1136 ? 1136 : width;
}

extern "C" int NativeHighFrameRate(void) { return frontline::HighFrameRate() ? 1 : 0; }

extern "C" float NativeBaseFov(void) {
    if (!Rewritten()) {
        return 35.0f;
    }
    float degrees = FieldOfViewOverride() > 0 ? FieldOfViewOverride() : g_fieldOfView.load(std::memory_order_relaxed);
    return 0.5f * std::fmin(std::fmax(degrees, frontline::kMinFieldOfView), frontline::kMaxFieldOfView);
}

extern "C" int NativeModernRender(void) { return Rewritten() && g_modernRenderer ? 1 : 0; }

extern "C" int NativeCorrectedLighting(void) { return NativeModernRender() != 0 && g_correctedLighting ? 1 : 0; }

extern "C" int NativeBlobShadows(void) { return Rewritten() && g_blobShadows ? 1 : 0; }

extern "C" int NativeFlashLights(void) { return Rewritten() && g_flashLights ? 1 : 0; }

extern "C" int NativeUnfairAI(void) { return Rewritten() && g_unfairAI ? 1 : 0; }

extern "C" int NativeFullAutoSpringfield(void) {
    if (!Rewritten()) {
        return 0;
    }
    return FullAutoOverride() >= 0 ? FullAutoOverride() : g_fullAutoSpringfield.load(std::memory_order_relaxed) ? 1 : 0;
}

extern "C" int NativeIronSights(void) {
    if (!Rewritten()) {
        return 0;
    }
    return IronSightsOverride() >= 0 ? IronSightsOverride() : g_ironSights.load(std::memory_order_relaxed) ? 1 : 0;
}

extern "C" int NativeRegenHealth(void) {
    if (!Rewritten()) {
        return 0;
    }
    return RegenHealthOverride() >= 0 ? RegenHealthOverride() : g_regenHealth.load(std::memory_order_relaxed) ? 1 : 0;
}

extern "C" int NativeShowCompass(void) {
    if (!Rewritten()) {
        return 1;
    }
    return CompassOverride() >= 0 ? CompassOverride() : g_showCompass.load(std::memory_order_relaxed) ? 1 : 0;
}

extern "C" int NativeEnemyGrenades(void) {
    if (!Rewritten()) {
        return 0;
    }
    return EnemyGrenadesOverride() >= 0 ? EnemyGrenadesOverride()
                                        : g_enemyGrenades.load(std::memory_order_relaxed) ? 1 : 0;
}

extern "C" int NativeSquadAI(void) {
    if (!Rewritten()) {
        return 0;
    }
    return SquadAIOverride() >= 0 ? SquadAIOverride() : g_squadAI.load(std::memory_order_relaxed) ? 1 : 0;
}

extern "C" int NativeRewrittenWeapons(void) {
    if (!Rewritten()) {
        return 0;
    }
    return RewrittenWeaponsOverride() >= 0 ? RewrittenWeaponsOverride()
                                           : g_rewrittenWeapons.load(std::memory_order_relaxed) ? 1 : 0;
}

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
    if (!Rewritten() || !(g_drawDistance > 1.0f)) {
        return 1.0f;
    }
    return g_drawDistance < 4.0f ? g_drawDistance : 4.0f;
}
