// Which of the disc's particle effects the GPU draws its own way (ROADMAP
// GR11), and how. The game goes on making and moving the particles; a look only
// changes what's drawn where one is. An effect without a look has the disc's
// picture.
//
// Every stage has the same 243 effects, each with a name, whose CRC-32 is its
// id (NativeEmitter::effect). Those a level has standing in it (chimneys,
// wrecks) aren't among them: their id is 0, and they're known by their picture,
// as if they were named "picture <its hash in the texture dump's index.json>".
//
// FRONTLINE_EFFECTS_TRACE=1: a line for each effect as it's first drawn, and for
// every shot's flash in the scene: its gun (-1: an effect's), how far off and
// where on the screen (-1 to 1) it is.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <unordered_map>

namespace frontline::render {

// What it's drawn as.
enum class EffectKind : uint8_t { kFlash, kFireball, kFlame, kSmoke, kPuff, kDirt, kSplash, kChunks };
constexpr int kNumEffectKinds = 8;

struct EffectLook {
    EffectKind kind = EffectKind::kSmoke;
    // Times the disc's (a size of 0: it isn't drawn):
    float size = 1.0f;
    float light = 1.0f;  // how bright its fire is
    float cover = 1.0f;  // how much it hides
    float tint[3] = {1.0f, 1.0f, 1.0f};
    // It fades out over this much above the ground, so that it doesn't end in a
    // line on it (meters; 0: it doesn't).
    float ground = 0.0f;
    float share = 1.0f;   // how many of the disc's particles are drawn, 0 to 1
    float most = 0.0f;    // and no more than about this many at a time (0: any number)
    float burst = 0.0f;   // how much of its way they fly at once, 0 (evenly, as the disc's) to 1
    float frames = 2.0f;  // how long a flash lasts, at 60 a second
    float flash = 0.0f;   // half the width of a flash it goes off with, in meters (0: none)
    float spray = 0.0f;   // dirt and water: 1 for loose bits of it, not a column
    float own = 0.0f;     // how much of its color is the disc's (0: all the tint, 1: none)
    float over = 0.0f;    // with HDR, how many times white its hottest fire is (0: its kind's)
};

// `over`, or its kind's.
float OverOf(const EffectLook& look);

using EffectLooks = std::unordered_map<uint32_t, EffectLook>;  // by id

uint32_t EffectId(const char* name);

// All of them from now on (none: the disc's), and one's, or null. The game
// thread's.
void SetEffectLooks(EffectLooks looks);
const EffectLook* LookOf(uint32_t effect);
uint32_t PictureId(uint64_t hash);  // one standing in a level, by its picture's

// For the editor's Effects section (any thread):
// How many times they've been set, to know when a stage has read the file again.
uint32_t EffectLooksSet();
// Has the game use these from its next frame on.
void PreviewEffectLooks(EffectLooks looks);
void TakeEffectLooksPreview();  // (the game thread, as it begins the particles)
// Shows the disc's effects and flashes instead, to compare.
void SetEffectsHidden(bool hidden);
bool EffectsHidden();
// Every effect there is, by name (once a stage has loaded), and how many frames
// ago each was last drawn, for those that were.
std::map<std::string, uint32_t> EffectNames();
std::map<uint32_t, uint32_t> EffectsSeen();

// Their shaders, compiled after the scene's, the noise's and the flash's. (The
// sheets fireballs and smoke are drawn from: effect_sheets.h.)
extern const char kLookShaderSource[];

}  // namespace frontline::render
