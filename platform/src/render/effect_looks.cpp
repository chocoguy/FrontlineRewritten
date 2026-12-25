// The effects' looks: see effect_looks.h.

#include "effect_looks.h"
#include "flashes.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <unordered_set>
#include <utility>

#include "frontline/scene.h"

namespace frontline::render {
namespace {

EffectLooks g_looks;
std::atomic<uint32_t> g_set;
std::atomic<bool> g_hide;    // (the editor's)
bool g_hidden;               // in the frame being drawn

std::mutex g_lock;  // of what follows
bool g_asked;
EffectLooks g_preview;
std::map<std::string, uint32_t> g_names;
std::map<uint32_t, uint32_t> g_seen;  // when each was last drawn, by the count of particle passes
uint32_t g_passes;

void Trace(uint32_t effect, bool look) {
    static const bool on = std::getenv("FRONTLINE_EFFECTS_TRACE") != nullptr;
    static std::unordered_set<uint32_t> seen;
    if (on && seen.insert(effect).second) {
        std::fprintf(stderr, "frontline: effect %08X: %s\n", effect, look ? "ours" : "the disc's");
    }
}

}  // namespace

float OverOf(const EffectLook& look) {
    if (look.over > 0.0f) {
        return look.over;
    }
    switch (look.kind) {
    case EffectKind::kFlash: return FlashLook().over;
    case EffectKind::kFireball: return 2.5f;
    case EffectKind::kFlame: return 1.6f;
    default: return 1.0f;
    }
}

uint32_t EffectId(const char* name) {
    uint32_t crc = ~0u;
    for (; *name != '\0'; name++) {
        crc ^= (uint8_t)*name;
        for (int bit = 0; bit < 8; bit++) {
            crc = crc >> 1 ^ ((crc & 1) != 0 ? 0xEDB88320u : 0u);
        }
    }
    return ~crc;
}

uint32_t PictureId(uint64_t hash) {
    char name[32];
    std::snprintf(name, sizeof(name), "picture %016llx", (unsigned long long)hash);
    NativeEffectNamed(name);
    return EffectId(name);
}

void SetEffectLooks(EffectLooks looks) {
    g_looks = std::move(looks);
    g_set++;
}
uint32_t EffectLooksSet() { return g_set; }

void PreviewEffectLooks(EffectLooks looks) {
    std::lock_guard lock(g_lock);
    g_preview = std::move(looks);
    g_asked = true;
}
void TakeEffectLooksPreview() {
    g_hidden = g_hide;
    std::lock_guard lock(g_lock);
    g_passes++;
    if (g_asked) {
        g_looks = std::move(g_preview);
        g_asked = false;
    }
}

void SetEffectsHidden(bool hidden) { g_hide = hidden; }
bool EffectsHidden() { return g_hide; }

std::map<std::string, uint32_t> EffectNames() {
    std::lock_guard lock(g_lock);
    return g_names;
}
std::map<uint32_t, uint32_t> EffectsSeen() {
    std::lock_guard lock(g_lock);
    std::map<uint32_t, uint32_t> ago;
    for (const auto& [effect, pass] : g_seen) {
        ago[effect] = g_passes - pass;
    }
    return ago;
}

const EffectLook* LookOf(uint32_t effect) {
    const auto found = g_looks.find(effect);
    const EffectLook* look = found != g_looks.end() ? &found->second : nullptr;
    Trace(effect, look != nullptr);
#ifdef FRONTLINE_EDITOR
    {
        std::lock_guard lock(g_lock);
        g_seen[effect] = g_passes;
    }
#endif
    return g_hidden ? nullptr : look;
}

}  // namespace frontline::render

extern "C" int NativeEffectNeedsFloor(unsigned effect) {
    using namespace frontline::render;
    const auto found = g_looks.find(effect);
    return found != g_looks.end() && found->second.ground > 0.0f ? 1 : 0;
}

extern "C" unsigned NativeEffectId(const char* name) { return frontline::render::EffectId(name); }

extern "C" void NativeEffectNamed(const char* name) {
    using namespace frontline::render;
    std::lock_guard lock(g_lock);
    g_names.emplace(name, EffectId(name));
}

extern "C" void NativeEffectsHide(int hide) { frontline::render::SetEffectsHidden(hide != 0); }
