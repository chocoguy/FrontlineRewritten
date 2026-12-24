// Models of our own (platform/src/model_file.h): what a file gives the game, and
// that a wrong one is refused with a reason.

#import <Foundation/Foundation.h>

#include <cmath>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#include "model_file.h"
#include "scenetest.h"

using namespace frontline;
using namespace frontline::models;

namespace {

using Bytes = std::vector<uint8_t>;

void Put32(Bytes& out, uint32_t v) {
    for (int i = 0; i < 4; i++) {
        out.push_back((uint8_t)(v >> (8 * i)));
    }
}

template <typename T>
size_t Append(Bytes& out, const std::vector<T>& values) {
    while (out.size() % 4 != 0) {
        out.push_back(0);
    }
    const size_t at = out.size();
    out.resize(at + values.size() * sizeof(T));
    std::memcpy(out.data() + at, values.data(), values.size() * sizeof(T));
    return at;
}

NSMutableDictionary* Dict(NSDictionary* d) {
    return [NSJSONSerialization JSONObjectWithData:[NSJSONSerialization dataWithJSONObject:d options:0 error:nil]
                                           options:NSJSONReadingMutableContainers
                                             error:nil];
}

Bytes Glb(NSDictionary* root, const Bytes& bin) {
    NSData* json = [NSJSONSerialization dataWithJSONObject:root options:0 error:nil];
    Bytes text((const uint8_t*)json.bytes, (const uint8_t*)json.bytes + json.length);
    while (text.size() % 4 != 0) {
        text.push_back(' ');
    }
    Bytes data = bin;
    while (data.size() % 4 != 0) {
        data.push_back(0);
    }
    Bytes out;
    Put32(out, 0x46546C67);
    Put32(out, 2);
    Put32(out, (uint32_t)(12 + 8 + text.size() + 8 + data.size()));
    Put32(out, (uint32_t)text.size());
    Put32(out, 0x4E4F534A);
    out.insert(out.end(), text.begin(), text.end());
    Put32(out, (uint32_t)data.size());
    Put32(out, 0x004E4942);
    out.insert(out.end(), data.begin(), data.end());
    return out;
}

// A gun of one triangle on "Weapon", with a picture, and the same triangle in
// red on "Bolt_03", under a node that moves, turns, stretches and mirrors it.
struct Sample {
    NSMutableDictionary* root;
    Bytes bin;
};
Sample Good() {
    Sample s;
    // Corners along Blender's x, y (the barrel) and z, as a file has them: x, z, -y.
    const size_t positions = Append<float>(s.bin, {0.1f, 0, 0, 0, 0, -0.7f, 0, 0.05f, 0});
    const size_t normals = Append<float>(s.bin, {0, 1, 0, 0, 0, -2, 0, 0, 0});  // (the second too long, the third none)
    const size_t uvs = Append<float>(s.bin, {0, 0, 1, 0.5f, -3, 5});
    const size_t order = Append<uint16_t>(s.bin, {0, 1, 2});
    const size_t picture = Append<uint8_t>(s.bin, {0x89, 'P', 'N', 'G', 1, 2, 3, 4, 5, 6});
    auto view = [](size_t at, size_t length) { return @{@"buffer" : @0, @"byteOffset" : @(at), @"byteLength" : @(length)}; };
    s.root = Dict(@{
        @"asset" : @{@"version" : @"2.0"},
        @"buffers" : @[ @{@"byteLength" : @(s.bin.size())} ],
        @"bufferViews" : @[ view(positions, 36), view(normals, 36), view(uvs, 24), view(order, 6), view(picture, 10) ],
        @"accessors" : @[
            @{@"bufferView" : @0, @"componentType" : @5126, @"count" : @3, @"type" : @"VEC3"},
            @{@"bufferView" : @1, @"componentType" : @5126, @"count" : @3, @"type" : @"VEC3"},
            @{@"bufferView" : @2, @"componentType" : @5126, @"count" : @3, @"type" : @"VEC2"},
            @{@"bufferView" : @3, @"componentType" : @5123, @"count" : @3, @"type" : @"SCALAR"},
        ],
        @"images" : @[ @{@"bufferView" : @4, @"mimeType" : @"image/png"} ],
        @"textures" : @[ @{@"source" : @0} ],
        @"materials" : @[
            @{@"pbrMetallicRoughness" : @{@"baseColorTexture" : @{@"index" : @0}}},
            @{@"pbrMetallicRoughness" : @{@"baseColorFactor" : @[ @1, @0, @0, @1 ]}},
        ],
        @"meshes" : @[
            @{@"primitives" : @[ @{@"attributes" : @{@"POSITION" : @0, @"NORMAL" : @1, @"TEXCOORD_0" : @2}, @"indices" : @3, @"material" : @0} ]},
            @{@"primitives" : @[ @{@"attributes" : @{@"POSITION" : @0, @"NORMAL" : @1}, @"material" : @1} ]},
        ],
        @"nodes" : @[
            @{@"name" : @"Weapon", @"mesh" : @0},
            // (Where a joint stands doesn't count.)
            @{@"name" : @"Bolt_03", @"translation" : @[ @5, @0, @0 ], @"children" : @[ @2 ]},
            // A quarter round the file's up, twice as long along its x and mirrored, then along x.
            @{@"translation" : @[ @0.5, @0, @0 ], @"rotation" : @[ @0, @(M_SQRT1_2), @0, @(M_SQRT1_2) ],
              @"scale" : @[ @-2, @1, @1 ], @"mesh" : @1},
            @{@"name" : @"Camera", @"scale" : @[ @3, @3, @3 ]},
        ],
        @"scenes" : @[ @{@"nodes" : @[ @0, @1, @3 ]} ],
        @"scene" : @0,
    });
    return s;
}

bool Near(const render::SkinVertex& v, float x, float y, float z) {
    const float want[3] = {x, y, z};
    for (int i = 0; i < 3; i++) {
        if (std::fabs((float)v.pos[i] / 16384.0f - want[i]) > 1e-4f) {
            return false;
        }
    }
    return true;
}

void TestGood() {
    std::printf("a model's file\n");
    const Sample s = Good();
    const Bytes file = Glb(s.root, s.bin);
    Model m;
    std::string error;
    const bool read = Parse(file.data(), file.size(), m, error);
    EXPECT(read, "%s", error.c_str());
    if (!read || m.pieces.size() != 2) {
        EXPECT(m.pieces.size() == 2, "%zu pieces", m.pieces.size());
        return;
    }
    const Piece &gun = m.pieces[0], &bolt = m.pieces[1];
    EXPECT(gun.joint == "Weapon" && bolt.joint == "Bolt_03", "%s, %s", gun.joint.c_str(), bolt.joint.c_str());
    EXPECT(gun.vertices.size() == 3 && gun.indices == (std::vector<uint32_t>{0, 1, 2}), "%zu vertices", gun.vertices.size());
    // The barrel is the game's y and up its z, as in Blender.
    EXPECT(Near(gun.vertices[0], 0.1f, 0, 0) && Near(gun.vertices[1], 0, 0.7f, 0) && Near(gun.vertices[2], 0, 0, 0.05f),
           "corner 1 at %d %d %d", gun.vertices[1].pos[0], gun.vertices[1].pos[1], gun.vertices[1].pos[2]);
    EXPECT(gun.vertices[0].nrm[2] == 16384 && gun.vertices[1].nrm[1] == 16384 && gun.vertices[2].nrm[2] == 16384,
           "normals %d %d %d", gun.vertices[0].nrm[2], gun.vertices[1].nrm[1], gun.vertices[2].nrm[2]);
    const render::SkinVertex& far = gun.vertices[2];
    const float unit = (float)(1 << far.stShift) / 16384.0f;
    EXPECT(std::fabs(far.st[0] * unit + 3.0f) < 1e-3f && std::fabs(far.st[1] * unit - 5.0f) < 1e-3f, "UV %g %g",
           far.st[0] * unit, far.st[1] * unit);
    EXPECT(gun.vertices[1].st[0] == 16384 && gun.vertices[1].st[1] == 8192 && gun.vertices[1].stShift == 0, "UV %d %d",
           gun.vertices[1].st[0], gun.vertices[1].st[1]);

    // By hand: the file's x is -2 x, turned to z, so Blender's y; its z (-0.7) turns to x.
    EXPECT(Near(bolt.vertices[0], 0.5f, -0.2f, 0) && Near(bolt.vertices[1], -0.2f, 0, 0) &&
               Near(bolt.vertices[2], 0.5f, 0, 0.05f),
           "at %g %g %g, %g %g %g", bolt.vertices[0].pos[0] / 16384.0, bolt.vertices[0].pos[1] / 16384.0,
           bolt.vertices[0].pos[2] / 16384.0, bolt.vertices[1].pos[0] / 16384.0, bolt.vertices[1].pos[1] / 16384.0,
           bolt.vertices[1].pos[2] / 16384.0);
    EXPECT(bolt.vertices[1].nrm[0] == -16384 && bolt.vertices[0].nrm[2] == 16384, "normals %d %d",
           bolt.vertices[1].nrm[0], bolt.vertices[0].nrm[2]);
    EXPECT(bolt.indices == (std::vector<uint32_t>{0, 2, 1}), "mirrored, but not turned round");

    const Material &pictured = m.materials[(size_t)gun.material], &red = m.materials[(size_t)bolt.material];
    EXPECT(pictured.picture == 0 && m.pictures.size() == 1 && m.pictures[0].size() == 10, "%zu pictures", m.pictures.size());
    EXPECT(red.picture == -1 && red.color[0] == 1 && red.color[1] == 0, "not red");
}

void TestBad() {
    std::printf("models that are refused\n");
    struct Case {
        const char* says;  // part of the reason
        std::function<void(Sample&)> spoil;
    };
    const std::vector<Case> cases = {
        {"isn't glTF 2.0", [](Sample& s) { s.root[@"asset"][@"version"] = @"1.0"; }},
        {"KHR_draco", [](Sample& s) { s.root[@"extensionsRequired"] = @[ @"KHR_draco_mesh_compression" ]; }},
        {"another file", [](Sample& s) { s.root[@"buffers"][0][@"uri"] = @"gun.bin"; }},
        {"inside the file", [](Sample& s) { s.root[@"images"][0] = @{@"uri" : @"carrot.png"}; }},
        {"neither PNG nor JPEG", [](Sample& s) { s.root[@"images"][0][@"bufferView"] = @0; }},
        {"second set", [](Sample& s) { s.root[@"materials"][0][@"pbrMetallicRoughness"][@"baseColorTexture"][@"texCoord"] = @1; }},
        {"no normals", [](Sample& s) { [s.root[@"meshes"][0][@"primitives"][0][@"attributes"] removeObjectForKey:@"NORMAL"]; }},
        {"no UVs", [](Sample& s) { [s.root[@"meshes"][0][@"primitives"][0][@"attributes"] removeObjectForKey:@"TEXCOORD_0"]; }},
        {"made of triangles", [](Sample& s) { s.root[@"meshes"][0][@"primitives"][0][@"mode"] = @1; }},
        {"shape keys", [](Sample& s) { s.root[@"meshes"][0][@"primitives"][0][@"targets"] = @[ @{} ]; }},
        {"has a skin", [](Sample& s) { s.root[@"nodes"][0][@"skin"] = @0; }},
        {"apply the scale", [](Sample& s) { s.root[@"nodes"][1][@"scale"] = @[ @1, @2, @1 ]; }},
        {"apply the scale", [](Sample& s) { s.root[@"nodes"][1][@"scale"] = @[ @-1, @1, @1 ]; }},
        {"no name", [](Sample& s) { [s.root[@"nodes"][0] removeObjectForKey:@"name"]; }},
        {"2 m", [](Sample& s) { s.root[@"nodes"][2][@"translation"] = @[ @20, @0, @0 ]; }},
        {"circles", [](Sample& s) { s.root[@"nodes"][2][@"children"] = @[ @1 ]; }},
        {"nothing in it", [](Sample& s) { s.root[@"scenes"][0][@"nodes"] = @[ @3 ]; }},
        {"no such node", [](Sample& s) { s.root[@"scenes"][0][@"nodes"] = @[ @99 ]; }},
        {"no such mesh", [](Sample& s) { s.root[@"nodes"][0][@"mesh"] = @7; }},
        {"no such material", [](Sample& s) { s.root[@"meshes"][0][@"primitives"][0][@"material"] = @2; }},
        {"no such positions", [](Sample& s) { s.root[@"meshes"][0][@"primitives"][0][@"attributes"][@"POSITION"] = @44; }},
        {"isn't a number", [](Sample& s) { s.root[@"nodes"][0][@"mesh"] = @-1; }},
        {"isn't a number", [](Sample& s) { s.root[@"accessors"][0][@"count"] = @2.5; }},
        {"reach past", [](Sample& s) { s.root[@"accessors"][0][@"count"] = @4000000000; }},
        {"reach past", [](Sample& s) { s.root[@"accessors"][0][@"byteOffset"] = @4; }},
        {"reaches past", [](Sample& s) { s.root[@"bufferViews"][3][@"byteLength"] = @1000; }},
        {"reaches past", [](Sample& s) { s.root[@"bufferViews"][3][@"byteOffset"] = @4294967295; }},
        {"match up", [](Sample& s) { s.root[@"accessors"][1][@"count"] = @2; }},
        {"doesn't read", [](Sample& s) { s.root[@"accessors"][0][@"componentType"] = @5123; }},
        {"doesn't read", [](Sample& s) { s.root[@"accessors"][3][@"componentType"] = @5126; }},
        {"sparse", [](Sample& s) { s.root[@"accessors"][0][@"sparse"] = @{}; }},
        {"corner that isn't there", [](Sample& s) { s.bin[s.root != nil ? 96 : 0] = 9; }},
        {"64 times", [](Sample& s) { const float v = 1000; std::memcpy(&s.bin[72], &v, 4); }},
        {"2 m", [](Sample& s) { const float v = NAN; std::memcpy(&s.bin[0], &v, 4); }},
        {"isn't a list", [](Sample& s) { s.root[@"nodes"] = @{}; }},
        {"isn't an object", [](Sample& s) { s.root[@"materials"] = @[ @3 ]; }},
    };
    int number = 0;
    for (const Case& c : cases) {
        Sample s = Good();
        c.spoil(s);
        const Bytes file = Glb(s.root, s.bin);
        Model m;
        std::string error;
        const bool read = Parse(file.data(), file.size(), m, error);
        EXPECT(!read && m.pieces.empty(), "case %d (%s) was read", number, c.says);
        EXPECT(read || error.find(c.says) != std::string::npos, "case %d: \"%s\" doesn't say \"%s\"", number, error.c_str(),
               c.says);
        number++;
    }
    std::printf("  %d kinds\n", number);

    // Cut short anywhere, or with any byte wrong, it's read or refused but never past its end.
    const Sample s = Good();
    const Bytes whole = Glb(s.root, s.bin);
    Model m;
    std::string error;
    for (size_t size = 0; size < whole.size(); size++) {
        const Bytes cut(whole.begin(), whole.begin() + (long)size);
        EXPECT(!Parse(cut.data(), cut.size(), m, error), "read with %zu of %zu bytes", size, whole.size());
    }
    for (size_t at = 0; at < whole.size(); at++) {
        for (const uint8_t with : {(uint8_t)0, (uint8_t)0xFF, (uint8_t)'9', (uint8_t)(whole[at] ^ 1)}) {
            Bytes wrong = whole;
            wrong[at] = with;
            Parse(wrong.data(), wrong.size(), m, error);
            for (const Piece& p : m.pieces) {
                for (const uint32_t index : p.indices) {
                    EXPECT(index < p.vertices.size(), "byte %zu: corner %u of %zu", at, index, p.vertices.size());
                }
            }
        }
    }
}

}  // namespace

void TestModels() {
    @autoreleasepool {
        TestGood();
        TestBad();
    }
}
