// Upscaling the player's disc: reads its level textures, runs each through the model and keeps
// it in the pack (pack.h), on a thread of its own. It can stop at any time and go on from there,
// in this run of the app or another.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace frontline::upscale {

// What the pack was made with. Raise it when the model, prepare.cpp or encode.mm change what
// comes out: packs of another number are made again.
constexpr uint32_t kRecipe = 1;

enum class Stage {
    kIdle,     // not started in this run
    kReading,  // finding the textures and what's left to do
    kWorking,
    kPaused,  // StopUpscaling, before the end
    kDone,
    kFailed,  // `problem` says why; what was made is kept
};

enum class Problem {
    kNone,
    kNoTextures,  // no disc there, or not this game's
    kNoModel,     // the app lacks its files, or the GPU can't run it
    kNoSpace,     // the disk is too full (`bytesNeeded`)
    kCantWrite,   // the folder, or another copy of the app is at it
};

struct Status {
    Stage stage = Stage::kIdle;
    Problem problem = Problem::kNone;
    size_t done = 0, total = 0;  // textures
    size_t before = 0;           // of those done, by earlier runs
    double secondsLeft = -1;     // -1 until it can tell
    uint64_t bytesNeeded = 0;    // on the disk, for what's left
};

// Starts, or goes on. `disc`: the folder with sys/ and files/; `folder`: the pack's. Does
// nothing if it's running.
void StartUpscaling(const std::string& disc, const std::string& folder);
// Stops after the textures it's at (well under a second) and gives back its memory; waits
// for that.
void StopUpscaling();
Status UpscalingStatus();

}  // namespace frontline::upscale
