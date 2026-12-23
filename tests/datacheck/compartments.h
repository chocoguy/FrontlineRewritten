#pragma once

#include <map>
#include <set>
#include <string>
#include <vector>

#include "viv.h"

// What loading a stage's compartments all at once relies on (ROADMAP E4;
// tools/compartments.py check has more, on which of them share a place): their
// numbers have no gaps and fit the game's tables, both files of each are in
// comp.viv, and a loader never names one that isn't there.
struct CompartmentsStage {
    std::map<int, std::string> names[2];     // number -> file: .cdb, .cpt
    std::vector<std::vector<int>> loaders;   // the four each one names
    std::map<std::string, int> swaps;        // comp.viv's files; a .cpt's texture swaps
};
using CompartmentsStats = std::map<std::string, CompartmentsStage>;

// The entries of one level.viv or comp.viv (`stage` is its folder, e.g. 6_2).
void AddCompartments(const std::string& stage, const std::vector<VivEntry>& entries, CompartmentsStats& stats);

// The checks over every stage added; prints a summary line.
void CheckCompartments(const CompartmentsStats& stats);
