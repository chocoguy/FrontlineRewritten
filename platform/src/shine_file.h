// What shines (ROADMAP GR1): content/levels/shine.json, kept with the level overlays
// (overlay.h says where they're read from). The disc's textures don't say what is glass
// or metal, so this names those that are, by what's in them (render/replace.h ContentKey,
// the "hash" in build/textures/index.json). With ray tracing they mirror what's around
// them, faintly. Platform-internal; what draws it is render/rays.h.
//
//   {
//     "format": "frontline-shine", "version": 1,
//     "kinds": {
//       // All 0 to 1. How much of the light it mirrors: seen straight on, and at a
//       // glancing angle; how blurred; how much of its own color goes for that (glass
//       // all, or metal, whose picture has its shine painted in, none); and how much
//       // what's painted dark mirrors too, like the gaps in a gun.
//       "glass": { "share": 0.1, "rim": 0.8, "blur": 0.02, "cover": 1, "dark": 1 }
//     },
//     "textures": {
//       "0123456789abcdef": {
//         "what": "Station window",               // for people
//         "kind": "glass",
//         "share": 0.2,                           // instead of the kind's
//         "areas": [[0.1, 0.2, 0.4, 0.9]],        // only there: left, top, right, bottom, 0 to 1
//         "only": "gray",                         // of that only what's gray, not the wood
//         "always": [[0.7, 0, 1, 0.3]]            // but this whatever its color: a lens
//       }
//     }
//   }
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace frontline::shine {

struct Area {
    float x0, y0, x1, y1;
};

struct Look {
    float share = 0.05f, rim = 0.5f, blur = 0.1f, cover = 1.0f, dark = 1.0f;
};

// A look's numbers, by name.
struct Field {
    const char* name;
    float Look::* at;
};
constexpr int kNumFields = 5;
extern const Field kFields[kNumFields];

struct Texture {
    std::string what, kind;
    Look look;         // its kind's, but for
    unsigned own = 0;  // these fields of its own, a bit each
    std::vector<Area> areas;  // none: all of it
    std::vector<Area> always;
    bool gray = false;
    int order = 0;     // its place in the file, which goes by what the things are
};

struct File {
    std::map<std::string, Look> kinds;
    std::vector<std::string> kindOrder;
    std::map<uint64_t, Texture> textures;
};

// The file's text (shine_format.mm). False with `error` if it's not right.
bool Parse(const std::string& text, File& file, std::string& error);
// And back, as it was laid out.
std::string Format(const File& file);

// Has a texture look as its kind does, but for its own fields: after either changes.
void Resolve(const File& file, Texture& texture);

// How much each texel of a picture (RGBA8, width x height) shines, 0 to 255.
std::vector<uint8_t> MaskOf(const Texture& texture, const uint8_t* rgba, uint32_t width, uint32_t height);

// Whether two come to the same mask.
bool SameMask(const Texture& a, const Texture& b);

// The file, where it's read from and written to (overlay.h). False with `error`.
bool Read(File& file, std::string& error);
bool Write(const File& file, std::string& error);

// What the game draws by: the file as it was when first asked for (empty if there's none
// or it can't be read, which is said), or what was last taken over. On the game's thread.
const File& Current();
// The editor: draws by this instead from the next frame on. From any thread; the game
// takes it over with TakePreview, which says whether there was one, and what was before.
void Preview(const File& file);
bool TakePreview(File* before);

}  // namespace frontline::shine
