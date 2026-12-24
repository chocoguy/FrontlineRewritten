#!/usr/bin/env python3
"""Builds the carrot sniper rifle, content/models/carrot_rifle.glb (ROADMAP GPM8).

    tools/carrot_rifle.py [OUT.glb]

A whole carrot is the gun: its tip is the muzzle, its leaves fan out where the player
sees them, and he holds it by a bunch of their stems, where a stock would be. A stalk
is the bolt's handle. It has no scope; zooming in shows the crosshairs all the same.

The file is an ordinary model: change it in Blender (content/models/README.md), and the
game takes the new one from the next stage on. Running this again puts the script's
back. Check either with tools/models.py. What a file has to be:
platform/src/model_file.h.

Places are in the "Weapon" joint's space, in meters, as in Blender: +y along the
barrel, +z up, +x to the right. They follow the Springfield, whose hands hold it
(measured with tools/viewmodel.py and FRONTLINE_SIGHT_JOINTS=1): its muzzle, where
its stock goes, and how thick it is where it's held. Nothing of the disc's is in it.
"""

import json
import math
import random
import struct
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "content/models/carrot_rifle.glb"

MUZZLE = (-0.006, 0.709, 0.050)     # the Springfield's "Fire" point
BOLT = (0.0001, 0.4837, 0.0420)     # where the joint "Bolt_03" stands, held ready

# The carrot, from its tip to its crown: along y, the middle's height, and how far
# it reaches to the sides and up and down. The left hand holds it from 0.15 to
# 0.31, round a stock 4 cm wide: it's slimmer there.
BODY = [
    (0.709, 0.0500, 0.0022, 0.0022),
    (0.690, 0.0495, 0.0050, 0.0050),
    (0.640, 0.0480, 0.0085, 0.0085),
    (0.560, 0.0450, 0.0125, 0.0130),
    (0.460, 0.0410, 0.0170, 0.0180),
    (0.380, 0.0370, 0.0205, 0.0215),
    (0.310, 0.0335, 0.0220, 0.0240),
    (0.230, 0.0305, 0.0235, 0.0260),
    (0.150, 0.0280, 0.0265, 0.0290),
    (0.080, 0.0260, 0.0305, 0.0320),
    (0.030, 0.0245, 0.0335, 0.0345),
    (-0.005, 0.0235, 0.0335, 0.0345),
    (-0.028, 0.0230, 0.0275, 0.0285),
    (-0.036, 0.0225, 0.0180, 0.0185),
    (-0.034, 0.0220, 0.0060, 0.0060),
]
CROWN = (-0.003, -0.034, 0.022)
# The bunch of stems the right hand holds, from -0.18 to -0.05: its middle, and how thick.
GRIP = [(-0.003, -0.030, 0.020, 0.0110), (-0.003, -0.060, 0.010, 0.0125), (-0.003, -0.105, -0.004, 0.0130),
        (-0.003, -0.150, -0.018, 0.0130), (-0.003, -0.220, -0.036, 0.0150), (-0.003, -0.300, -0.056, 0.0220)]
AROUND = 24


# --- vectors -------------------------------------------------------------------------------

def add(a, b, k=1.0):
    return tuple(p + q * k for p, q in zip(a, b))


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def unit(a):
    length = math.sqrt(sum(v * v for v in a)) or 1.0
    return tuple(v / length for v in a)


def smooth(points, steps):
    """A curve through the points (Catmull-Rom), each with any number of values."""
    out = []
    for i in range(len(points) - 1):
        p = [points[max(i - 1, 0)], points[i], points[i + 1], points[min(i + 2, len(points) - 1)]]
        for s in range(steps):
            t = s / steps
            out.append(tuple(0.5 * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t * t
                                    + (3 * b - a - 3 * c + d) * t ** 3) for a, b, c, d in zip(*p)))
    return out + [tuple(points[-1])]


# --- meshes --------------------------------------------------------------------------------

class Mesh:
    def __init__(self):
        self.points, self.normals, self.uvs, self.order = [], [], [], []

    def vertex(self, point, normal, uv):
        self.points.append(point)
        self.normals.append(unit(normal))
        self.uvs.append(uv)
        return len(self.points) - 1

    def rings(self, rings):
        """Joins rings of as many corners each: every one a list of (point, normal, uv)."""
        numbers = [[self.vertex(*v) for v in ring] for ring in rings]
        for a, b in zip(numbers, numbers[1:]):
            for i in range(len(a) - 1):
                self.order += [a[i], b[i], b[i + 1], a[i], b[i + 1], a[i + 1]]

    def blade(self, corners, uvs):
        """A flat leaf, seen from both sides."""
        n = cross(add(corners[1], corners[0], -1), add(corners[2], corners[0], -1))
        for sign in (1, -1):
            v = [self.vertex(c, tuple(sign * x for x in n), uv) for c, uv in zip(corners, uvs)]
            for i in range(1, len(v) - 1):
                self.order += [v[0], v[i], v[i + 1]] if sign > 0 else [v[0], v[i + 1], v[i]]


def tube(mesh, path, around, wrap=1.0):
    """Round about a path of (x, y, z, radius)."""
    side = None
    rings = []
    for i, (x, y, z, r) in enumerate(path):
        a, b = path[max(i - 1, 0)], path[min(i + 1, len(path) - 1)]
        ahead = unit(tuple(q - p for p, q in zip(a[:3], b[:3])))
        if side is None:
            side = unit(cross(ahead, (0.0, 0.0, 1.0) if abs(ahead[2]) < 0.9 else (1.0, 0.0, 0.0)))
        side = unit(add(side, ahead, -sum(p * q for p, q in zip(side, ahead))))
        up = cross(side, ahead)
        slope = (b[3] - a[3]) / (math.dist(a[:3], b[:3]) or 1.0)
        ring = []
        for k in range(around + 1):
            t = 2 * math.pi * k / around
            d = add(tuple(v * math.cos(t) for v in side), up, math.sin(t))
            ring.append((add((x, y, z), d, r), add(d, ahead, -slope), (wrap * k / around, i / (len(path) - 1))))
        rings.append(ring)
    mesh.rings(rings)


def body(rand):
    """The carrot, with the rings of a real one: shallow creases, not all the way round."""
    curve = smooth(BODY, 8)
    creases = [(rand.uniform(-0.01, 0.62), rand.uniform(0, 2 * math.pi), rand.uniform(0.7, 2.4), rand.uniform(0.0008, 0.0021))
               for _ in range(44)]
    middle = MUZZLE[0]

    def at(i, t):
        y, z, rx, rz = curve[i]
        dent = 0.0
        for cy, ct, wide, deep in creases:
            across = (t - ct + math.pi) % (2 * math.pi) - math.pi
            if abs(y - cy) < 0.007 and abs(across) < wide:
                dent += deep * (1 - (y - cy) ** 2 / 0.007 ** 2) * math.cos(across / wide * math.pi / 2)
        bump = 1.0 + 0.012 * math.sin(3 * t + 9 * y) + 0.010 * math.sin(2 * t - 23 * y)
        # (The gun's middle is 6 mm left at the muzzle, 3 mm at the stock.)
        x = middle + 0.003 * min(max((0.70 - y) / 0.6, 0.0), 1.0)
        dent = min(dent, 0.15 * rx)
        return (x + (rx * bump - dent) * math.cos(t), y, z + (rz * bump - dent) * math.sin(t))

    mesh = Mesh()
    rings = []
    for i in range(len(curve)):
        ring = []
        for k in range(AROUND + 1):
            t = 2 * math.pi * k / AROUND
            a, b = at(max(i - 1, 0), t), at(min(i + 1, len(curve) - 1), t)
            along = tuple(q - p for p, q in zip(a, b))
            round_ = tuple(q - p for p, q in zip(at(i, t - 0.05), at(i, t + 0.05)))
            n = cross(along, round_)
            if i == 0:
                n = (0, 1, 0)
            elif i == len(curve) - 1:
                n = (0, -1, 0)
            ring.append((at(i, t), n, (k / AROUND, (0.709 - curve[i][0]) / 0.745)))
        rings.append(ring)
    mesh.rings(rings)
    return mesh


def stalk(stem):
    """The bolt and its handle, in its own joint's space: held ready, the handle hangs
    on the right."""
    def here(x, y, z, r):
        return (x - BOLT[0], y - BOLT[1], z - BOLT[2], r)

    # Along the top of the carrot, just out of it.
    tube(stem, [here(0.006, 0.112, 0.0520, 0.0030), here(0.006, 0.108, 0.0525, 0.0058), here(0.006, -0.030, 0.0520, 0.0062),
                here(0.006, -0.046, 0.0510, 0.0052), here(0.006, -0.049, 0.0510, 0.0005)], 10)
    handle = smooth([here(0.006, -0.026, 0.0520, 0.0050), here(0.024, -0.029, 0.0510, 0.0042), here(0.040, -0.034, 0.0420, 0.0038),
                     here(0.049, -0.040, 0.0280, 0.0038), here(0.052, -0.043, 0.0160, 0.0050)], 4)
    tube(stem, handle, 9)
    x, y, z, _ = handle[-1]
    knob = [(x, y, z + 0.007 * math.cos(a), 0.0005 + 0.0078 * math.sin(a)) for a in (math.pi * i / 8 for i in range(9))]
    tube(stem, knob, 12)


def frond(leaf, stem, path, size, rand):
    """One leaf along a path of (x, y, z, radius): its rib, and on both sides smaller
    ones, each with small ones of its own, as a carrot's are."""
    tube(stem, path, 5)
    count = len(path)
    twist = rand.uniform(-0.5, 0.5)
    for i in range(count // 4, count - 1):
        here = path[i][:3]
        ahead = unit(add(path[i + 1][:3], here, -1))
        flat = unit(cross(ahead, (math.sin(twist), 0.0, math.cos(twist))))
        up = cross(flat, ahead)
        along = (i - count // 4) / max(count - 1 - count // 4, 1)
        long_ = size * (0.45 + 0.55 * math.sin(math.pi * min(0.25 + 0.75 * along, 1.0))) * rand.uniform(0.85, 1.15)
        for way in (-1, 1):
            out = unit(add(add(tuple(way * v for v in flat), ahead, 0.75), up, rand.uniform(-0.25, 0.35)))
            lobes(leaf, here, out, up, long_, rand)
    lobes(leaf, path[-2][:3], unit(add(path[-1][:3], path[-2][:3], -1)), (0.0, 0.0, 1.0), size * 0.7, rand)


def lobes(leaf, start, out, up, long_, rand):
    side = unit(cross(out, up))
    for step, way in ((0.25, -1), (0.32, 1), (0.52, -1), (0.60, 1), (0.8, 0)):
        root = add(start, out, long_ * step * 0.85)
        to = unit(add(tuple(way * v for v in side), out, 1.1)) if way else out
        reach = long_ * (0.42 if way else 0.38) * rand.uniform(0.85, 1.15)
        across = unit(cross(to, up))
        middle = add(add(root, to, reach * 0.55), up, reach * 0.12)
        wide = reach * 0.26
        leaf.blade([root, add(middle, across, -wide), add(root, to, reach), add(middle, across, wide)],
                   [(0.5, 1.0), (0.0, 0.5), (0.5, 0.0), (1.0, 0.5)])
    # Its own thin rib.
    width = tuple(v * 0.0007 for v in side)
    end = add(start, out, long_ * 0.85)
    leaf.blade([add(start, width, -1), end, add(start, width)], [(0.45, 1.0), (0.5, 0.6), (0.55, 1.0)])


def leaves(leaf, stem, rand):
    """The top. Fronds arch up and out of the crown, toward the player, with a gap in the
    middle to aim through; the rest go back in a bunch, for the right hand."""
    fronds = [  # which way they lean (0: right, 90: up, 180: left), how long
        (30, 0.078), (50, 0.104), (66, 0.116), (116, 0.100), (134, 0.088), (156, 0.066), (182, 0.052), (92, 0.040)]
    for degrees, long_ in fronds:
        a = math.radians(degrees + rand.uniform(-4, 4))
        c, s_ = math.cos(a), math.sin(a)
        start = add(CROWN, (0.013 * c, 0.0, 0.013 * s_))
        points = [(*start, 0.0024)]
        for t, out, back, rise in ((0.33, 0.24, 0.30, 0.14), (0.66, 0.40, 0.66, 0.24), (1.0, 0.50, 1.05, 0.22)):
            points.append((start[0] + long_ * out * c * 0.95, start[1] - long_ * back, start[2] + long_ * (out * s_ * 0.85 + rise * 0.6),
                           0.0024 - 0.0017 * t))
        frond(leaf, stem, smooth(points, 5), long_ * 0.29, rand)

    path = smooth(GRIP, 4)
    for ring, count in ((0.0, 1), (0.62, 7), (1.0, 12)):
        for n in range(count):
            a = 2 * math.pi * n / count + ring
            strand = []
            for i, (x, y, z, r) in enumerate(path):
                turn = a + 0.10 * i
                away = max(r - 0.0036, 0.0) * ring
                strand.append((x + away * math.cos(turn) * 1.05, y + 0.3 * away * math.sin(turn), z + away * math.sin(turn), 0.0041))
            if ring == 1.0:
                strand = [(x, y, z, r * (1.0 if y > -0.2 else 0.75)) for x, y, z, r in strand]
            tube(stem, strand, 6)
            if ring == 1.0 and n % 2 == 0:  # and the bunch's own leaves, behind him
                x, y, z, _ = strand[-1]
                far = 0.05
                frond(leaf, stem, smooth([(x, y, z, 0.0026), (x + far * 0.4 * math.cos(a), y - far * 0.6, z + far * 0.3 * math.sin(a), 0.0018),
                                          (x + far * math.cos(a), y - far * 1.2, z + far * 0.7 * math.sin(a) - 0.01, 0.0008)], 4), 0.03, rand)


# --- pictures ------------------------------------------------------------------------------
#
# Darker than they'd look on their own: the game lights what's in the player's hands
# about twice over, as the disc's pictures are made for.

def png(width, height, rows):
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    raw = b"".join(b"\0" + bytes(row) for row in rows)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">2I5B", width, height, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def mix(a, b, t):
    return tuple(p + (q - p) * t for p, q in zip(a, b))


def byte(v):
    return min(max(int(v + 0.5), 0), 255)


def skin(rand):
    """The carrot's: across it's once round, and down it's from the tip to the crown."""
    width, height = 256, 1024
    bands = [(rand.uniform(0, height), rand.uniform(0, width), rand.uniform(14, 95), rand.uniform(0.9, 2.6), rand.uniform(0.15, 0.6))
             for _ in range(170)]
    dark = [[0.0] * width for _ in range(height)]
    for cy, cx, wide, thick, deep in bands:
        sag = rand.uniform(-3, 3)
        for dx in range(-int(wide), int(wide) + 1):
            fade = math.cos(dx / wide * math.pi / 2)
            y0 = cy + sag * (dx / wide) ** 2
            for y in range(int(y0 - 3 * thick), int(y0 + 3 * thick) + 1):
                if 0 <= y < height:
                    dark[y][int(cx + dx) % width] += deep * fade * math.exp(-((y - y0) / thick) ** 2)
    streaks = [(rand.uniform(0, 2 * math.pi), rand.randint(2, 19), rand.uniform(0.2, 1.0)) for _ in range(9)]
    orange, pale, deep, green = (140, 66, 18), (172, 98, 42), (72, 30, 12), (52, 66, 26)
    rows = []
    for y in range(height):
        down = y / height
        row = bytearray()
        for x in range(width):
            a = 2 * math.pi * x / width
            streak = sum(k * math.sin(n * a + p + 2.5 * math.sin(down * 7 + p)) for p, n, k in streaks) / 9
            c = mix(orange, pale, min(max(0.35 + 1.5 * streak, 0.0), 1.0))
            c = mix(c, deep, min(dark[y][x], 0.8))
            c = mix(c, green, min(max((down - 0.945 + 0.012 * math.sin(5 * a)) * 22, 0.0), 0.85))
            grain = rand.uniform(-5, 5)
            row += bytes(byte(v + grain) for v in c)
        rows.append(row)
    return png(width, height, rows)


def stalky(rand):
    """A stem's: paler at one end, with lines along it."""
    width, height = 32, 64
    lines = [rand.uniform(-1, 1) for _ in range(width)]
    rows = []
    for y in range(height):
        row = bytearray()
        for x in range(width):
            c = mix((84, 98, 48), (44, 66, 26), y / height)
            row += bytes(byte(v * (1 + 0.16 * lines[x]) + rand.uniform(-3, 3)) for v in c)
        rows.append(row)
    return png(width, height, rows)


def leafy(rand):
    """A leaf's: its tip at the top, with a pale rib."""
    size = 64
    rows = []
    for y in range(size):
        row = bytearray()
        for x in range(size):
            c = mix((88, 104, 46), (50, 68, 30), y / size)
            rib = math.exp(-((x - size / 2) / 2.2) ** 2) + 0.35 * max(0.0, math.sin((y + abs(x - size / 2)) * 0.75)) ** 6
            c = mix(c, (110, 128, 68), min(rib, 1.0) * 0.55)
            grain = rand.uniform(-6, 6)
            row += bytes(byte(v + grain) for v in c)
        rows.append(row)
    return png(size, size, rows)


# --- the file ------------------------------------------------------------------------------

def linear(rgb):
    """A color as pictures have them, as glTF's materials do."""
    def one(v):
        v /= 255
        return v / 12.92 if v <= 0.04045 else ((v + 0.055) / 1.055) ** 2.4
    return [round(one(v), 5) for v in rgb] + [1.0]


def glb(joints, materials, by="tools/carrot_rifle.py"):
    """`joints`: name, where it stands, and its (mesh, material name) pairs; `materials`:
    name -> a picture's bytes, or a color."""
    data = bytearray()
    views, accessors = [], []

    def view(raw, target=None):
        while len(data) % 4:
            data.append(0)
        views.append({"buffer": 0, "byteOffset": len(data), "byteLength": len(raw), **({"target": target} if target else {})})
        data.extend(raw)
        return len(views) - 1

    def accessor(values, kind, part, target, **more):
        flat = [v for row in values for v in row]
        accessors.append({"bufferView": view(struct.pack(f"<{len(flat)}{'f' if part == 5126 else 'H'}", *flat), target),
                          "componentType": part, "count": len(values), "type": kind, **more})
        return len(accessors) - 1

    def turned(v):  # Blender's axes to the file's
        return (v[0], v[2], -v[1])

    root = {"asset": {"version": "2.0", "generator": by}, "scene": 0, "scenes": [{"nodes": []}],
            "nodes": [], "meshes": [], "materials": [], "images": [], "textures": [], "samplers": [{}]}
    names = list(materials)
    for name, look in materials.items():
        pbr = {"metallicFactor": 0.0, "roughnessFactor": 0.8}
        if isinstance(look, bytes):
            root["images"].append({"name": name, "mimeType": "image/png", "bufferView": view(look)})
            root["textures"].append({"source": len(root["images"]) - 1, "sampler": 0})
            pbr["baseColorTexture"] = {"index": len(root["textures"]) - 1}
        else:
            pbr["baseColorFactor"] = linear(look)
        root["materials"].append({"name": name, "pbrMetallicRoughness": pbr})
    for name, place, pieces in joints:
        prims = []
        for mesh, material in pieces:
            points = [turned(p) for p in mesh.points]
            box = {"min": [min(p[i] for p in points) for i in range(3)], "max": [max(p[i] for p in points) for i in range(3)]}
            # (The box has to be the stored numbers'.)
            box = {k: [struct.unpack("<f", struct.pack("<f", v))[0] for v in c] for k, c in box.items()}
            prims.append({"attributes": {"POSITION": accessor(points, "VEC3", 5126, 34962, **box),
                                         "NORMAL": accessor([turned(n) for n in mesh.normals], "VEC3", 5126, 34962),
                                         "TEXCOORD_0": accessor(mesh.uvs, "VEC2", 5126, 34962)},
                          "indices": accessor([(i,) for i in mesh.order], "SCALAR", 5123, 34963),
                          "material": names.index(material)})
        root["meshes"].append({"name": name, "primitives": prims})
        node = {"name": name, "mesh": len(root["meshes"]) - 1}
        if any(place):
            node["translation"] = list(turned(place))
        root["scenes"][0]["nodes"].append(len(root["nodes"]))
        root["nodes"].append(node)
    while len(data) % 4:
        data.append(0)
    root.update(buffers=[{"byteLength": len(data)}], bufferViews=views, accessors=accessors)
    text = json.dumps(root, separators=(",", ":")).encode()
    text += b" " * (-len(text) % 4)
    return (struct.pack("<4sII", b"glTF", 2, 12 + 8 + len(text) + 8 + len(data)) + struct.pack("<I4s", len(text), b"JSON") + text
            + struct.pack("<I4s", len(data), b"BIN\0") + bytes(data))


def main():
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else OUT
    rand = random.Random(1897)  # the same carrot every time
    stem, leaf, bolt = Mesh(), Mesh(), Mesh()
    carrot = body(rand)
    leaves(leaf, stem, rand)
    stalk(bolt)
    data = glb([("Weapon", (0.0, 0.0, 0.0), [(carrot, "carrot"), (stem, "stem"), (leaf, "leaf")]),
                ("Bolt_03", BOLT, [(bolt, "stem")])],
               {"carrot": skin(rand), "leaf": leafy(rand), "stem": stalky(rand)})
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(data)
    print(f"{out}: {len(data) // 1024} KB")


if __name__ == "__main__":
    main()
