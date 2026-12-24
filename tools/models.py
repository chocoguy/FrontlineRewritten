#!/usr/bin/env python3
"""Models of our own, content/models/*.glb (what one has to be: platform/src/model_file.h).

    tools/models.py check [FILE...]     says what's in each file (all of content/models if none is
                                        named) and whether the game can use it; exit 1 if not
        [--hands MESH]                  the disc's first-person gun whose hands hold it, for the
                                        joints there are (default: spring_weapon, the Springfield)

Run it on a file saved from Blender before trying it in the game. The game's own
reading is platform/src/model_format.mm, which refuses the same files. This also
knows the joints, which the game only finds out as it loads the gun. Without the
disc in orig/ the joints aren't checked, and it says so.
"""

import argparse
import json
import math
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import viewmodel as V  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
MODELS = ROOT / "content/models"

REACH = 1.99            # meters from a joint, along each axis (model_file.h's kReach)
MAX_VERTICES = 1 << 16  # kMaxVertices
MANY_TRIANGLES = 20000  # ten times the disc's guns: worth a word, though it works
BIG_PICTURE = 2048
SIZES = {5121: ("B", 1), 5123: ("H", 2), 5125: ("I", 4), 5126: ("f", 4)}
WIDTHS = {"SCALAR": 1, "VEC2": 2, "VEC3": 3}


class Bad(Exception):
    pass


def need(cond, why):
    if not cond:
        raise Bad(why)


# --- places: 3 rows of 4 -------------------------------------------------------------------

UNMOVED = [[1.0, 0.0, 0.0, 0.0], [0.0, 1.0, 0.0, 0.0], [0.0, 0.0, 1.0, 0.0]]


def place_of(node):
    if "matrix" in node:
        m = node["matrix"]
        return [[m[c * 4 + r] for c in range(4)] for r in range(3)]
    t = node.get("translation", [0, 0, 0])
    q = node.get("rotation", [0, 0, 0, 1])
    s = node.get("scale", [1, 1, 1])
    length = math.sqrt(sum(v * v for v in q))
    need(length > 1e-6, "a node's rotation is wrong")
    x, y, z, w = (v / length for v in q)
    r = [[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
         [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
         [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]
    return [[r[i][c] * s[c] for c in range(3)] + [t[i]] for i in range(3)]


def then(inner, outer):
    return [[sum(outer[r][k] * inner[k][c] for k in range(3)) + (outer[r][3] if c == 3 else 0.0) for c in range(4)]
            for r in range(3)]


def determinant(m):
    return (m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0])
            + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]))


# --- the file ------------------------------------------------------------------------------

class Model:
    """A file as the game reads it: `pieces`, joint name -> its points (in Blender's
    axes), triangles and materials; `pictures`, (width, height) or None each."""

    def __init__(self, data):
        need(len(data) >= 20 and data[:4] == b"glTF", "it isn't a .glb file")
        version, size = struct.unpack_from("<II", data, 4)
        need(version == 2, "it isn't glTF 2.0")
        need(size <= len(data), "the file is cut short")
        text = None
        self.bin = b""
        at = 12
        while at + 8 <= size:
            length, kind = struct.unpack_from("<II", data, at)
            at += 8
            need(length <= size - at, "the file is cut short")
            if kind == 0x4E4F534A and text is None:
                text = data[at:at + length]
            elif kind == 0x004E4942 and not self.bin:
                self.bin = data[at:at + length]
            at += length
        try:
            self.root = json.loads(text or b"")
        except ValueError:
            raise Bad("its description can't be read") from None
        root = self.root
        need(root.get("asset", {}).get("version") == "2.0", "it isn't glTF 2.0")
        needed = root.get("extensionsRequired", [])
        need(not needed, f"it needs {', '.join(needed)}, which the game doesn't read (turn compression off)")
        buffers = root.get("buffers", [])
        need(len(buffers) <= 1 and not any("uri" in b for b in buffers),
             "some of it is in another file (export it as glTF Binary)")
        self.images = {}
        self.pictures = []
        self.materials = [self.material(m) for m in root.get("materials", [])]
        self.pieces = {}
        self.vertices = 0
        self.placed = {}
        self.seen = set()
        scene = self.entry("scenes", root.get("scene", 0), "scene")
        for n in scene.get("nodes", []):
            self.node(n, None, None, 0)
        need(self.pieces, "there's nothing in it to draw")

    def entry(self, where, index, what):
        entries = self.root.get(where, [])
        need(isinstance(index, int) and 0 <= index < len(entries), f"there's no such {what}")
        return entries[index]

    def view(self, index):
        v = self.entry("bufferViews", index, "buffer view")
        offset, length = v.get("byteOffset", 0), v.get("byteLength", -1)
        need(v.get("buffer") == 0 and 0 <= length and offset + length <= len(self.bin),
             "a buffer view reaches past the file's data")
        return self.bin[offset:offset + length], v.get("byteStride", 0)

    def accessor(self, index, kind, what):
        a = self.entry("accessors", index, what)
        part = a.get("componentType")
        whole = kind == "SCALAR"
        good = part in (5121, 5123, 5125) if whole else part == 5126 or (
            kind == "VEC2" and part in (5121, 5123) and a.get("normalized"))
        need(a.get("type") == kind and good, f"{what} are of a type the game doesn't read")
        need("sparse" not in a and "bufferView" in a, f"{what} are sparse")
        data, stride = self.view(a["bufferView"])
        code, size = SIZES[part]
        width = WIDTHS[kind]
        stride = stride or size * width
        offset, count = a.get("byteOffset", 0), a.get("count", 0)
        need(count > 0 and stride >= size * width and offset + (count - 1) * stride + size * width <= len(data),
             f"{what} reach past the file's data")
        rows = [struct.unpack_from(f"<{width}{code}", data, offset + i * stride) for i in range(count)]
        if not whole and part != 5126:
            most = 65535 if part == 5123 else 255
            rows = [tuple(v / most for v in row) for row in rows]
        return rows

    def material(self, m):
        pbr = m.get("pbrMetallicRoughness", {})
        use = pbr.get("baseColorTexture")
        if use is None:
            return {"name": m.get("name", "?"), "picture": None}
        need(use.get("texCoord", 0) == 0, "a material uses a second set of coordinates")
        need("KHR_texture_transform" not in use.get("extensions", {}),
             "a material moves or scales its picture (a Mapping node): do it in the UVs")
        source = self.entry("textures", use.get("index"), "texture").get("source")
        image = self.entry("images", source, "picture")
        if source not in self.images:
            need("bufferView" in image, "a picture isn't inside the file")
            data, _ = self.view(image["bufferView"])
            png = data[:4] == b"\x89PNG" and len(data) > 8
            need(png or (data[:2] == b"\xff\xd8" and len(data) > 8), "a picture is neither PNG nor JPEG")
            self.images[source] = len(self.pictures)
            self.pictures.append(struct.unpack_from(">II", data, 16) if png and len(data) >= 24 else None)
        return {"name": m.get("name", "?"), "picture": self.images[source]}

    def node(self, index, parent, joint, depth):
        node = self.entry("nodes", index, "node")
        need(index not in self.seen and depth <= 32, "the nodes go round in circles")
        self.seen.add(index)
        if depth == 0:
            joint, place = node.get("name", ""), UNMOVED
        else:
            place = then(place_of(node), parent)
        before = self.vertices
        if "mesh" in node:
            need("skin" not in node, f"under {joint}: a mesh has a skin (an armature): parent it to the joint instead")
            for prim in self.entry("meshes", node["mesh"], "mesh").get("primitives", []):
                self.primitive(prim, place, joint)
        for child in node.get("children", []):
            self.node(child, place, joint, depth + 1)
        if depth == 0 and self.vertices != before:
            need(joint, "a node at the top of the scene has no name: it should be a joint's")
            stands = place_of(node)
            sizes = [math.sqrt(sum(stands[r][c] ** 2 for r in range(3))) for c in range(3)]
            need(all(abs(s - 1) <= 1e-3 for s in sizes) and determinant(stands) > 0,
                 f"{joint} is scaled, which the game wouldn't see: apply the scale")
            self.placed[joint] = stands

    def primitive(self, prim, place, joint):
        need(prim.get("mode", 4) == 4, f"under {joint}: a mesh isn't made of triangles")
        need(not prim.get("targets"), f"under {joint}: a mesh has shape keys")
        number = prim.get("material")
        need(number is None or 0 <= number < len(self.materials), "there's no such material")
        material = self.materials[number] if number is not None else {"name": "none", "picture": None}
        attributes = prim.get("attributes", {})
        need("POSITION" in attributes and "NORMAL" in attributes,
             f"under {joint}: a mesh has no normals (tick Normals when exporting)")
        points = self.accessor(attributes["POSITION"], "VEC3", "positions")
        normals = self.accessor(attributes["NORMAL"], "VEC3", "normals")
        uvs = None
        if material["picture"] is not None:
            need("TEXCOORD_0" in attributes, f"under {joint}: a mesh with a picture has no UVs")
            uvs = self.accessor(attributes["TEXCOORD_0"], "VEC2", "UVs")
            need(all(abs(v) <= 64 for uv in uvs for v in uv), f"under {joint}: the UVs repeat the picture more than 64 times")
        need(len(normals) == len(points) and (uvs is None or len(uvs) == len(points)),
             f"under {joint}: a mesh's vertices don't match up")
        self.vertices += len(points)
        need(self.vertices <= MAX_VERTICES, f"it has more than {MAX_VERTICES} vertices")
        order = [r[0] for r in self.accessor(prim["indices"], "SCALAR", "triangles")] if "indices" in prim \
            else list(range(len(points)))
        need(len(order) % 3 == 0, f"under {joint}: a mesh isn't made of triangles")
        need(max(order) < len(points), f"under {joint}: a triangle has a corner that isn't there")
        piece = self.pieces.setdefault(joint, {"points": [], "triangles": 0, "materials": [], "unlit": 0})
        for p in points:
            x, y, z = (sum(place[r][c] * p[c] for c in range(3)) + place[r][3] for r in range(3))
            here = (x, -z, y)  # (the file's up is y, Blender's and the game's z)
            need(all(abs(v) <= REACH for v in here),
                 f"under {joint}: something is more than 2 m from the joint (is it in meters?)")
            piece["points"].append(here)
        piece["triangles"] += len(order) // 3
        piece["unlit"] += sum(1 for n in normals if not math.sqrt(sum(v * v for v in n)) > 1e-6)
        if material["name"] not in piece["materials"]:
            piece["materials"].append(material["name"])


def joints_of(hands):
    """The joints that move something in a disc gun's mesh; None without the disc."""
    base = hands[:-4] if hands.lower().endswith(".dmf") else hands
    data = V.find_file(base + ".dmf")
    if data is None:
        if any(True for _ in V.stage_vivs()):
            sys.exit(f"no {base}.dmf on the disc")
        return None
    clusters, count = struct.unpack_from(">I", data, 0x24)[0], struct.unpack_from(">I", data, 0x20)[0]
    names = V.Mesh(data).joints
    return {names[data[clusters + i * 4]] for i in range(count)}


def check(path, joints, hands):
    print(f"{path}:")
    try:
        model = Model(Path(path).read_bytes())
        if joints is not None:
            for joint in model.pieces:
                near = [j for j in sorted(joints) if j.lower() == joint.split(".")[0].lower()]
                hint = f" (did you mean {near[0]}?)" if near else ""
                gun = sorted(j for j in joints if not j.startswith(("f_", "FDI", "Palm", "Loarm")))
                need(joint in joints, f"{hands} has no joint \"{joint}\"{hint}; the gun's are {', '.join(gun)}")
    except Bad as e:
        print(f"  can't be used: {e}")
        return False
    except OSError as e:
        print(f"  can't be read: {e.strerror}")
        return False
    except (AttributeError, IndexError, KeyError, OverflowError, TypeError, ValueError, struct.error):
        print("  can't be used: its description isn't laid out as glTF's")
        return False
    total = 0
    notes = []
    for joint, piece in model.pieces.items():
        total += piece["triangles"]
        spans = ", ".join(f"{axis} {min(p[i] for p in piece['points']):+.3f} to {max(p[i] for p in piece['points']):+.3f}"
                          for i, axis in enumerate("xyz"))
        print(f"  {joint}: {piece['triangles']} triangles, {spans} m, {', '.join(piece['materials'])}")
        if piece["unlit"]:
            notes.append(f"{joint} has {piece['unlit']} vertices with no normal, which will be lit as if they faced up")
    print(f"  {total} triangles, {model.vertices} vertices, {len(model.pictures)} pictures"
          + "".join(f" {p[0]}x{p[1]}" for p in model.pictures if p))
    if total > MANY_TRIANGLES:
        notes.append(f"{total} triangles is a lot: the disc's guns have about 1000 to 2100")
    if any(p and max(p) > BIG_PICTURE for p in model.pictures):
        notes.append(f"a picture is larger than {BIG_PICTURE}, which takes memory for nothing you'd see")
    main = model.pieces.get("Weapon")
    if main and "Weapon" in model.placed:
        if any(abs(model.placed["Weapon"][r][c] - UNMOVED[r][c]) > 1e-4 for r in range(3) for c in range(4)):
            notes.append("Weapon itself is moved or turned, which the game leaves out: move what's under it instead")
        sizes = [max(p[i] for p in main["points"]) - min(p[i] for p in main["points"]) for i in range(3)]
        if sizes[1] != max(sizes):
            notes.append("Weapon isn't longest along y, where the barrel goes")
    for note in notes:
        print(f"  note: {note}")
    if joints is None:
        print("  note: the disc isn't in orig/, so the joints' names weren't checked")
    return True


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)
    c = sub.add_parser("check")
    c.add_argument("files", nargs="*")
    c.add_argument("--hands", default="spring_weapon")
    args = parser.parse_args()
    files = args.files or sorted(str(p.relative_to(ROOT)) if Path.cwd() == ROOT else str(p) for p in MODELS.glob("*.glb"))
    if not files:
        sys.exit("no models in content/models")
    joints = joints_of(args.hands)
    results = [check(f, joints, args.hands) for f in files]
    sys.exit(0 if all(results) else 1)


if __name__ == "__main__":
    main()
