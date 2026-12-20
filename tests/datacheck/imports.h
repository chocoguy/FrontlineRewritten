#pragma once

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "viv.h"

// What cross-stage imports rely on (the imports plan; tools/assets.py check
// says the same in Python): a file name or a model CRC means the same thing in
// every stage, the shared tables are one version, and every model record's
// files are in its own stage's archive.
struct ImportsStats {
    int stages = 0;
    // file name (lower case) -> (size, FNV-1a 64 of the bytes, first stage)
    std::map<std::string, std::pair<uint64_t, std::string>> files;
    std::map<std::string, int> fileStages;  // name -> stages holding it
    long differingFiles = 0;
    // (record type, CRC) -> (the record's fields as text, first stage)
    std::map<std::pair<int, uint32_t>, std::pair<std::string, std::string>> records;
    std::map<std::pair<int, uint32_t>, int> recordStages;
    long differingRecords = 0, missingFiles = 0;
};

// One level.viv's entries (`stage` is its folder, e.g. 6_2).
void AddImportsStage(const std::string& stage, const std::vector<VivEntry>& entries, ImportsStats& stats);

// The checks over every stage added; prints a summary line.
void CheckImports(ImportsStats& stats);
