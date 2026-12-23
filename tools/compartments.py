#!/usr/bin/env python3
"""A stage's compartments: the pieces its walls, floors and collision come in
(ROADMAP E4; docs/port/load-levels-plan.md).

    tools/compartments.py                 every stage, a line each
    tools/compartments.py 6_2             one stage: each compartment, and what its loaders name
    tools/compartments.py check           the facts that loading whole stages relies on, over
                                          every stage; exit 1 if one fails

Stages are disc folders (6_2 is D-Day's second stage, not mission 6).

The GameCube held four compartments at a time. A stage starts with 0-3, and
walking into a loader (a .bpd record of class CompartmentLoader) names the four
wanted from there on, at 0x34. Now all are loaded and shown, which ones are never
wanted together matters: if they also share a place, one may run through the
other's rooms. A flat wall is enough, and it's solid. The game keeps such pairs
apart (kApart in game/world/WorldObject.cpp). FRONTLINE_WORLD_TOUR
(game/world/WorldTour.h) looks for the same from inside the game.

The formats:
- levelfile.lfc, resource type 0: field 0 is a file's name, field 1 twice the
  compartment's number, plus one for the geometry (game/world/LevelFile.cpp).
- comp.viv holds the files: .cpt geometry (game/world/Compartment.h) and .cdb
  collision (game/collision/CollisionDatabase.h), big-endian.
"""

import argparse
import itertools
import multiprocessing
import re
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import bpd as B  # noqa: E402
from assets import lfc_records  # noqa: E402
from bsdis import read_viv  # noqa: E402

LOADER = 0x4D078F23
START = {0, 1, 2, 3}
MAX_COMPARTMENTS = 32  # CPT_MAX_COMPARTMENTS
MAX_SWAPS = 512        # CPT_MAX_TEXSWAPS
CELL = 1.0             # the grid that says whether two share a place

REACH = 0.1            # kReach in game/world/WorldVolume.cpp: how near a test must come to a compartment

# The compartments that share a place, though the disc never wants them together,
# and don't get in each other's way: looked at one by one.
HARMLESS = {"3_2": {(4, 8)}}  # the corner of two houses


def kept_apart(name):
    """The pairs of a stage that the game never shows together."""
    source = (B.ROOT / "game/world/WorldObject.cpp").read_text()
    table = source[source.index("const SApart kApart[] = {"):]
    pairs = set()
    for m, s, one, bits in re.findall(r"^    \{(\d+), (\d+), (\d+), (0x[0-9A-Fa-f]+)\},", table[:table.index("};")], re.M):
        if f"{m}_{s}" == name:
            pairs |= {tuple(sorted((int(one), i))) for i in range(MAX_COMPARTMENTS) if int(bits, 16) >> i & 1}
    return pairs


def read_archive(path):
    """name -> bytes, from either kind of archive (2_2's comp.viv is the older BIGF)."""
    d = Path(path).read_bytes()
    if d[:4] != b"BIGF":
        return read_viv(path)
    files, at = {}, 16
    for _ in range(struct.unpack_from(">I", d, 8)[0]):
        offset, size = struct.unpack_from(">2I", d, at)
        end = d.index(b"\0", at + 8)
        files[d[at + 8:end].decode("latin1").lower()] = d[offset:offset + size]
        at = end + 1
    return files


def collision_triangles(d):
    count, first, triangles, table = (struct.unpack_from(">I", d, o)[0] for o in (0x8, 0xC, 0x10, 0x24))
    v = struct.unpack_from(f">{count * 3}f", d, first)
    out = []
    for t in range(triangles):
        corners = struct.unpack_from(">3I", d, table + t * 0x10)
        out.append(tuple(v[(c - first) // 4:(c - first) // 4 + 3] for c in corners))
    return out


def drawn_triangles(d):
    """Every strip's, those of the chunks that swap textures too."""
    chunks, num_chunks, nodes, num_nodes = struct.unpack_from(">4I", d, 0x18)
    lists = [struct.unpack_from(">I", d, chunks + i * 0x14 + 0xC)[0] for i in range(num_chunks)]
    for n in range(num_nodes):
        swaps, count = struct.unpack_from(">2I", d, nodes + n * 0x70 + 0x50)
        lists += [struct.unpack_from(">I", d, swaps + i * 0x2C + 0xC)[0] for i in range(count)]
    out = []
    for at in lists:
        if at == 0:
            continue
        flags, count, positions = struct.unpack_from(">2HI", d, at)
        strip = struct.unpack_from(">I", d, at + 0x14)[0] + 0x34
        # Four indices a vertex, the position's first.
        index = struct.unpack_from(f">{count * 4}{'H' if flags & 1 else 'B'}", d, strip)[::4]
        v = [struct.unpack_from(">3f", d, positions + i * 12) for i in index]
        out += [t for t in zip(v, v[1:], v[2:]) if t[0] != t[1] and t[1] != t[2] and t[0] != t[2]]
    return out


def bounds(triangles):
    return [(min(p[k] for t in triangles for p in t), max(p[k] for t in triangles for p in t)) for k in range(3)]


def cells(triangles, box):
    """The grid's cells in `box` that the triangles pass through: each is halved until it's
    smaller than a cell, and pieces outside the box are dropped on the way."""
    out = set()
    stack = list(triangles)
    small = (CELL * 0.7) ** 2
    while stack:
        a, b, c = stack.pop()
        if any(max(a[k], b[k], c[k]) < lo or min(a[k], b[k], c[k]) > hi for k, (lo, hi) in enumerate(box)):
            continue
        edges = [sum((p[k] - q[k]) ** 2 for k in range(3)) for p, q in ((a, b), (b, c), (c, a))]
        longest = max(edges)
        if longest <= small:
            for p in (a, b, c):
                if all(lo <= p[k] <= hi for k, (lo, hi) in enumerate(box)):
                    out.add(tuple(int(x // CELL) for x in p))
            continue
        if edges[1] == longest:
            a, b, c = b, c, a
        elif edges[2] == longest:
            a, b, c = c, a, b
        m = tuple((a[k] + b[k]) / 2 for k in range(3))
        stack += [(a, m, c), (m, b, c)]
    return out


class Stage:
    def __init__(self, name):
        self.name = name
        folder = B.stage_viv(B.DEFAULT_DISC, name).parent
        archive = read_archive(folder / "comp.viv")
        level = read_viv(folder / "level.viv")
        self.missing = []
        self.files = {}  # number -> {"cdb": bytes, "cpt": bytes}
        for kind, fields in lfc_records(level["levelfile.lfc"]):
            if kind == 0:
                file = archive.get(str(fields[0]).lower())
                if file is None:
                    self.missing.append(fields[0])
                else:
                    self.files.setdefault(fields[1] // 2, {})["cpt" if fields[1] & 1 else "cdb"] = file
        self.missing += [f"half of {n}" for n, f in self.files.items() if len(f) != 2]
        self.numbers = sorted(self.files)
        b = B.load(B.DEFAULT_DISC, name)
        self.loaders = [(r, struct.unpack_from("<4h", b.d, r["offset"] + 0x34))
                        for r in b.records if r["classCRC"] == LOADER]
        self.sets = [START] + [set(s) for _, s in self.loaders]

    def size(self, n):
        return sum(len(f) for f in self.files[n].values())

    def swaps(self, n):
        return struct.unpack_from(">I", self.files[n]["cpt"], 0x2C)[0]

    def same_space(self):
        """[(a, b, cells, span)] of the pairs never wanted together that share cells; `span` is
        how many cells those reach over along each axis."""
        together = {p for s in self.sets for p in itertools.combinations(sorted(s), 2)}
        drawn, out = {}, []
        for a, b in itertools.combinations(self.numbers, 2):
            if (a, b) in together:
                continue
            for n in (a, b):
                if n not in drawn:
                    t = drawn_triangles(self.files[n]["cpt"])
                    drawn[n] = (t, bounds(t))
            box = [(max(p[0], q[0]), min(p[1], q[1])) for p, q in zip(drawn[a][1], drawn[b][1])]
            if any(lo > hi for lo, hi in box):
                continue
            shared = cells(drawn[a][0], box) & cells(drawn[b][0], box)
            if shared:
                span = [max(c[k] for c in shared) - min(c[k] for c in shared) + 1 for k in range(3)]
                out.append((a, b, len(shared), span))
        return out


def outside_bounds(d):
    """How far a .cdb's triangles reach past the box the game skips it by (CCDBObject::Init)."""
    v = struct.unpack_from(">15f", d, 0x38)
    size, axes, center = v[:3], (v[3:6], v[6:9], v[9:12]), v[12:15]
    half = [sum(size[a] * abs(axes[a][k]) for a in range(3)) / 2 for k in range(3)]
    return max((abs(p[k] - center[k]) - half[k] for t in collision_triangles(d) for p in t for k in range(3)),
               default=0.0)


def survey(name):
    """(the stage's line, what's wrong with it)"""
    s = Stage(name)
    n = len(s.numbers)
    problems = [f"{f} is missing" for f in s.missing]
    if s.numbers != list(range(n)):
        problems.append(f"numbers have gaps: {s.numbers}")
    if n > MAX_COMPARTMENTS:
        problems.append(f"{n} compartments, the game has room for {MAX_COMPARTMENTS}")
    if problems:
        return f"{name}: {n}", problems
    swaps = max(s.swaps(i) for i in s.numbers)
    if swaps > MAX_SWAPS:
        problems.append(f"{swaps} texture swaps in one, the game has room for {MAX_SWAPS}")
    wanted = set().union(*s.sets)
    if wanted != set(s.numbers):
        problems.append(f"loaders want {sorted(wanted)} of {s.numbers}")
    shared = {(a, b) for a, b, _, _ in s.same_space()}
    for a, b in sorted(shared - kept_apart(name) - HARMLESS.get(name, set())):
        problems.append(f"{a} and {b} share a place, are never wanted together, and the game has no rule for them")
    for a, b in sorted(HARMLESS.get(name, set()) - shared):
        problems.append(f"{a} and {b} are listed in HARMLESS but don't share a place")
    for i in s.numbers:
        past = outside_bounds(s.files[i]["cdb"])
        if past > REACH / 2:
            problems.append(f"{i}'s collision reaches {past:.3f} past its bounds")
    sizes = [s.size(i) for i in s.numbers]
    line = (f"{name}: {n:2} compartments, {sum(sizes) / 1e6:4.1f} MB (four at most {sum(sorted(sizes)[-4:]) / 1e6:3.1f}), "
            f"{sum(len(drawn_triangles(f['cpt'])) for f in s.files.values()):6} triangles, "
            f"{sum(len(collision_triangles(f['cdb'])) for f in s.files.values()):6} solid, "
            f"{swaps:3} swaps at most, {len(s.loaders):2} loaders")
    if shared:
        line += "; share a place: " + ", ".join(f"{a}+{b}" for a, b in sorted(shared))
    return line, problems


def show(name):
    s = Stage(name)
    for n in s.numbers:
        t = drawn_triangles(s.files[n]["cpt"])
        where = " ".join(f"{k} {lo:.0f}..{hi:.0f}" for k, (lo, hi) in zip("xyz", bounds(t))) if t else "nothing drawn"
        print(f"{n:2}: {s.size(n) / 1e6:.2f} MB, {len(t):6} triangles, "
              f"{len(collision_triangles(s.files[n]['cdb'])):5} solid, {where}")
    for r, wanted in s.loaders:
        print(f"loader {r['index']} at {' '.join(f'{x:.1f}' for x in r['position'])}: {' '.join(map(str, wanted))}")
    for a, b, count, span in s.same_space():
        rule = "kept apart" if (a, b) in kept_apart(name) else "shown together"
        print(f"{a} and {b}, never wanted together, share {count} cells, {'x'.join(map(str, span))}: {rule}")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("what", nargs="?", help="a stage, or 'check' (default: list every stage)")
    args = parser.parse_args()
    if args.what not in (None, "check"):
        return show(args.what)
    failures = 0
    with multiprocessing.Pool() as pool:
        for line, problems in pool.imap(survey, B.all_stages(B.DEFAULT_DISC)):
            print(line, flush=True)
            for p in problems:
                print(f"  FAIL {p}")
            failures += len(problems)
    if args.what == "check":
        print("ok" if failures == 0 else f"FAILED ({failures})")
    sys.exit(1 if failures else 0)


if __name__ == "__main__":
    main()
