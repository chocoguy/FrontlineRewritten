#!/usr/bin/env python3
"""Looks at the player's first-person guns on the disc, for Rewritten's iron
sights (docs/port/iron-sights-plan.md): lists them, draws them and suggests
where their sights are.

    tools/viewmodel.py list                     every player gun, per stage
    tools/viewmodel.py views m1_weapon          side, top and rear pictures of the
                                                gun's "Weapon" joint, with a 1 cm grid
    tools/viewmodel.py sight m1_weapon          the sight picture from the eye, with
        [--rear x,y,z --front x,y,z --relief m]  the suggested points or these
    tools/viewmodel.py suggest                  exact sight points for every gun: a rear
                                                aperture's centre or notch, a front post's tip

views and sight take --attach JOINT=<16 numbers> to add another joint's
geometry posed as the game holds it: the pistols' sights are on their slides
(Bolt_02). FRONTLINE_SIGHT_JOINTS=1 logs the poses.

A gun is named by its mesh or skeleton file without the extension
(m1_weapon, colt_weapon), or it's a soldier's gun (KAR98.MSH). Pictures go to --out (default: the current folder).

Formats, from the decomp:
- levelfile.lfc (world/LevelFile.h): resources of type 0x13 are player guns. The
  fields read here are in AnimObjFactory.cpp (AllocateObject and
  InitPlayerWeaponFromLevelContentsStruct).
- .dmf (render/DynamicMesh.h, version 6, big-endian): positions are s16 with 14
  fractional bits, in metres, each relative to the joint of the skin cluster
  its display list slot names (a list's matrices[] are cluster indices; slot
  i is PNMTXIDX i*3).
- .skl (anim/Skeleton.h, little-endian): joint names, and attach points
  (Fire, Casing) as offsets from a joint.

Only the geometry on the gun's own joint ("Weapon", or "Weapon_01" on the
pistols) is drawn: the moving parts and arms are relative to joints whose
pose this tool doesn't build, and the sights are on the gun's body.
"""

import argparse
import glob
import math
import struct
import sys
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from bsdis import read_viv  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
DATA = ROOT / "orig/GMFE69/disc/files/DATA"
RES_PLAYER_WEAPON = 0x13


# --- the disc -----------------------------------------------------------------

_vivs = {}


def stage_vivs():
    for viv in sorted(glob.glob(str(DATA / "*/*/level.viv"))):
        if viv not in _vivs:
            _vivs[viv] = read_viv(viv)
        yield Path(viv).parent.name, _vivs[viv]


def find_file(name):
    for _, files in stage_vivs():
        for key, data in files.items():
            if key.lower() == name.lower():
                return data
    return None


def player_guns(lfc):
    """The player gun resources of a levelfile.lfc, as dicts."""
    endian = "<" if struct.unpack_from("<I", lfc, 0)[0] == 1 else ">"
    _, _, count, table = struct.unpack_from(endian + "4I", lfc, 0)
    for i in range(count):
        kind, nfields, fields = struct.unpack_from(endian + "3I", lfc, table + i * 12)
        if kind != RES_PLAYER_WEAPON:
            continue
        raw = [struct.unpack_from(endian + "iI", lfc, fields + j * 8) for j in range(nfields)]

        def text(j):
            k, v = raw[j]
            return lfc[v:lfc.index(b"\0", v)].decode("latin1") if k in (0, 4) and v else None

        def real(j):
            return struct.unpack("f", struct.pack("I", raw[j][1]))[0]

        yield {
            "skeleton": text(0), "mesh": text(1), "overlay": text(3), "crosshair": text(5), "name": text(6),
            "offset": (real(9), real(10), real(11)), "turn": (real(12), real(13), real(14)),
            "fovScale": real(19), "mode": raw[20][1], "zoom": real(25), "lookSpeed": real(26),
            "recoil": (real(22), real(23), real(24)),
        }


class Skeleton:
    def __init__(self, data):
        count = struct.unpack_from("<H", data, 6)[0]
        joints = struct.unpack_from("<I", data, 0xC)[0]
        nattach, attach = struct.unpack_from("<II", data, 0x10)
        self.joints = [data[joints + i * 20 + 4:joints + i * 20 + 20].split(b"\0")[0].decode() for i in range(count)]
        self.attach = {}
        for i in range(nattach):
            e = attach + i * 0x18
            name = data[e:e + 16].split(b"\0")[0].decode()
            joint, matrix = struct.unpack_from("<II", data, e + 16)
            m = struct.unpack_from("<16f", data, matrix)
            self.attach[name] = (self.joints[joint] if joint < count else str(joint), (m[12], m[13], m[14]))

    def gun_joint(self):
        if getattr(self, "joint_override", None):
            return self.joint_override
        return self.attach["Fire"][0] if "Fire" in self.attach else "Weapon"


class Mesh:
    def __init__(self, data):
        u32 = lambda o: struct.unpack_from(">I", data, o)[0]  # noqa: E731
        if data[4] != 6:
            raise ValueError("not a version 6 .dmf")
        nclusters, clusters = u32(0x20), u32(0x24)
        nparts, parts = u32(0x28), u32(0x2C)
        ntex, texnames = u32(0x30), u32(0x34)
        njoints, jointnames = u32(0x48), u32(0x4C)
        npos, pos = u32(0x5C), u32(0x60)
        self.positions = [tuple(v / 16384 for v in struct.unpack_from(">3h", data, pos + i * 6)) for i in range(npos)]
        self.joints = [data[jointnames + i * 16:jointnames + i * 16 + 16].split(b"\0")[0].decode() for i in range(njoints)]
        self.textures = [data[texnames + i * 16:texnames + i * 16 + 16].split(b"\0")[0].decode() for i in range(ntex)]
        cluster_joint = [data[clusters + i * 4] for i in range(nclusters)]
        self.triangles = []  # (texture, joint name, (i0, i1, i2))
        for p in range(nparts):
            rec = parts + p * 0x38
            flags, tex, nlists, lists = u32(rec + 0x24), u32(rec + 0x28), u32(rec + 0x2C), u32(rec + 0x30)
            if flags & 0x100:  # morph targets
                continue
            for li in range(nlists):
                lo = lists + li * 0x12
                start, size = u32(lo), struct.unpack_from(">H", data, lo + 4)[0]
                slots = list(data[lo + 8:lo + 18])
                self._read_list(data, start, start + size * 32, slots, cluster_joint, tex)

    def attach(self, joint, matrix, into):
        """Adds a copy of `joint`'s geometry, moved by `matrix` (16 numbers,
        row vectors, as the game's [joints] log gives them), as part of
        `into`: a pistol's slide, posed on its frame as the game holds it."""
        m = [matrix[i * 4:i * 4 + 4] for i in range(4)]
        moved = {}
        for tex, j, tri in list(self.triangles):
            if j != joint:
                continue
            new = []
            for i in tri:
                if i not in moved:
                    x, y, z = self.positions[i]
                    moved[i] = len(self.positions)
                    self.positions.append(tuple(x * m[0][k] + y * m[1][k] + z * m[2][k] + m[3][k] for k in range(3)))
                new.append(moved[i])
            self.triangles.append((tex, into, tuple(new)))

    def _joint(self, slots, cluster_joint, m):
        slot = m // 3
        if slot >= len(slots) or slots[slot] >= len(cluster_joint):
            return "?"
        j = cluster_joint[slots[slot]]
        return self.joints[j] if j < len(self.joints) else str(j)

    def _read_list(self, data, o, end, slots, cluster_joint, tex):
        while o < end:
            op = data[o]
            o += 1
            if op == 0:
                continue
            prim = op & 0xF8
            count = struct.unpack_from(">H", data, o)[0]
            o += 2
            verts = []
            for _ in range(count):
                m, p, _n, _t = struct.unpack_from(">BHHH", data, o)
                o += 7
                verts.append((p, self._joint(slots, cluster_joint, m)))
            tris = []
            if prim == 0x90:
                tris = [(verts[k], verts[k + 1], verts[k + 2]) for k in range(0, count - 2, 3)]
            elif prim == 0x98:
                for k in range(count - 2):
                    a, b = (verts[k], verts[k + 1]) if k % 2 == 0 else (verts[k + 1], verts[k])
                    tris.append((a, b, verts[k + 2]))
            elif prim == 0xA0:
                tris = [(verts[0], verts[k], verts[k + 1]) for k in range(1, count - 1)]
            elif prim == 0x80:
                for k in range(0, count - 3, 4):
                    tris += [(verts[k], verts[k + 1], verts[k + 2]), (verts[k], verts[k + 2], verts[k + 3])]
            else:
                raise ValueError(f"display list op {op:#x}")
            for a, b, c in tris:
                # A triangle belongs to a joint when all its corners do.
                joint = a[1] if a[1] == b[1] == c[1] else None
                self.triangles.append((tex, joint, (a[0], b[0], c[0])))


class StaticModel:
    """A .msh as a gun held by its joint "Weapon": a soldier's gun, in the hands of
    one of ours (game/weapons/NewGuns.cpp). The structs are in render/StaticMesh.h."""

    def __init__(self, data):
        u32 = lambda o: struct.unpack_from(">I", data, o)[0]  # noqa: E731
        self.joints, self.textures, self.positions, self.triangles = ["Weapon"], [], [], []
        for c in range(u32(0x1C)):
            chunk = u32(0x18) + c * 0x20
            material, li = u32(chunk + 4), u32(chunk + 8)
            if li == 0:
                continue
            flags, count, positions, order = u32(li), u32(li + 0xC), u32(li + 0x10), u32(li + 0x20) + 0x34
            size = 1 if flags & 1 else 2  # of each of a corner's four numbers
            first = len(self.positions)
            for i in range(count):
                at = int.from_bytes(data[order + i * 4 * size:order + i * 4 * size + size], "big")
                self.positions.append(struct.unpack_from(">3f", data, positions + at * 12))
            for i in range(0, count - 2, 1 if flags & 4 else 3):
                tri = (first + i, first + i + 1, first + i + 2)
                self.triangles.append((material, "Weapon", tri if not flags & 4 or i % 2 == 0 else (tri[1], tri[0], tri[2])))


class StaticSkeleton(Skeleton):
    def __init__(self, mesh):
        ahead = max(mesh.positions, key=lambda p: p[1])
        self.joints, self.attach = ["Weapon"], {"Fire": ("Weapon", ahead)}


def load_gun(name, joint=None, attach=None):
    if name.lower().endswith(".msh"):
        data = find_file(name)
        if data is None:
            sys.exit(f"no {name} on the disc")
        mesh = StaticModel(data)
        return mesh, StaticSkeleton(mesh)
    base = name[:-4] if name.lower().endswith((".dmf", ".skl")) else name
    mesh_data = find_file(base + ".dmf")
    if mesh_data is None:
        sys.exit(f"no {base}.dmf on the disc")
    skel_name = base
    for _, files in stage_vivs():
        for gun in player_guns(files["levelfile.lfc"]):
            if gun["mesh"] and gun["mesh"].lower() == base.lower() + ".dmf":
                skel_name = gun["skeleton"][:-4]
                break
    skel_data = find_file(skel_name + ".skl")
    if skel_data is None:
        sys.exit(f"no {skel_name}.skl on the disc")
    skel = Skeleton(skel_data)
    skel.joint_override = joint
    mesh = Mesh(mesh_data)
    for spec in attach or []:
        name, numbers = spec.split("=", 1)
        mesh.attach(name, [float(v) for v in numbers.split(",")], skel.gun_joint())
    return mesh, skel


# --- geometry -----------------------------------------------------------------

def sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def norm(a):
    length = math.sqrt(dot(a, a)) or 1.0
    return (a[0] / length, a[1] / length, a[2] / length)


def axis_vector(i, sign=1.0):
    v = [0.0, 0.0, 0.0]
    v[i] = sign
    return tuple(v)


def gun_frame(mesh, skel):
    """The gun's barrel axis (toward the muzzle) and up axis, in its joint's
    space. The barrel is the Fire point's main axis. Of the other two, the
    gun is thin sideways and tall up and down (grips, stocks, magazines);
    up is the shorter side of the tall one (sights stand a little above the
    barrel, the grip hangs well below)."""
    joint = skel.gun_joint()
    pts = gun_points(mesh, joint)
    if not pts:
        raise ValueError(f"no geometry on joint {joint}")
    fire_joint, fire = skel.attach.get("Fire", (joint, (0.0, 1.0, 0.0)))
    if fire_joint != joint:
        # Another joint (a pistol's slide): its longest axis, toward the
        # end farther from its origin, stands in for the barrel.
        extent = lambda i: max(p[i] for p in pts) - min(p[i] for p in pts)  # noqa: E731
        i = max(range(3), key=extent)
        far = max(pts, key=lambda p: abs(p[i]))[i]
        fire = tuple(far if k == i else sum(p[k] for p in pts) / len(pts) for k in range(3))
    barrel = max(range(3), key=lambda i: abs(fire[i]))
    barrel_v = axis_vector(barrel, 1.0 if fire[barrel] >= 0 else -1.0)
    others = [i for i in range(3) if i != barrel]
    tall = max(others, key=lambda i: max(p[i] for p in pts) - min(p[i] for p in pts))
    above = max(p[tall] for p in pts) - fire[tall]
    below = fire[tall] - min(p[tall] for p in pts)
    return barrel_v, axis_vector(tall, 1.0 if above <= below else -1.0), fire


def gun_points(mesh, joint):
    used = {i for _, j, tri in mesh.triangles if j == joint for i in tri}
    return [mesh.positions[i] for i in sorted(used)]


def suggest(mesh, skel):
    """Suggested rear and front sight points: the tops of the gun's body
    near the muzzle and over the receiver, on its centre line."""
    barrel, up, fire = gun_frame(mesh, skel)
    pts = gun_points(mesh, skel.gun_joint())
    side = cross(barrel, up)
    along = [dot(p, barrel) for p in pts]
    muzzle = dot(fire, barrel)
    back = min(along)
    length = muzzle - back
    centre = sum(dot(p, side) for p in pts) / len(pts)

    def top(lo, hi):
        sel = [p for p, s in zip(pts, along) if lo <= s <= hi and abs(dot(p, side) - centre) < 0.02]
        if not sel:
            return None
        return max(sel, key=lambda p: dot(p, up))

    front = top(muzzle - 0.12 * length, muzzle + 0.03)
    rear = top(back + 0.15 * length, muzzle - 0.3 * length)

    def on_line(p):
        if p is None:
            return None
        # Centred sideways, at the top's height and place along the barrel.
        s, h = dot(p, barrel), dot(p, up)
        return tuple(round(barrel[i] * s + up[i] * h + side[i] * centre, 4) for i in range(3))

    return on_line(rear), on_line(front), up



# --- exact sight points ---------------------------------------------------------
#
# suggest() only takes the tops of the gun's body, which lands on whatever
# stands highest: the M1's rear sight ears instead of its aperture. exact()
# looks at the sights' outlines as the eye sees them (from behind, along the
# barrel):
# - the front sight: a post's tip, or with only two protective wings (the
#   M1's front sight has no blade), the middle of the gap at the wings' tops;
# - the rear sight: an aperture's hole centre; a notch's middle at its
#   shoulders' height; or, with neither (a shotgun's flat receiver), the top
#   straight behind the front sight.

RES = 0.0001  # outline resolution: 0.1 mm


def outline(mesh, joint, frame, lo, hi, side_c, up_lo, up_hi, half_width=0.02):
    """The outline, seen from behind, of the gun's parts lying wholly between
    `lo` and `hi` along the barrel: rows from up_lo (bottom) to up_hi, columns
    across side_c +- half_width. True where something is."""
    barrel, up, side = frame
    cols = int(2 * half_width / RES) + 1
    rows = int((up_hi - up_lo) / RES) + 1
    grid = [bytearray(cols) for _ in range(rows)]
    pos = mesh.positions
    for _, j, tri in mesh.triangles:
        if j != joint:
            continue
        pts = [pos[i] for i in tri]
        if not all(lo <= dot(p, barrel) <= hi for p in pts):
            continue
        sc = [((dot(p, side) - side_c + half_width) / RES, (dot(p, up) - up_lo) / RES) for p in pts]
        (ax, ay), (bx, by), (cx, cy) = sc
        den = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy)
        if abs(den) < 1e-9:
            # Edge-on: mark its edges so thin plates still show.
            for (x0, y0), (x1, y1) in ((sc[0], sc[1]), (sc[1], sc[2]), (sc[2], sc[0])):
                n = int(max(abs(x1 - x0), abs(y1 - y0))) + 1
                for k in range(n + 1):
                    x, y = int(x0 + (x1 - x0) * k / n), int(y0 + (y1 - y0) * k / n)
                    if 0 <= x < cols and 0 <= y < rows:
                        grid[y][x] = 1
            continue
        for y in range(max(int(min(ay, by, cy)), 0), min(int(max(ay, by, cy)) + 1, rows - 1) + 1):
            for x in range(max(int(min(ax, bx, cx)), 0), min(int(max(ax, bx, cx)) + 1, cols - 1) + 1):
                w0 = ((by - cy) * (x - cx) + (cx - bx) * (y - cy)) / den
                w1 = ((cy - ay) * (x - cx) + (ax - cx) * (y - cy)) / den
                if w0 >= -0.02 and w1 >= -0.02 and 1 - w0 - w1 >= -0.02:
                    grid[y][x] = 1
    return grid


def holes(grid):
    """Empty regions the outline encloses, as (pixel count, mean col, mean row)."""
    rows, cols = len(grid), len(grid[0])
    seen = [bytearray(cols) for _ in range(rows)]
    stack = [(r, c) for r in range(rows) for c in (0, cols - 1)] + [(r, c) for c in range(cols) for r in (0, rows - 1)]
    while stack:
        r, c = stack.pop()
        if 0 <= r < rows and 0 <= c < cols and not grid[r][c] and not seen[r][c]:
            seen[r][c] = 1
            stack += [(r + 1, c), (r - 1, c), (r, c + 1), (r, c - 1)]
    found = []
    for r0 in range(rows):
        for c0 in range(cols):
            if grid[r0][c0] or seen[r0][c0]:
                continue
            seen[r0][c0] = 1
            stack, n, sr, sc = [(r0, c0)], 0, 0, 0
            while stack:
                r, c = stack.pop()
                n, sr, sc = n + 1, sr + r, sc + c
                for rr, cc in ((r + 1, c), (r - 1, c), (r, c + 1), (r, c - 1)):
                    if 0 <= rr < rows and 0 <= cc < cols and not grid[rr][cc] and not seen[rr][cc]:
                        seen[rr][cc] = 1
                        stack.append((rr, cc))
            found.append((n, sc / n, sr / n))
    return found


def profile(grid):
    """Each column's top row, or None where the column is empty."""
    tops = []
    for c in range(len(grid[0])):
        top = None
        for r in range(len(grid) - 1, -1, -1):
            if grid[r][c]:
                top = r
                break
        tops.append(top)
    return tops


def clusters(cols):
    """Runs of consecutive column numbers."""
    runs = []
    for c in cols:
        if runs and c <= runs[-1][-1] + 2:
            runs[-1].append(c)
        else:
            runs.append([c])
    return runs


def exact(mesh, skel):
    """Exact rear and front sight points (joint space) and how they were found."""
    barrel, up, fire = gun_frame(mesh, skel)
    side = cross(barrel, up)
    frame = (barrel, up, side)
    joint = skel.gun_joint()
    pts = gun_points(mesh, joint)
    along = [dot(p, barrel) for p in pts]
    muzzle, back = dot(fire, barrel), min(along)
    length = muzzle - back
    centre = sum(dot(p, side) for p in pts) / len(pts)
    rough_rear, rough_front, _ = suggest(mesh, skel)
    hw = 0.02

    def to_joint(s_along, s_side, s_up):
        return tuple(round(barrel[i] * s_along + side[i] * s_side + up[i] * s_up, 5) for i in range(3))

    # The front sight.
    f_along = dot(rough_front, barrel)
    f_top = dot(rough_front, up)
    lo, hi = f_along - 0.04, f_along + 0.04
    up_lo = f_top - 0.03
    grid = outline(mesh, joint, frame, lo, hi, centre, up_lo, f_top + 0.002, hw)
    tops = profile(grid)
    filled = [c for c, t in enumerate(tops) if t is not None]
    if not filled:
        raise ValueError("no front sight outline")
    best = max(tops[c] for c in filled)
    peaks = clusters([c for c in filled if tops[c] >= best - 5])
    if len(peaks) >= 2:
        # Wings: is there a post between the two nearest the centre line?
        mid_c = (centre - centre + hw) / RES
        peaks.sort(key=lambda run: abs((run[0] + run[-1]) / 2 - mid_c))
        a, b = sorted(peaks[:2], key=lambda run: run[0])
        gap = [c for c in range(a[-1] + 1, b[0]) if tops[c] is not None]
        post = max((tops[c] for c in gap), default=None)
        if post is not None and post >= best - 60:
            tip_cols = [c for c in gap if tops[c] >= post - 2]
            f_kind, f_col, f_row = "post between wings", sum(tip_cols) / len(tip_cols), post
        else:
            f_kind, f_col, f_row = "wings (no post)", (a[-1] + b[0]) / 2, best
    else:
        run = peaks[0]
        f_kind, f_col, f_row = "post", (run[0] + run[-1]) / 2, best
    f_side = centre - hw + f_col * RES
    f_up = up_lo + f_row * RES
    front = to_joint(f_along, f_side, f_up)

    # The rear sight.
    r_along = dot(rough_rear, barrel)
    r_top = dot(rough_rear, up)
    up_lo = r_top - 0.03
    grid = outline(mesh, joint, frame, r_along - 0.025, r_along + 0.025, centre, up_lo, r_top + 0.002, hw)
    found = [h for h in holes(grid) if h[0] >= 15]
    # An aperture: the hole nearest the front sight's line, above the receiver.
    if found:
        f_c = (f_side - centre + hw) / RES
        n, col, row = min(found, key=lambda h: abs(h[1] - f_c) + abs(h[2] - (f_up - up_lo) / RES) * 0.5)
        r_kind, r_side, r_up = f"aperture ({n * RES * RES * 1e6:.1f} mm2)", centre - hw + col * RES, up_lo + row * RES
    else:
        tops = profile(grid)
        f_c = int(round((f_side - centre + hw) / RES))
        band = [c for c in range(max(f_c - 60, 0), min(f_c + 61, len(tops))) if tops[c] is not None]
        notch = None
        for c in sorted(band, key=lambda c: tops[c]):
            left = [tops[k] for k in range(max(c - 50, 0), c) if tops[k] is not None]
            right = [tops[k] for k in range(c + 1, min(c + 51, len(tops))) if tops[k] is not None]
            if left and right and max(left) >= tops[c] + 8 and max(right) >= tops[c] + 8:
                notch = (c, max(left), max(right))
                break
        if notch is not None:
            c, lmax, rmax = notch
            shoulder = min(lmax, rmax)
            lcol = max(k for k in range(max(c - 50, 0), c) if tops[k] is not None and tops[k] >= shoulder)
            rcol = min(k for k in range(c + 1, min(c + 51, len(tops))) if tops[k] is not None and tops[k] >= shoulder)
            r_kind, r_side, r_up = "notch", centre - hw + (lcol + rcol) / 2 * RES, up_lo + shoulder * RES
        else:
            col = f_c if 0 <= f_c < len(tops) and tops[f_c] is not None else min(band, key=lambda k: abs(k - f_c))
            r_kind, r_side, r_up = "flat top", centre - hw + col * RES, up_lo + tops[col] * RES
    rear = to_joint(r_along, r_side, r_up)
    return rear, front, up, r_kind, f_kind

# --- pictures -----------------------------------------------------------------

def write_png(path, width, height, pixels):
    raw = b"".join(b"\0" + bytes(pixels[y * width * 3:(y + 1) * width * 3]) for y in range(height))

    def chunk(tag, body):
        return struct.pack(">I", len(body)) + tag + body + struct.pack(">I", zlib.crc32(tag + body) & 0xFFFFFFFF)

    header = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    Path(path).write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(raw, 9)) +
                           chunk(b"IEND", b""))


COLOURS = [(200, 170, 120), (140, 160, 200), (170, 200, 150), (210, 140, 140), (200, 200, 120), (160, 140, 200)]


class Canvas:
    def __init__(self, width, height, background=(40, 44, 52)):
        self.w, self.h = width, height
        self.px = list(background) * (width * height)
        self.depth = [-1e30] * (width * height)

    def put(self, x, y, colour):
        if 0 <= x < self.w and 0 <= y < self.h:
            i = (y * self.w + x) * 3
            self.px[i:i + 3] = colour

    def triangle(self, a, b, c, colour):
        den = (b[1] - c[1]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[1] - c[1])
        if abs(den) < 1e-9:
            return
        x0, x1 = max(int(min(a[0], b[0], c[0])), 0), min(int(max(a[0], b[0], c[0])) + 1, self.w - 1)
        y0, y1 = max(int(min(a[1], b[1], c[1])), 0), min(int(max(a[1], b[1], c[1])) + 1, self.h - 1)
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                w0 = ((b[1] - c[1]) * (x - c[0]) + (c[0] - b[0]) * (y - c[1])) / den
                w1 = ((c[1] - a[1]) * (x - c[0]) + (a[0] - c[0]) * (y - c[1])) / den
                w2 = 1 - w0 - w1
                if w0 < -0.002 or w1 < -0.002 or w2 < -0.002:
                    continue
                z = w0 * a[2] + w1 * b[2] + w2 * c[2]
                i = y * self.w + x
                if z > self.depth[i]:
                    self.depth[i] = z
                    self.px[i * 3:i * 3 + 3] = colour

    def hline(self, y, colour, dash=0):
        for x in range(self.w):
            if not dash or (x // dash) % 2 == 0:
                self.put(x, y, colour)

    def vline(self, x, colour, dash=0):
        for y in range(self.h):
            if not dash or (y // dash) % 2 == 0:
                self.put(x, y, colour)

    def cross(self, x, y, colour, size=7):
        x, y = int(round(x)), int(round(y))
        for d in range(-size, size + 1):
            self.put(x + d, y, colour)
            self.put(x, y + d, colour)

    def save(self, path):
        write_png(path, self.w, self.h, self.px)


def shade(mesh, tri, view):
    a, b, c = (mesh.positions[i] for i in tri)
    n = norm(cross(sub(b, a), sub(c, a)))
    return 0.35 + 0.65 * abs(dot(n, view))


MARKS = {"Fire": (255, 80, 80), "Casing": (90, 160, 255), "rear": (90, 230, 120), "front": (255, 220, 60)}


def ortho_view(mesh, skel, joint, right, up, toward, path, marks, width=1100, height=520):
    """An orthographic picture looking along -toward, with `right` and `up`
    on screen, and a grid every centimetre (every 5 cm brighter, the joint's
    origin brightest)."""
    pts = gun_points(mesh, joint)
    us = [dot(p, right) for p in pts]
    vs = [dot(p, up) for p in pts]
    u0, u1, v0, v1 = min(us), max(us), min(vs), max(vs)
    scale = min((width - 40) / max(u1 - u0, 1e-6), (height - 40) / max(v1 - v0, 1e-6))
    ox = (width - (u1 - u0) * scale) / 2 - u0 * scale
    oy = (height - (v1 - v0) * scale) / 2 - v0 * scale

    def screen(p):
        return (dot(p, right) * scale + ox, height - (dot(p, up) * scale + oy), dot(p, toward))

    canvas = Canvas(width, height)
    for cm in range(-200, 201):
        x = int(round(cm * 0.01 * scale + ox))
        y = int(round(height - (cm * 0.01 * scale + oy)))
        colour = (120, 120, 140) if cm == 0 else (70, 74, 86) if cm % 5 == 0 else (52, 56, 66)
        if 0 <= x < width:
            canvas.vline(x, colour)
        if 0 <= y < height:
            canvas.hline(y, colour)
    for tex, j, tri in mesh.triangles:
        if j != joint:
            continue
        colour = [int(k * shade(mesh, tri, toward)) for k in COLOURS[tex % len(COLOURS)]]
        canvas.triangle(*(screen(mesh.positions[i]) for i in tri), colour)
    for name, p in marks.items():
        if p is not None:
            x, y, _ = screen(p)
            canvas.cross(x, y, MARKS.get(name, (255, 255, 255)))
    canvas.save(path)
    return scale


def sight_picture(mesh, skel, rear, front, up, relief, path, width=960, height=540, half_fov=20.0):
    """The gun's body seen from the eye, `relief` behind the rear sight on
    the sight line, with the picture's centre marked."""
    joint = skel.gun_joint()
    d = norm(sub(front, rear))
    u = norm(sub(up, tuple(d[i] * dot(up, d) for i in range(3))))
    r = cross(d, u)
    eye = tuple(rear[i] - d[i] * relief for i in range(3))
    f = (height / 2) / math.tan(math.radians(half_fov))

    def screen(p):
        q = sub(p, eye)
        z = dot(q, d)
        if z < 0.003:
            return None
        return (width / 2 + dot(q, r) / z * f, height / 2 - dot(q, u) / z * f, 1 / z)

    canvas = Canvas(width, height, background=(96, 120, 140))
    for tex, j, tri in mesh.triangles:
        if j != joint:
            continue
        s = [screen(mesh.positions[i]) for i in tri]
        if None in s:
            continue
        colour = [int(k * shade(mesh, tri, d)) for k in COLOURS[tex % len(COLOURS)]]
        canvas.triangle(*s, colour)
    for x in range(width):
        if (x // 6) % 2 == 0:
            canvas.put(x, height // 2, (255, 70, 70))
    for y in range(height):
        if (y // 6) % 2 == 0:
            canvas.put(width // 2, y, (255, 70, 70))
    canvas.save(path)


# --- commands -----------------------------------------------------------------

MODE_NAMES = {0: "no aim", 2: "zoom", 3: "scope"}


def cmd_list(_args):
    seen = {}
    for stage, files in stage_vivs():
        for gun in player_guns(files["levelfile.lfc"]):
            key = (gun["name"], gun["mesh"])
            if key not in seen:
                seen[key] = (gun, [])
            if stage not in seen[key][1]:
                seen[key][1].append(stage)
    print(f"{'gun':16} {'mesh':28} {'skeleton':22} {'aim':7} {'zoom':>5} {'look':>5}  stages")
    for (name, mesh), (gun, stages) in seen.items():
        print(f"{str(name):16} {str(mesh):28} {str(gun['skeleton']):22} {MODE_NAMES.get(gun['mode'], gun['mode']):7} "
              f"{gun['zoom']:5.1f} {gun['lookSpeed']:5.2f}  {','.join(stages)}")


def parse_point(text):
    parts = [float(v) for v in text.split(",")]
    if len(parts) != 3:
        raise argparse.ArgumentTypeError("x,y,z")
    return tuple(parts)


def resolve(args, mesh, skel):
    # Points given on the command line win; a scope has no iron sights for
    # exact() to find, so its points must be given.
    try:
        rear, front, up, _, _ = exact(mesh, skel)
    except ValueError:
        if args.rear is None or args.front is None:
            raise
        rear, front = None, None
        _, up, _ = gun_frame(mesh, skel)
    return args.rear or rear, args.front or front, up


def fmt(p):
    return "none" if p is None else "(" + ", ".join(f"{v:+.4f}" for v in p) + ")"


def cmd_views(args):
    mesh, skel = load_gun(args.gun, args.joint, args.attach)
    joint = skel.gun_joint()
    barrel, up, _ = gun_frame(mesh, skel)
    side = cross(barrel, up)
    rear, front, _ = resolve(args, mesh, skel)
    marks = {name: p for name, (j, p) in skel.attach.items() if j == joint}
    marks.update({"rear": rear, "front": front})
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    base = Path(args.gun).stem
    ortho_view(mesh, skel, joint, barrel, up, side, out / f"{base}_side.png", marks)
    ortho_view(mesh, skel, joint, barrel, side, up, out / f"{base}_top.png", marks)
    ortho_view(mesh, skel, joint, side, up, tuple(-v for v in barrel), out / f"{base}_rear.png", marks, 600, 600)
    print(f"{base}: joint {joint}, barrel {barrel}, up {up}; grid 1 cm")
    for name, p in marks.items():
        print(f"  {name:7} {fmt(p)}")
    print(f"  pictures: {out / base}_{{side,top,rear}}.png "
          "(marks: Fire red, Casing blue, rear sight green, front sight yellow)")


def cmd_sight(args):
    mesh, skel = load_gun(args.gun, args.joint, args.attach)
    rear, front, up = resolve(args, mesh, skel)
    if rear is None or front is None:
        sys.exit("no sight points: pass --rear and --front")
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    path = out / f"{Path(args.gun).stem}_sight.png"
    sight_picture(mesh, skel, rear, front, up, args.relief, path, half_fov=args.fov)
    print(f"rear {fmt(rear)} front {fmt(front)} up {up} relief {args.relief}: {path}")


def cmd_suggest(_args):
    done = set()
    for _, files in stage_vivs():
        for gun in player_guns(files["levelfile.lfc"]):
            skel = gun["skeleton"]
            if gun["mode"] == 0 or skel in done:
                continue
            done.add(skel)
            mesh, sk = load_gun(gun["mesh"])
            try:
                rear, front, up, r_kind, f_kind = exact(mesh, sk)
            except ValueError as error:
                print(f"{gun['name']:16} {skel:22} joint {sk.gun_joint():10} {error}")
                continue
            print(f"{gun['name']:16} {skel:22} joint {sk.gun_joint():10} rear {fmt(rear)} {r_kind}; "
                  f"front {fmt(front)} {f_kind}; up {up}")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub_parsers = parser.add_subparsers(dest="command", required=True)
    sub_parsers.add_parser("list").set_defaults(run=cmd_list)
    sub_parsers.add_parser("suggest").set_defaults(run=cmd_suggest)
    for name, run in (("views", cmd_views), ("sight", cmd_sight)):
        p = sub_parsers.add_parser(name)
        p.add_argument("gun")
        p.add_argument("--rear", type=parse_point)
        p.add_argument("--front", type=parse_point)
        p.add_argument("--relief", type=float, default=0.09)
        p.add_argument("--fov", type=float, default=20.0, help="sight: the picture's half-angle in degrees")
        p.add_argument("--joint", help="the joint the sights are on (default: the Fire point's)")
        p.add_argument("--attach", action="append", metavar="JOINT=m00,...,m33",
                       help="add a joint's geometry posed on the gun's joint (the [joints] log of "
                            "FRONTLINE_SIGHT_JOINTS=1); repeatable")
        p.add_argument("--out", default=".")
        p.set_defaults(run=run)
    args = parser.parse_args()
    args.run(args)


if __name__ == "__main__":
    main()
