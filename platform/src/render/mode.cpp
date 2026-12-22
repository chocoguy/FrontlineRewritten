// Which renderer draws what (mode.h).

#include "mode.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace frontline::render {
namespace {

// The parts the scene renderer can draw so far.
constexpr uint32_t kBuilt =
    1u << NATIVE_PART_WORLD | 1u << NATIVE_PART_PROPS | 1u << NATIVE_PART_CHARACTERS | 1u << NATIVE_PART_WEAPON |
    1u << NATIVE_PART_PARTICLES;

constexpr const char* kNames[NATIVE_PART_COUNT] = {"sky",    "world",     "props",   "characters", "weapon", "shadows",
                                                   "decals", "particles", "tracers", "flash",      "2d",     "movies"};
constexpr uint32_t kTurn = 300;  // frames

enum class Mode { kOld, kScene, kVerify, kAlternate };

struct Settings {
    Mode mode = Mode::kScene;
    uint32_t parts = kBuilt;
    float nudge = 0.0f;
    bool nudgeInWorld = false;
    uint32_t freezeAt = 0;  // the frame; 0: never

    Settings() {
        if (const char* mode_ = std::getenv("FRONTLINE_RENDER")) {
            static constexpr const char* kModes[] = {"old", "scene", "verify", "alternate"};
            bool known = false;
            for (int i = 0; i < 4; i++) {
                if (std::strcmp(mode_, kModes[i]) == 0) {
                    mode = (Mode)i;
                    known = true;
                }
            }
            if (!known) {
                std::fprintf(stderr, "[scene] FRONTLINE_RENDER=%s isn't old, scene, verify or alternate\n", mode_);
            }
        }
        if (const char* list = std::getenv("FRONTLINE_SCENE_PARTS")) {
            parts = Parse(list) & kBuilt;
        }
        if (const char* seconds = std::getenv("FRONTLINE_FREEZE_AT")) {
            freezeAt = (uint32_t)(std::atof(seconds) * 60.0);
        }
        if (const char* steps = std::getenv("FRONTLINE_VERIFY_NUDGE")) {
            nudge = (float)std::atof(steps);
            nudgeInWorld = std::strchr(steps, 'w') != nullptr;
        }
    }

    static uint32_t Parse(const char* list) {
        uint32_t parts = 0;
        while (*list != '\0') {
            const size_t length = std::strcspn(list, ",");
            bool known = length == 0;
            for (int p = 0; p < NATIVE_PART_COUNT; p++) {
                if (std::strlen(kNames[p]) == length && std::strncmp(list, kNames[p], length) == 0) {
                    parts |= 1u << p;
                    known = true;
                }
            }
            if (!known) {
                std::fprintf(stderr, "[scene] FRONTLINE_SCENE_PARTS: no part called %.*s\n", (int)length, list);
            }
            list += length + (list[length] == ',' ? 1 : 0);
        }
        return parts;
    }
};

const Settings& Get() {
    static const Settings settings;
    return settings;
}

bool g_oldTurn;  // alternate: the GX path draws everything now
uint32_t g_frame;

}  // namespace

bool Verifying() { return Get().mode == Mode::kVerify; }

bool SceneDraws(int part) {
    const Settings& s = Get();
    return s.mode != Mode::kOld && !g_oldTurn && (s.parts & (1u << part)) != 0;
}

bool OldDraws(int part) { return Verifying() || !SceneDraws(part); }

void FrameStarts(uint32_t frame) {
    g_frame = frame;
    if (Get().mode != Mode::kAlternate) {
        return;
    }
    const bool old = (frame / kTurn) % 2 == 0;
    if (old != g_oldTurn) {
        g_oldTurn = old;
        std::fprintf(stderr, "[scene] %s from frame %u\n", old ? "old" : "scene", frame);
    }
}

bool Frozen() { return Get().freezeAt != 0 && g_frame >= Get().freezeAt; }

float VerifyNudge() { return Verifying() ? Get().nudge : 0.0f; }

bool VerifyNudgeInWorld() { return Get().nudgeInWorld; }

}  // namespace frontline::render

extern "C" int NativePartBy(int part) {
    using namespace frontline::render;
    return (SceneDraws(part) ? NATIVE_BY_SCENE : 0) | (OldDraws(part) ? NATIVE_BY_OLD : 0);
}
