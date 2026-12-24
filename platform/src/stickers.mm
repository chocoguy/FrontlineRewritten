// The stickers' file for the level being played: see stickers_file.h.

#include "stickers_file.h"

#import <Foundation/Foundation.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "overlay.h"
#include "render/objects.h"

namespace frontline::stickers {
namespace {

File g_file;

}  // namespace

bool ReadFile(File& file, std::string& error) {
    file = File();
    const std::string path = overlay::ContentReadPath("stickers.json");
    if (path.empty()) {
        return true;
    }
    std::string text;
    @autoreleasepool {
        NSData* data = [NSData dataWithContentsOfFile:@(path.c_str())];
        if (data != nil) {
            text.assign(static_cast<const char*>(data.bytes), data.length);
        }
    }
    const bool good = Parse(text, file, error);
    error = good ? "" : path + ": " + error;
    return good;
}

const File& Current() { return g_file; }

std::string ImagePath(int image) {
    if (image < 0 || image >= (int)g_file.images.size()) {
        return "";
    }
    return overlay::ContentReadPath("../stickers/" + g_file.images[(size_t)image].name + ".png");
}

}  // namespace frontline::stickers

using namespace frontline::stickers;

extern "C" int NativeStickersLevelStart(void) {
    frontline::render::ForgetStickers();
    g_file = File();
    const char* wanted = std::getenv("FRONTLINE_STICKERS");
    if (wanted != nullptr && std::strcmp(wanted, "0") == 0) {
        return 0;
    }
    std::string error;
    if (!ReadFile(g_file, error)) {
        std::fprintf(stderr, "frontline: stickers: %s\n", error.c_str());
    }
    return !g_file.sets.empty();
}

extern "C" int NativeStickersFor(const NativeStickerWearer* wearer, NativeSticker* stickers, int max) {
    return Worn(g_file, *wearer, stickers, max);
}

extern "C" int NativeStickersNamed(const char* set, NativeSticker* stickers, int max) {
    const int number = SetNamed(g_file, set);
    return number >= 0 ? Wear(g_file, number, stickers, 0, max) : 0;
}

extern "C" const char* NativeStickerName(NativeSticker sticker) {
    static std::string s_name;
    const size_t image = (size_t)ImageOf(sticker), place = (size_t)PlaceOf(sticker);
    s_name = (image < g_file.images.size() ? g_file.images[image].name : "?") + "@" +
             (place < g_file.places.size() ? g_file.places[place].name : "?");
    return s_name.c_str();
}

extern "C" int NativeStickerPlaceOn(NativeSticker sticker, const char* body, NativeStickerPlace* place) {
    const Spot* spot = SpotOn(g_file, PlaceOf(sticker), body);
    if (spot == nullptr) {
        return 0;
    }
    place->joint = spot->joint.c_str();
    std::memcpy(place->at, spot->at, sizeof(place->at));
    std::memcpy(place->face, spot->face, sizeof(place->face));
    std::memcpy(place->up, spot->up, sizeof(place->up));
    std::memcpy(place->depth, spot->depth, sizeof(place->depth));
    place->stretch = spot->stretch;
    place->mirror = spot->mirror ? 1 : 0;
    place->panel = spot->panel.empty() ? nullptr : spot->panel.c_str();
    std::memcpy(place->cloth, spot->cloth, sizeof(place->cloth));
    return 1;
}

extern "C" int NativeLevelInsignia(int mission, int stage, const NativeInsigniaRecord** records) {
    static std::vector<NativeInsigniaRecord> s_records;
    s_records.clear();
    const std::string path = frontline::overlay::ReadPath(mission, stage);
    frontline::overlay::File file;
    std::string error;
    if (!g_file.sets.empty() && !path.empty() && frontline::overlay::Read(path, file, error)) {  // (its own reader logs errors)
        for (const auto& e : file.insignia) {
            NativeInsigniaRecord r = {};
            r.record = e.record;
            r.clone = e.clone ? 1 : 0;
            r.classCRC = e.classCRC;
            std::memcpy(r.at, e.at, sizeof(r.at));
            for (const std::string& name : e.wear) {
                const int set = SetNamed(g_file, name);
                if (set < 0) {
                    std::fprintf(stderr, "frontline: overlay %s: \"insignia\" record %d: no set \"%s\"; ignored\n", path.c_str(),
                                 e.record, name.c_str());
                    continue;
                }
                r.count = Wear(g_file, set, r.stickers, r.count, NATIVE_MAX_STICKERS);
            }
            s_records.push_back(r);
        }
    }
    *records = s_records.data();
    return (int)s_records.size();
}
