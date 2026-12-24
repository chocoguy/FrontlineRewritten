#pragma once

#include <cstdint>
#include <set>
#include <string>
#include <vector>

// Whether the game's text still has room in EB Garamond (frontline/letters.h),
// from the disc's fonts and strings, gathered as they're come by.
struct LettersStats {
    std::set<std::vector<uint8_t>> fonts;  // whole files
    std::set<std::string> strings;
};

// Adds a font (.gfn), if it's for words the player sees.
void AddLettersFont(std::string name, const std::vector<uint8_t>& file, LettersStats& stats);
// Adds a screen file's (.scr) strings.
void AddScreenStrings(const std::vector<uint8_t>& file, LettersStats& stats);
// Adds the user messages (chars.bum, binum.bum).
void AddMessageStrings(const std::vector<uint8_t>& text, const std::vector<uint8_t>& index, LettersStats& stats);
// Every string in every font: how much smaller than its size it has to be drawn.
bool CheckLetters(const LettersStats& stats);
