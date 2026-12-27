#!/usr/bin/env python3
"""Uniform stickers: who wears which patches and rank insignia (docs/port/stickers-plan.md).

    tools/stickers.py check               validates stickers.json, its pictures and the overlays'
                                          "insignia" blocks against the disc: every uniform, body
                                          and stage the rules name exists, every picture lies on
                                          the body of everyone who wears it; exit 1 on a problem
    tools/stickers.py survey              every stage: what its enemies' NCOs and officers and its
                                          Americans wear, and who of them wears nothing
    tools/stickers.py survey 2_2          one stage, with every soldier who wears something
    tools/stickers.py compare LOG...      checks game logs made with FRONTLINE_STICKER_TRACE=1
                                          against this tool's choices; exit 1 on a difference
        [--file FILE]                     another stickers.json (default: $FRONTLINE_OVERLAYS,
                                          then content/levels)

The format is in platform/src/stickers_file.h; stickers_format.mm is the game's
reading of it. Ranks and looks are tools/ranks.py's.
"""

import argparse
import collections
import functools
import json
import math
import re
import struct
import sys
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import assets as A  # noqa: E402
import ranks as R  # noqa: E402
import viewmodel as V  # noqa: E402

FORMAT = "frontline-stickers"
MARGIN = 32         # clear pixels round a picture (stickers_file.h's kStickerMargin)
COVERED = 0.85      # the least of a picture that has to land on the body
FACING = 0.2        # ProjectSticker's kFacing (platform/src/render/geometry.cpp)
SKELETON = "SOLDIER.SKL"


# --- the file ------------------------------------------------------------------------------

class File:
    def __init__(self, path):
        self.path = Path(path)
        self.root = json.loads(self.path.read_text())
        self.images = self.root.get("images", {})
        self.places = self.root.get("places", {})
        self.sets = self.root.get("sets", {})
        self.rules = self.root.get("rules", [])

    def rule_sets(self, body, uniform, stage, rank):
        """The sets the rules give, as RuleSets (stickers_format.mm)."""
        out, groups = [], set()
        for r in self.rules:
            group = r.get("group")
            if group and group in groups:
                continue
            if ("uniforms" in r and (uniform or "").lower() not in [u.lower() for u in r["uniforms"]]
                    or "bodies" in r and body.lower() not in [b.lower() for b in r["bodies"]]
                    or "stages" in r and stage not in r["stages"]
                    or "ranks" in r and rank not in r["ranks"]):
                continue
            groups.add(group)
            out += r["wear"]
        return out

    def stickers(self, sets):
        """(picture, place) pairs, each once."""
        return list(dict.fromkeys((i, p) for s in sets for i, p in self.sets.get(s, [])))

    def spot(self, place, body):
        p = self.places[place]
        own = next((v for k, v in p.get("bodies", {}).items() if k.lower() == body.lower()), {})
        return {**{"face": [-1, 0, 0], "up": [0, 0, 1], "depth": [0, 0.12]}, **p, **own}

    def picture(self, image):
        return self.path.parent.parent / "stickers" / f"{image}.png"


def load(explicit):
    path = R.find_content("stickers.json", explicit)
    if path is None:
        sys.exit("no stickers.json (content/levels/stickers.json, or $FRONTLINE_OVERLAYS)")
    return File(path)


# --- soldiers ------------------------------------------------------------------------------

class Wearer:
    def __init__(self, stage, key, body, uniform, look_stage, rank, enemy):
        self.stage, self.key, self.body, self.uniform = stage, key, body, uniform
        self.look_stage, self.rank, self.enemy = look_stage, rank, enemy
        self.by_hand = []

    def describe(self):
        return f"{self.stage} {self.key} {self.body}/{self.uniform} of {self.look_stage}" + (f", {self.rank}" if self.rank else "")


def by_hand(stage, soldiers, problems):
    """{key: sets} of the stage overlay's "insignia" block."""
    path, overlay = R.read_overlay(stage)
    out = {}
    records = ((overlay or {}).get("insignia") or {}).get("records", [])
    for n, e in enumerate(records, 1):
        where = f"{path.name} insignia record {n}"
        clone = "clone" in e
        key = f"c{e['clone']}" if clone else f"r{e.get('record')}"
        s = next((s for s in soldiers if s.key == key), None)
        if s is None:
            problems.append(f"{where}: {key} isn't a soldier")
            continue
        if not clone and not R.edit_matches(e, {"classCRC": s.cls, "index": s.index, "position": s.at}, problems, where):
            continue
        out[key] = e.get("wear", [])
    return out


def composed(rules, imports):
    """(CRC, look, the uniform's stage) of the overlay's composed soldier types."""
    path = A.types_path(None)
    types = {t.get("name"): t for t in A.read_types(path)} if path else {}
    for name in imports.get("types", []):
        t = types.get(name)
        if t is None:
            continue  # (tools/assets.py check says so)
        base_stage, crc = t["base"].split(":")
        found = A.stage(base_stage).find(int(crc, 16))
        if found is None:
            continue
        f, look_stage = list(found[1]), base_stage
        for part, field in (("body", 1), ("uniform", 2), ("face", 3), ("faceTexture", 4), ("headgear", 7)):
            if t.get(part) == "none":
                f[field] = 0
            elif part in t:
                part_stage, f[field] = t[part].split(":")
                look_stage = part_stage if part == "uniform" else look_stage
        yield zlib.crc32(name.encode("latin1")), R.Look(rules, f), look_stage


def wearers(rules, stage, problems):
    """Every placed soldier with a character look, as the game would make him."""
    everyone, _ = R.stage_soldiers(stage, problems)
    ranked = {s.key: s for s in R.Stage(rules, stage).soldiers}
    looks = {}
    for f in A.stage(stage).of_type(A.RES_SOLDIER):
        look = R.Look(rules, f)
        looks.setdefault(look.crc, (look, stage))
    _, overlay = R.read_overlay(stage)
    for e in ((overlay or {}).get("imports") or {}).get("soldiers", []):
        found = A.stage(e["from"]).find(int(str(e["crc"]), 16)) if "from" in e and "crc" in e else None
        if found:
            looks.setdefault(int(str(e["crc"]), 16), (R.Look(rules, found[1]), e["from"]))
    for crc, look, look_stage in composed(rules, (overlay or {}).get("imports") or {}):
        looks.setdefault(crc, (look, look_stage))
    hand = by_hand(stage, everyone, problems)
    out = []
    for s in everyone:
        r = ranked.get(s.key)
        if r is not None:
            look, look_stage = r.new_look, getattr(r.new_look, "donor", None) or stage
        elif s.kind in looks:
            look, look_stage = looks[s.kind]
        else:
            continue
        body, uniform = look.outfit
        w = Wearer(stage, s.key, body, uniform, look_stage, r.rank if r else None, s.team == 2)
        w.by_hand = hand.get(s.key, [])
        out.append(w)
    return out


# --- bodies --------------------------------------------------------------------------------

def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def norm(a):
    n = math.sqrt(dot(a, a))
    return tuple(v / n for v in a) if n > 0 else tuple(a)


def turned(rows, v):
    """Row vector `v` times a joint's rows (its own axes, in the body)."""
    return tuple(sum(v[i] * rows[i][k] for i in range(3)) for k in range(3))


class Body(V.Mesh):
    """A body standing at rest: its triangles as three corners each."""

    def __init__(self, name):
        data = V.find_file(name + ".dmf")
        if data is None:
            raise ValueError(f"no {name}.dmf on the disc")
        self.corners = []
        super().__init__(data)
        self.rest = rest_pose(data, self.joints)
        self.lower = {k.lower(): v for k, v in self.rest.items()}
        self.solid = []
        for tri in self.corners:
            if all(j.lower() in self.lower for _, j in tri):
                self.solid.append([self.at(j, self.positions[p]) for p, j in tri])

    def at(self, joint, v):
        rows, origin = self.lower[joint.lower()]
        t = turned(rows, v)
        return tuple(t[k] + origin[k] for k in range(3))

    def _read_list(self, data, o, end, slots, cluster_joint, tex):
        while o < end:
            op = data[o] & 0xF8
            if data[o] == 0:
                o += 1
                continue
            count = struct.unpack_from(">H", data, o + 1)[0]
            o += 3
            v = []
            for _ in range(count):
                m, p, _n, _t = struct.unpack_from(">BHHH", data, o)
                o += 7
                v.append((p, self._joint(slots, cluster_joint, m)))
            if op == 0x90:
                self.corners += [v[k:k + 3] for k in range(0, count - 2, 3)]
            elif op == 0x98:
                self.corners += [[v[k + (k & 1)], v[k + 1 - (k & 1)], v[k + 2]] for k in range(count - 2)]
            elif op == 0xA0:
                self.corners += [[v[0], v[k], v[k + 1]] for k in range(1, count - 1)]


def rest_pose(data, mesh_joints):
    """{joint: (its axes, its place)} as DMClusterRestPose has them."""
    skel = V.find_file(SKELETON)
    names = V.Skeleton(skel).joints
    base = struct.unpack_from(">I", data, 0x50)[0]
    angles = {n.lower(): struct.unpack_from(">3h", data, base + i * 6) for i, n in enumerate(mesh_joints)}
    stack, depth, out = [(((1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0)), (0.0, 0.0, 0.0))], -1, {}
    for i, name in enumerate(names):
        x, y, z, parent = struct.unpack_from("<3fi", skel, 0x20 + i * 16)
        while depth > parent:
            stack.pop()
            depth -= 1
        rows, origin = stack[-1]
        step = turned(rows, (x, y, 0.0 if i == 0 else z))
        origin = tuple(origin[k] + step[k] for k in range(3))
        rx, ry, rz = ((a >> 4 << 4) * 2 * math.pi / 65536 for a in angles.get(name.lower(), (0, 0, 0)))
        mix = lambda a, u, b, v: tuple(a * u[k] + b * v[k] for k in range(3))  # noqa: E731
        right, front, up = rows
        r = mix(math.cos(ry), right, -math.sin(ry), up)
        u = mix(math.cos(ry), up, math.sin(ry), right)
        f = mix(math.cos(rz), front, -math.sin(rz), r)
        r = mix(math.cos(rz), r, math.sin(rz), front)
        rows = (r, mix(math.cos(rx), f, math.sin(rx), u), mix(math.cos(rx), u, -math.sin(rx), f))
        out[name] = (rows, origin)
        stack.append((rows, origin))
        depth += 1
    return out


@functools.lru_cache(maxsize=None)
def body_named(name):
    return Body(name)


def png_size(path):
    head = path.read_bytes()[:24]
    if head[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("not a PNG")
    return struct.unpack(">2I", head[16:24])


def covered(file, image, place, name):
    """How much of the picture lands on the body, from 0 to 1 (ProjectSticker)."""
    body, spot = body_named(name), file.spot(place, name)
    if spot["joint"] not in body.rest:  # (the game's own lookup minds the case)
        raise ValueError(f"no joint \"{spot['joint']}\"")
    rows = body.rest[spot["joint"]][0]
    at = body.at(spot["joint"], spot["at"])
    face = norm(turned(rows, spot["face"]))
    up = turned(rows, spot["up"])
    along = dot(up, face)
    up = norm(tuple(up[k] - along * face[k] for k in range(3)))
    right = cross(up, face)
    w, h = png_size(file.picture(image))
    width = file.images[image]
    height = width * (h - 2 * MARGIN) / (w - 2 * MARGIN) * spot.get("stretch", 1)
    flat = []
    for tri in body.solid:
        rel = [tuple(c[k] - at[k] for k in range(3)) for c in tri]
        depth = sum(dot(r, face) for r in rel) / 3
        n = norm(cross(tuple(rel[1][k] - rel[0][k] for k in range(3)), tuple(rel[2][k] - rel[0][k] for k in range(3))))
        if abs(dot(n, face)) < FACING or not spot["depth"][0] <= depth <= spot["depth"][1]:
            continue
        p = [(dot(r, right) / width, dot(r, up) / height) for r in rel]
        if all(min(c[a] for c in p) < 0.5 and max(c[a] for c in p) > -0.5 for a in (0, 1)):
            flat.append(p)
    steps = [(i + 0.5) / 12 - 0.5 for i in range(12)]

    def inside(x, y):
        for a, b, c in flat:
            s = [(q[0] - p[0]) * (y - p[1]) - (q[1] - p[1]) * (x - p[0]) for p, q in ((a, b), (b, c), (c, a))]
            if min(s) >= 0 or max(s) <= 0:
                return True
        return False

    return sum(inside(x, y) for x in steps for y in steps) / len(steps) ** 2


# --- commands ------------------------------------------------------------------------------

def cmd_check(file):
    problems = []
    if file.root.get("format") != FORMAT or file.root.get("version") != 1:
        problems.append(f"\"format\" must be \"{FORMAT}\" and \"version\" 1")
    for image in file.images:
        try:
            w, h = png_size(file.picture(image))
            if min(w, h) <= 2 * MARGIN:
                problems.append(f"image {image}: smaller than its margin")
        except (OSError, ValueError) as e:
            problems.append(f"image {image}: {e}")
    for name, pairs in file.sets.items():
        problems += [f"set {name}: no image or place {i}, {p}" for i, p in pairs
                     if i not in file.images or p not in file.places]
    if problems:
        return report(file, problems, "")
    used_images = {i for pairs in file.sets.values() for i, _ in pairs}
    used_places = {p for pairs in file.sets.values() for _, p in pairs}
    problems += [f"image {i} is in no set" for i in file.images if i not in used_images]
    problems += [f"place {p} is in no set" for p in file.places if p not in used_places]

    rules = R.load_rules()
    worn, soldiers, given = collections.defaultdict(set), 0, set()
    outfits = collections.defaultdict(set)  # {uniform: {(body, stage)}}, every look on the disc
    for stage in A.stages():
        for f in A.stage(stage).of_type(A.RES_SOLDIER):
            body, uniform = R.Look(rules, f).outfit
            outfits[uniform.lower()].add((body.lower(), stage))
    for stage in R.stage_names(None):
        for w in wearers(rules, stage, problems):
            soldiers += 1
            given.update(w.by_hand)
            problems += [f"{w.describe()}: no set \"{s}\"" for s in w.by_hand if s not in file.sets]
            sets = file.rule_sets(w.body, w.uniform, w.look_stage, w.rank) + [s for s in w.by_hand if s in file.sets]
            for sticker in file.stickers(sets):
                worn[sticker].add(w.body)
    for n, r in enumerate(file.rules, 1):
        given.update(r["wear"])
        problems += [f"rule {n}: no set \"{s}\"" for s in r["wear"] if s not in file.sets]
        bodies = {b.lower() for b in r.get("bodies", [])}
        for u in r.get("uniforms", []):
            looks = outfits.get(u.lower())
            if not looks:
                problems.append(f"rule {n}: nobody on the disc has uniform {u}")
            elif not any((not bodies or b in bodies) and s in r.get("stages", [s]) for b, s in looks):
                problems.append(f"rule {n}: nobody has {u} on those bodies in those stages")
    # (Places in the space of a prop, "joint": "prop", are for the game to put on one.)
    on_props = {s for s, pairs in file.sets.items() if all(file.places[p].get("joint") == "prop" for _, p in pairs)}
    problems += [f"set {s} is worn by nobody" for s in file.sets if s not in given | on_props]
    problems += [f"set {s} is for a prop, but soldiers wear it" for s in on_props & given]
    least = (1.0, "")
    for (image, place), bodies in sorted(worn.items()):
        for body in sorted(bodies):
            try:
                part = covered(file, image, place, body)
            except ValueError as e:
                problems.append(f"{image} at {place} on {body}: {e}")
                continue
            least = min(least, (part, f"{image} at {place} on {body}"))
            if part < COVERED:
                problems.append(f"{image} at {place} on {body}: only {part:.0%} of it lands on him")
    return report(file, problems, f"; {soldiers} soldiers, {len(worn)} pictures at places on "
                  f"{len({b for v in worn.values() for b in v})} bodies, the least covered {least[0]:.0%} ({least[1]})")


def report(file, problems, rest):
    for p in dict.fromkeys(problems):
        print(f"problem: {p}")
    print(f"stickers.json ({file.path}): {len(set(problems))} problem(s){rest}")
    return 1 if problems else 0


def cmd_survey(file, only):
    rules = R.load_rules()
    totals = {k: collections.Counter() for k in ("nco", "officer", "others")}
    problems = []
    for stage in R.stage_names(only):
        counts = collections.Counter()
        for w in wearers(rules, stage, problems):
            sets = file.rule_sets(w.body, w.uniform, w.look_stage, w.rank) + w.by_hand
            leader = w.rank in ("nco", "officer")
            text = " + ".join(sets) or f"nothing ({w.body}/{w.uniform})"
            if sets or leader:
                counts[(w.rank if leader else "others", text)] += 1
                totals[w.rank if leader else "others"][text] += 1
            if only and (sets or leader):
                print(f"  {w.key:>5} {w.rank or '-':10s} {w.body}/{w.uniform} of {w.look_stage}: {text}")
        print(f"{stage}: " + (", ".join(f"{n} {who} {text}" for (who, text), n in sorted(counts.items())) or "nobody"))
    if not only:
        for who, counts in totals.items():
            dressed = sum(n for t, n in counts.items() if not t.startswith("nothing"))
            print(f"\nall {who}: {dressed} of {sum(counts.values())}")
            for text, n in counts.most_common():
                print(f"  {n:4d} {text}")
    for p in dict.fromkeys(problems):
        print(f"problem: {p}")
    return 0


LINE = re.compile(r"\[sticker\] (\d_\d) ([rc]\d+) ([^/\s]+)/(\S+) of (\d_\d) rank (-?\d+):(.*)")


def cmd_compare(file, logs):
    rules = R.load_rules()
    stages, bad, seen = {}, [], set()
    lines = 0
    for log in logs:
        for line in Path(log).read_text(errors="replace").splitlines():
            if "has no place on" in line:
                bad.append(f"{Path(log).name}: {line.strip()}")
            m = LINE.match(line)
            if not m:
                continue
            lines += 1
            stage, key, body, uniform, look_stage, rank, worn = m.groups()
            if stage not in stages:
                stages[stage] = {w.key: w for w in wearers(rules, stage, [])}
            w = stages[stage].get(key)
            if w is None:
                bad.append(f"{stage} {key}: only the game has him")
                continue
            game = (Path(body).stem, uniform, look_stage, R.RANKS[int(rank)] if int(rank) >= 0 else None)
            tool = (w.body, w.uniform, w.look_stage, w.rank)
            if (game[0].lower(), game[1].lower(), *game[2:]) != (tool[0].lower(), tool[1].lower(), *tool[2:]):
                bad.append(f"{stage} {key}: game {game}, tool {tool}")
                continue
            want = [f"{i}@{p}" for i, p in file.stickers(file.rule_sets(*tool) + w.by_hand)]
            if worn.split() != want:
                bad.append(f"{stage} {key}: the game gives {worn.split()}, the tool {want}")
            seen.add((stage, key))
    if not lines:
        sys.exit("no [sticker] lines with a stage (run the game with FRONTLINE_STICKER_TRACE=1)")
    for b in dict.fromkeys(bad):
        print(f"difference: {b}")
    leaders = sum(1 for s, k in seen if stages[s][k].rank in ("nco", "officer"))
    print(f"{len(seen)} soldiers of {len(stages)} stage(s), {leaders} of them NCOs and officers: "
          f"{len(set(bad))} difference(s)")
    return 1 if bad else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("check")
    p.add_argument("--file")
    p = sub.add_parser("survey")
    p.add_argument("stage", nargs="?")
    p.add_argument("--file")
    p = sub.add_parser("compare")
    p.add_argument("logs", nargs="+")
    p.add_argument("--file")
    args = ap.parse_args()
    file = load(args.file)
    if args.cmd == "check":
        sys.exit(cmd_check(file))
    if args.cmd == "survey":
        sys.exit(cmd_survey(file, args.stage))
    sys.exit(cmd_compare(file, args.logs))


if __name__ == "__main__":
    main()
