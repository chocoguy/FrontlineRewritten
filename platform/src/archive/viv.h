// Minimal reader for EA's .viv archives (BIGF and the compact C0FB index).
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

struct VivEntry {
    std::string name;
    std::vector<uint8_t> data;
};

// Its files, in order; none if it isn't one. Throws std::out_of_range if it's cut short.
std::vector<VivEntry> ReadViv(const std::filesystem::path& path);
std::vector<VivEntry> ReadViv(const std::vector<uint8_t>& archive);
