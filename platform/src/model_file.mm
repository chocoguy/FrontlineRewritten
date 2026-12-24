// The models a stage uses, read from content/models (model_file.h).

#include "model_file.h"

#import <Foundation/Foundation.h>

#include <algorithm>
#include <cstdio>
#include <map>

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "frontline/models.h"
#include "os/os_internal.h"
#include "overlay.h"
#undef BOOL

namespace frontline::models {
namespace {

std::map<std::string, Model> g_models;  // read, by name

}  // namespace

const Model* Named(const std::string& name) {
    const auto at = g_models.find(name);
    return at != g_models.end() ? &at->second : nullptr;
}

}  // namespace frontline::models

using namespace frontline::models;

extern "C" int NativeModelThere(const char* name) {
    return !frontline::overlay::ContentReadPath(std::string("../models/") + name + ".glb").empty();
}

extern "C" int NativeModelRead(const char* name, const char* const* joints, int numJoints) {
    g_models.erase(name);
    const std::string path = frontline::overlay::ContentReadPath(std::string("../models/") + name + ".glb");
    if (path.empty()) {
        std::fprintf(stderr, "frontline: models: there's no %s.glb\n", name);
        return 0;
    }
    __block Model model;
    __block std::string error;
    __block bool good = false;
    frontline::os::RunAside(^{
        @autoreleasepool {
            NSData* data = [NSData dataWithContentsOfFile:@(path.c_str())];
            good = data != nil && Parse(static_cast<const uint8_t*>(data.bytes), data.length, model, error);
            error = data == nil ? "it can't be read" : error;
        }
    });
    if (good && model.pieces.size() > NATIVE_MAX_MODEL_PIECES) {
        good = false;
        error = "it has more than " + std::to_string(NATIVE_MAX_MODEL_PIECES) + " materials, counted for each joint";
    }
    for (const Piece& p : model.pieces) {
        if (good && std::none_of(joints, joints + numJoints, [&](const char* joint) { return p.joint == joint; })) {
            good = false;
            error = "there's no joint \"" + p.joint + "\" for it";
        }
    }
    if (!good) {
        std::fprintf(stderr, "frontline: models: %s: %s\n", path.c_str(), error.c_str());
        return 0;
    }
    size_t triangles = 0;
    for (const Piece& p : model.pieces) {
        triangles += p.indices.size() / 3;
    }
    std::fprintf(stderr, "frontline: models: %s: %zu triangles in %zu pieces\n", path.c_str(), triangles, model.pieces.size());
    g_models[name] = std::move(model);
    return 1;
}
