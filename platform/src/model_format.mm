// Reading a model's file (model_file.h), on its own so that tests/scenetest can
// check it. Nothing in the file is trusted: every number is checked against what
// it points into.

#import <Foundation/Foundation.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "model_file.h"

namespace frontline::models {
namespace {

using render::SkinVertex;

constexpr uint32_t kMagic = 0x46546C67, kJson = 0x4E4F534A, kBin = 0x004E4942;  // "glTF", "JSON", "BIN"
constexpr int kByte = 5121, kShort = 5123, kInt = 5125, kFloat = 5126;          // the unsigned ones, and float
constexpr int kDeepest = 32;

struct Failure {
    std::string why;
};
[[noreturn]] void Fail(const std::string& why) { throw Failure{why}; }

uint32_t Le32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

// The parts of the JSON, `nil` where they're left out.
NSDictionary* Object(id value, const char* what) {
    if (value != nil && ![value isKindOfClass:NSDictionary.class]) {
        Fail(std::string(what) + " isn't an object");
    }
    return value;
}
NSArray* Array(id value, const char* what) {
    if (value != nil && ![value isKindOfClass:NSArray.class]) {
        Fail(std::string(what) + " isn't a list");
    }
    return value;
}
std::string Text(id value) { return [value isKindOfClass:NSString.class] ? [(NSString*)value UTF8String] : ""; }

// A whole number, 0 or more.
uint64_t Whole(id value, uint64_t fallback, const char* what) {
    if (value == nil) {
        return fallback;
    }
    const double d = [value isKindOfClass:NSNumber.class] ? [(NSNumber*)value doubleValue] : -1.0;
    if (!(d >= 0.0 && d <= 4294967295.0) || d != std::floor(d)) {
        Fail(std::string(what) + " isn't a number it can be");
    }
    return (uint64_t)d;
}

// The entry of `list` that `index` names.
NSDictionary* Entry(NSArray* list, id index, const char* what) {
    const uint64_t i = Whole(index, UINT64_MAX, what);
    if (i >= list.count) {
        Fail(std::string("there's no such ") + what);
    }
    NSDictionary* entry = Object(list[(NSUInteger)i], what);
    return entry;
}

bool Numbers(id value, double* out, NSUInteger count, const char* what) {
    NSArray* list = Array(value, what);
    if (list == nil) {
        return false;
    }
    bool good = list.count == count;
    for (NSUInteger i = 0; good && i < count; i++) {
        good = [list[i] isKindOfClass:NSNumber.class] && std::isfinite([(NSNumber*)list[i] doubleValue]);
        out[i] = good ? [(NSNumber*)list[i] doubleValue] : 0.0;
    }
    if (!good) {
        Fail(std::string(what) + " is wrong");
    }
    return true;
}

// A place in its parent's space: 3 rows of 4.
struct Place {
    double m[3][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};

    Place Then(const Place& outer) const {
        Place p;
        for (int r = 0; r < 3; r++) {
            for (int c = 0; c < 4; c++) {
                p.m[r][c] = c == 3 ? outer.m[r][3] : 0.0;
                for (int k = 0; k < 3; k++) {
                    p.m[r][c] += outer.m[r][k] * m[k][c];
                }
            }
        }
        return p;
    }
    double Determinant() const {
        double d = 0.0;
        for (int c = 0; c < 3; c++) {
            d += m[0][c] * Cofactor(0, c);
        }
        return d;
    }
    double Cofactor(int r, int c) const {
        const int r1 = (r + 1) % 3, r2 = (r + 2) % 3, c1 = (c + 1) % 3, c2 = (c + 2) % 3;
        return m[r1][c1] * m[r2][c2] - m[r1][c2] * m[r2][c1];
    }
};

Place PlaceOf(NSDictionary* node) {
    Place p;
    double m[16];
    if (Numbers(node[@"matrix"], m, 16, "a node's matrix")) {  // (columns)
        for (int r = 0; r < 3; r++) {
            for (int c = 0; c < 4; c++) {
                p.m[r][c] = m[c * 4 + r];
            }
        }
        return p;
    }
    double t[3] = {0, 0, 0}, q[4] = {0, 0, 0, 1}, s[3] = {1, 1, 1};
    Numbers(node[@"translation"], t, 3, "a node's translation");
    Numbers(node[@"rotation"], q, 4, "a node's rotation");
    Numbers(node[@"scale"], s, 3, "a node's scale");
    const double length = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (length < 1e-6) {
        Fail("a node's rotation is wrong");
    }
    const double x = q[0] / length, y = q[1] / length, z = q[2] / length, w = q[3] / length;
    const double r[3][3] = {{1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)},
                            {2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)},
                            {2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)}};
    for (int i = 0; i < 3; i++) {
        for (int c = 0; c < 3; c++) {
            p.m[i][c] = r[i][c] * s[c];
        }
        p.m[i][3] = t[i];
    }
    return p;
}

// Whether it changes a size (or turns it inside out).
bool Scales(const Place& p) {
    for (int c = 0; c < 3; c++) {
        const double length = std::sqrt(p.m[0][c] * p.m[0][c] + p.m[1][c] * p.m[1][c] + p.m[2][c] * p.m[2][c]);
        if (std::fabs(length - 1.0) > 1e-3) {
            return true;
        }
    }
    return p.Determinant() < 0.0;
}

// An accessor's numbers, in the file.
struct Numbered {
    const uint8_t* data = nullptr;
    uint32_t count = 0, width = 0, stride = 0;
    int kind = 0;

    float Real(uint32_t i, uint32_t c) const {
        const uint8_t* p = data + (size_t)i * stride;
        if (kind == kFloat) {
            const uint32_t bits = Le32(p + c * 4);
            float v;
            std::memcpy(&v, &bits, 4);
            return v;
        }
        return kind == kShort ? (float)(p[c * 2] | p[c * 2 + 1] << 8) / 65535.0f : (float)p[c] / 255.0f;
    }
    uint32_t Index(uint32_t i) const {
        const uint8_t* p = data + (size_t)i * stride;
        return kind == kInt ? Le32(p) : kind == kShort ? (uint32_t)(p[0] | p[1] << 8) : p[0];
    }
};

struct Reader {
    NSDictionary* root = nil;
    const uint8_t* bin = nullptr;
    size_t binSize = 0;
    Model& model;
    std::vector<bool> seen;  // nodes
    uint32_t numVertices = 0;

    // A view of the file's one buffer.
    const uint8_t* View(id index, size_t* size, uint32_t* stride) {
        NSDictionary* view = Entry(Array(root[@"bufferViews"], "bufferViews"), index, "buffer view");
        const uint64_t buffer = Whole(view[@"buffer"], UINT64_MAX, "a view's buffer");
        const uint64_t offset = Whole(view[@"byteOffset"], 0, "a view's offset");
        const uint64_t length = Whole(view[@"byteLength"], UINT64_MAX, "a view's length");
        if (buffer != 0 || offset > binSize || length > binSize - offset) {
            Fail("a buffer view reaches past the file's data");
        }
        *size = (size_t)length;
        *stride = (uint32_t)Whole(view[@"byteStride"], 0, "a view's stride");
        return bin + offset;
    }

    Numbered Accessor(id index, NSString* type, uint32_t width, bool whole, const char* what) {
        NSDictionary* a = Entry(Array(root[@"accessors"], "accessors"), index, what);
        Numbered n;
        n.width = width;
        n.kind = (int)Whole(a[@"componentType"], 0, what);
        const bool small = n.kind == kByte || n.kind == kShort;
        if (![a[@"type"] isEqual:type] || (whole ? !small && n.kind != kInt : !small && n.kind != kFloat)) {
            Fail(std::string(what) + " are of a type the game doesn't read");
        }
        if (!whole && small && (width != 2 || ![a[@"normalized"] isEqual:@YES])) {
            Fail(std::string(what) + " are of a type the game doesn't read");
        }
        if (a[@"sparse"] != nil || a[@"bufferView"] == nil) {
            Fail(std::string(what) + " are sparse");
        }
        const uint32_t size = width * (n.kind == kByte ? 1 : n.kind == kShort ? 2 : 4);
        size_t length = 0;
        n.data = View(a[@"bufferView"], &length, &n.stride);
        n.stride = n.stride == 0 ? size : n.stride;
        const uint64_t offset = Whole(a[@"byteOffset"], 0, what), count = Whole(a[@"count"], 0, what);
        if (count == 0 || n.stride < size || offset > length || (count - 1) * n.stride + size > length - offset) {
            Fail(std::string(what) + " reach past the file's data");
        }
        n.data += offset;
        n.count = (uint32_t)count;
        return n;
    }

    void Materials() {
        for (id value in Array(root[@"materials"], "materials")) {
            NSDictionary* pbr = Object(Object(value, "a material")[@"pbrMetallicRoughness"], "a material's color");
            Material m;
            double color[4];
            if (Numbers(pbr[@"baseColorFactor"], color, 4, "a material's color")) {
                std::copy(color, color + 4, m.color);
            }
            if (NSDictionary* use = Object(pbr[@"baseColorTexture"], "a material's picture")) {
                if (Whole(use[@"texCoord"], 0, "a material's coordinates") != 0) {
                    Fail("a material uses a second set of coordinates");
                }
                if (Object(use[@"extensions"], "a picture's extensions")[@"KHR_texture_transform"] != nil) {
                    Fail("a material moves or scales its picture (a Mapping node): do it in the UVs");
                }
                NSDictionary* texture = Entry(Array(root[@"textures"], "textures"), use[@"index"], "texture");
                m.picture = Picture(texture[@"source"]);
            }
            model.materials.push_back(m);
        }
        model.materials.push_back(Material());  // for what has none
    }

    // The picture's place in the model; those the materials share are there once.
    std::vector<uint64_t> images;
    int Picture(id index) {
        NSDictionary* image = Entry(Array(root[@"images"], "images"), index, "picture");
        const uint64_t number = Whole(index, 0, "a picture");
        if (const auto at = std::find(images.begin(), images.end(), number); at != images.end()) {
            return (int)(at - images.begin());
        }
        if (image[@"bufferView"] == nil) {
            Fail("a picture isn't inside the file");
        }
        size_t size = 0;
        uint32_t stride = 0;
        const uint8_t* p = View(image[@"bufferView"], &size, &stride);
        const bool png = size > 8 && std::memcmp(p, "\x89PNG", 4) == 0;
        if (!png && !(size > 8 && p[0] == 0xFF && p[1] == 0xD8)) {
            Fail("a picture is neither PNG nor JPEG");
        }
        images.push_back(number);
        model.pictures.emplace_back(p, p + size);
        return (int)images.size() - 1;
    }

    Piece& PieceFor(const std::string& joint, int material) {
        for (Piece& p : model.pieces) {
            if (p.joint == joint && p.material == material) {
                return p;
            }
        }
        model.pieces.push_back({joint, material, {}, {}});
        return model.pieces.back();
    }

    void Primitive(NSDictionary* prim, const Place& place, const std::string& joint) {
        if (Whole(prim[@"mode"], 4, "a mesh's kind") != 4) {
            Fail("under " + joint + ": a mesh isn't made of triangles");
        }
        if (Array(prim[@"targets"], "shape keys").count != 0) {
            Fail("under " + joint + ": a mesh has shape keys");
        }
        const uint64_t none = model.materials.size() - 1;  // (Materials' own)
        const uint64_t material = Whole(prim[@"material"], none, "a mesh's material");
        if (prim[@"material"] != nil && material >= none) {
            Fail("there's no such material");
        }
        NSDictionary* from = Object(prim[@"attributes"], "a mesh's attributes");
        if (from[@"POSITION"] == nil || from[@"NORMAL"] == nil) {
            Fail("under " + joint + ": a mesh has no normals (tick Normals when exporting)");
        }
        const Numbered at = Accessor(from[@"POSITION"], @"VEC3", 3, false, "positions");
        const Numbered facing = Accessor(from[@"NORMAL"], @"VEC3", 3, false, "normals");
        Numbered st;
        if (model.materials[material].picture >= 0) {
            if (from[@"TEXCOORD_0"] == nil) {
                Fail("under " + joint + ": a mesh with a picture has no UVs");
            }
            st = Accessor(from[@"TEXCOORD_0"], @"VEC2", 2, false, "UVs");
        }
        if (facing.count != at.count || (st.data != nullptr && st.count != at.count)) {
            Fail("under " + joint + ": a mesh's vertices don't match up");
        }
        if (at.count > kMaxVertices - numVertices) {
            Fail("it has more than " + std::to_string(kMaxVertices) + " vertices");
        }
        numVertices += at.count;

        Piece& piece = PieceFor(joint, (int)material);
        const uint32_t first = (uint32_t)piece.vertices.size();
        const bool mirrored = place.Determinant() < 0.0;
        for (uint32_t i = 0; i < at.count; i++) {
            double p[3], n[3];
            for (int r = 0; r < 3; r++) {
                p[r] = place.m[r][3];
                n[r] = 0.0;
                for (int c = 0; c < 3; c++) {
                    p[r] += place.m[r][c] * at.Real(i, (uint32_t)c);
                    n[r] += place.Cofactor(r, c) * facing.Real(i, (uint32_t)c);  // (square to it still)
                }
            }
            const double sign = mirrored ? -1.0 : 1.0;
            const double length = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            const bool flat = !(length > 1e-12) || !std::isfinite(length);
            // The file's up is y, and the game's (and Blender's) z.
            const double pos[3] = {p[0], -p[2], p[1]};
            const double nrm[3] = {n[0] * sign, -n[2] * sign, n[1] * sign};
            SkinVertex v = {};
            for (int c = 0; c < 3; c++) {
                if (!(std::fabs(pos[c]) <= kReach)) {
                    Fail("under " + joint + ": something is more than 2 m from the joint (is it in meters?)");
                }
                v.pos[c] = (int16_t)std::lround(pos[c] * 16384.0);
                v.nrm[c] = (int16_t)(flat ? (c == 2 ? 16384 : 0) : std::lround(nrm[c] / length * 16384.0));
            }
            if (st.data != nullptr) {
                const float uv[2] = {st.Real(i, 0), st.Real(i, 1)};
                const float most = std::max(std::fabs(uv[0]), std::fabs(uv[1]));
                if (!std::isfinite(uv[0]) || !std::isfinite(uv[1]) || most > 64.0f) {
                    Fail("under " + joint + ": the UVs repeat the picture more than 64 times");
                }
                while (std::ldexp(kReach, v.stShift) < most) {
                    v.stShift++;
                }
                for (int c = 0; c < 2; c++) {
                    v.st[c] = (int16_t)std::lround(std::ldexp(uv[c], 14 - v.stShift));
                }
            }
            piece.vertices.push_back(v);
        }

        Numbered order;
        if (prim[@"indices"] != nil) {
            order = Accessor(prim[@"indices"], @"SCALAR", 1, true, "triangles");
        }
        const uint32_t count = order.data != nullptr ? order.count : at.count;
        if (count % 3 != 0) {
            Fail("under " + joint + ": a mesh isn't made of triangles");
        }
        for (uint32_t i = 0; i < count; i++) {
            // A mirrored one's corners go round the other way.
            const uint32_t corner = mirrored && i % 3 != 0 ? i + (i % 3 == 1 ? 1 : -1) : i;
            const uint32_t index = order.data != nullptr ? order.Index(corner) : corner;
            if (index >= at.count) {
                Fail("under " + joint + ": a triangle has a corner that isn't there");
            }
            piece.indices.push_back(first + index);
        }
    }

    // A node under `joint`, or the joint's own (depth 0).
    void Node(id index, const Place& parent, std::string joint, int depth) {
        NSArray* nodes = Array(root[@"nodes"], "nodes");
        NSDictionary* node = Entry(nodes, index, "node");
        const size_t number = (size_t)Whole(index, 0, "a node");
        seen.resize(nodes.count);
        if (seen[number] || depth > kDeepest) {
            Fail("the nodes go round in circles");
        }
        seen[number] = true;
        Place place;
        if (depth == 0) {
            joint = Text(node[@"name"]);
        } else {
            place = PlaceOf(node).Then(parent);
        }
        const size_t before = model.pieces.size();
        const uint32_t verticesBefore = numVertices;
        if (node[@"mesh"] != nil) {
            if (node[@"skin"] != nil) {
                Fail("under " + joint + ": a mesh has a skin (an armature): parent it to the joint instead");
            }
            NSDictionary* mesh = Entry(Array(root[@"meshes"], "meshes"), node[@"mesh"], "mesh");
            for (id prim in Array(mesh[@"primitives"], "a mesh's parts")) {
                Primitive(Object(prim, "a mesh's part"), place, joint);
            }
        }
        for (id child in Array(node[@"children"], "a node's children")) {
            Node(child, place, joint, depth + 1);
        }
        if (depth == 0 && (model.pieces.size() != before || numVertices != verticesBefore)) {
            if (joint.empty()) {
                Fail("a node at the top of the scene has no name: it should be a joint's");
            }
            if (Scales(PlaceOf(node))) {
                Fail(joint + " is scaled, which the game wouldn't see: apply the scale");
            }
        }
    }

    void Read() {
        if (![Object(root[@"asset"], "asset")[@"version"] isEqual:@"2.0"]) {
            Fail("it isn't glTF 2.0");
        }
        if (NSArray* needed = Array(root[@"extensionsRequired"], "extensionsRequired"); needed.count != 0) {
            Fail("it needs " + Text(needed[0]) + ", which the game doesn't read (turn compression off)");
        }
        NSArray* buffers = Array(root[@"buffers"], "buffers");
        if (buffers.count > 1 || (buffers.count == 1 && Object(buffers[0], "a buffer")[@"uri"] != nil)) {
            Fail("some of it is in another file (export it as glTF Binary)");
        }
        Materials();
        NSArray* scenes = Array(root[@"scenes"], "scenes");
        NSDictionary* scene = Entry(scenes, root[@"scene"] != nil ? root[@"scene"] : @0, "scene");
        for (id node in Array(scene[@"nodes"], "a scene's nodes")) {
            Node(node, Place(), "", 0);
        }
        if (model.pieces.empty()) {
            Fail("there's nothing in it to draw");
        }
    }
};

}  // namespace

bool Parse(const uint8_t* data, size_t size, Model& model, std::string& error) {
    model = Model();
    @autoreleasepool {
        try {
            if (size < 20 || Le32(data) != kMagic) {
                Fail("it isn't a .glb file");
            }
            if (Le32(data + 4) != 2 || Le32(data + 8) > size) {
                Fail(Le32(data + 4) != 2 ? "it isn't glTF 2.0" : "the file is cut short");
            }
            const size_t end = Le32(data + 8);
            NSData* json = nil;
            Reader reader = {.model = model};
            for (size_t at = 12; at + 8 <= end;) {
                const size_t length = Le32(data + at);
                const uint32_t kind = Le32(data + at + 4);
                at += 8;
                if (length > end - at) {
                    Fail("the file is cut short");
                }
                if (kind == kJson && json == nil) {
                    json = [NSData dataWithBytes:data + at length:length];
                } else if (kind == kBin && reader.bin == nullptr) {
                    reader.bin = data + at;
                    reader.binSize = length;
                }
                at += length;
            }
            id root = json != nil ? [NSJSONSerialization JSONObjectWithData:json options:0 error:nil] : nil;
            if (![root isKindOfClass:NSDictionary.class]) {
                Fail("its description can't be read");
            }
            reader.root = root;
            reader.Read();
            return true;
        } catch (const Failure& failure) {
            error = failure.why;
        }
    }
    model = Model();
    return false;
}

}  // namespace frontline::models
