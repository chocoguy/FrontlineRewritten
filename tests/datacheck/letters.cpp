// The game's text in EB Garamond, in the room it had in the disc's fonts: the
// sizes are worked out by the game's own rules (NativeLettersLike, Fit).

#include "letters.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "check.h"
#include "types.h"
#include "ea/sys/font.h"
#include "ea/sys/fontdraw.h"
#include "frontline/letters.h"

namespace {

// The smallest a line may get, of its size and width: below it, it would stand
// out among the lines around it. Every string is tried in every font, which is
// more than the game does: the smallest are short words in capitals.
constexpr float kSmallest = 0.75f;

uint32_t Word(const std::vector<uint8_t>& file, size_t at) {
    return at + 4 > file.size() ? 0 : file[at] << 24 | file[at + 1] << 16 | file[at + 2] << 8 | file[at + 3];
}

void Add(const char* text, size_t most, LettersStats& stats) {
    std::string s(text, strnlen(text, most));
    // (A line at a time, as it's drawn. The scripts' placeholders,
    // as one letter over and over, aren't.)
    size_t start = 0;
    while (start < s.size() && s.find("DoNotTranslate") == std::string::npos &&
           s.find("Undefined Local") == std::string::npos) {
        const size_t end = std::min(s.find_first_of("\r\n~", start), s.size());
        const std::string line = s.substr(start, end - start);
        if (line.size() > 1 && line.find_first_not_of(line[0]) != std::string::npos) {
            stats.strings.insert(line);
        }
        start = end + 1;
    }
}

}  // namespace

void AddLettersFont(std::string name, const std::vector<uint8_t>& file, LettersStats& stats) {
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return std::tolower(c); });
    // (Players never see the first, and the second is only for the ammo's numbers.)
    if (name.find("debugfont") == std::string::npos && name.find("comicfont") == std::string::npos) {
        stats.fonts.insert(file);
    }
}

void AddScreenStrings(const std::vector<uint8_t>& file, LettersStats& stats) {
    // UISScrData_t: numStrings and strings (UISString_t: ?, maxLength, text).
    const uint32_t count = Word(file, 8), strings = Word(file, 12);
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t most = Word(file, strings + i * 12 + 4), text = Word(file, strings + i * 12 + 8);
        if (text + most < file.size()) {
            Add(reinterpret_cast<const char*>(file.data()) + text, most, stats);
        }
    }
}

void AddMessageStrings(const std::vector<uint8_t>& text, const std::vector<uint8_t>& index, LettersStats& stats) {
    const size_t count = index.size() < 2 ? 0 : index[0] | index[1] << 8;
    size_t at = 0;
    for (size_t i = 0; i < count && 3 + 2 * i < index.size(); i++) {
        const size_t gap = index[2 + 2 * i], length = index[3 + 2 * i];
        if (at + length < text.size() && !(i >= 0x301 && i <= 0x350)) {  // (not the memory card's)
            Add(reinterpret_cast<const char*>(text.data()) + at, length, stats);
        }
        at += length + gap + 1;
    }
}

bool CheckLetters(const LettersStats& stats) {
    CHECK(NativeLettersReady(), "no EB Garamond (content/fonts)");
    CHECK(!stats.fonts.empty() && stats.strings.size() > 500, "%zu fonts, %zu strings", stats.fonts.size(),
          stats.strings.size());
    long lines = 0, narrowed = 0, smaller = 0;
    float least = 1;
    std::string leastLine;
    for (const std::vector<uint8_t>& file : stats.fonts) {
        FONT* font = (FONT*)ArenaCopy(file);
        CHECK(FontFromBigEndian(font), "magic %.4s", (char*)file.data());
        font->scaleX = font->scaleY = 1;
        float capital, small;
        FONT_getrecta(font, "H", nullptr, nullptr, nullptr, &capital);
        FONT_getrecta(font, "x", nullptr, nullptr, nullptr, &small);
        float narrow, wide;
        FONT_getrecta(font, "MiiiiiiiiiiiM", nullptr, nullptr, &narrow, nullptr);
        FONT_getrecta(font, "MMMMMMMMMMMMM", nullptr, nullptr, &wide, nullptr);
        const NativeLetters look = NativeLettersLike(capital, small, narrow > 0.98f * wide);
        const float spare = look.scene ? NATIVE_LETTERS_SPARE_SCENE : NATIVE_LETTERS_SPARE;
        CHECK(look.em > 5 && look.em < 80, "size %f for capitals %f high", look.em, capital);
        for (const std::string& s : stats.strings) {
            float room;
            FONT_getrecta(font, s.c_str(), nullptr, nullptr, &room, nullptr);
            const NativeLetters fitted = NativeLettersFit(look, s.c_str(), room);
            const float width = NativeLettersWidth(&fitted, s.c_str());
            CHECK(s.size() <= 2 || width <= room * spare + 1.01f, "\"%s\" is %f wide in the room of %f", s.c_str(), width, room);
            const float of = fitted.em / look.em * fitted.narrow;
            if (of < least) {
                least = of;
                leastLine = s + "\" (capitals " + std::to_string((int)capital) + " high)";
            }
            lines++;
            narrowed += fitted.narrow < 1;
            smaller += fitted.em < look.em;
        }
    }
    std::printf("letters: %zu strings in %zu fonts: %.1f%% narrowed, %.1f%% made smaller; the most, to %.0f%%: \"%s\n",
                stats.strings.size(), stats.fonts.size(), 100.0 * narrowed / lines, 100.0 * smaller / lines,
                100 * least, leastLine.c_str());
    CHECK(least >= kSmallest, "\"%s is drawn at %.2f of its size", leastLine.c_str(), least);
    return true;
}
