// Models of our own (content/models/*.glb): glTF 2.0 binaries, as Blender saves
// them ("glTF Binary", with +Y up, which is its default). Platform-internal.
//
// What a file has to be, so the game can hang it on a first-person gun's hands:
// - Each node at the top of the scene is one of the skeleton's joints, by its
//   name ("Weapon", "Bolt_03"), and everything under it (or the node's own mesh)
//   moves with that joint. Where the joint's node itself stands is only for
//   whoever looks at the file: the game's animations put it where it belongs.
//   So it can be moved and turned, but not scaled.
// - In Blender's axes a gun's "Weapon" joint has the barrel along +Y and up
//   along +Z, in meters. Nothing is farther than 2 m from its joint.
// - Triangles with normals. A material is a color, or a picture (PNG or JPEG,
//   inside the file) times a color, with one set of coordinates.
// - No skins, shape keys, compression or other files. Animations, cameras,
//   lights, vertex colors and the materials' other settings aren't read.
//
// tools/models.py check says the same things about a file, and more.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "render/scene_shader.h"

namespace frontline::models {

struct Material {
    int picture = -1;  // in Model::pictures; -1: just the color
    float color[4] = {1, 1, 1, 1};
};

// What one joint moves and one material covers.
struct Piece {
    std::string joint;
    int material = 0;  // in Model::materials
    std::vector<render::SkinVertex> vertices;  // in the joint's space (their `bone` is 0)
    std::vector<uint32_t> indices;             // triangles, numbered from 0
};

struct Model {
    std::vector<Piece> pieces;
    std::vector<Material> materials;
    std::vector<std::vector<uint8_t>> pictures;  // as in the file
};

constexpr float kReach = 1.99f;             // meters from the joint, along each axis
constexpr uint32_t kMaxVertices = 1u << 16;  // in all

// Reads a file's bytes (model_format.mm). False with `error`, for people, if it
// isn't as above; `model` is then empty.
bool Parse(const uint8_t* data, size_t size, Model& model, std::string& error);

// The model NativeModelRead (frontline/models.h) read last by that name, or null
// (model_file.mm).
const Model* Named(const std::string& name);

}  // namespace frontline::models
