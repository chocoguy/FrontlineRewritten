#!/usr/bin/env python3
"""Lists a stage's placed objects: the property records of its .bpd.

A stage is named by its disc folder, e.g. 6_1 (D-Day, stage 1). Disc folder
numbers are not the in-game mission order.

    tools/bpd.py 6_1                 every record, one line each
    tools/bpd.py 6_1 --type soldier  only one type (a name or a number)
    tools/bpd.py 6_1 --record 42     one record: named fields, properties, hex
    tools/bpd.py 6_1 --varies soldier  which bytes differ between records of a type
    tools/bpd.py 6_1 --json          every record as JSON (for tools)
    tools/bpd.py --check             parse every stage; exit 1 on a problem

The .bpd is little-endian on the disc (the GameCube build swaps it at load).
The layout follows FrontlineDecompiled/src/game/propdat.cpp (PatchUpCore,
the EndianSwap overloads) and bsmachin.cpp (_LoadPropertyData: the numbered
properties scripts read with GP).
"""

import argparse
import signal
import json
import math
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from bsdis import read_viv  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_DISC = ROOT / "FrontlineDecompiled/orig/GMFE69/disc"

# xyzProperty_Struct::m_type (LoadPropertyData in bsmachin.cpp).
TYPES = {
    0: "none", 1: "core", 2: "mechanic", 3: "soldier", 4: "powerup", 5: "waypoint", 6: "pathpoint",
    7: "envmod", 8: "mechenvmod", 9: "particle", 10: "projgen", 11: "projtarget", 12: "camshaker",
    13: "playerpath", 14: "light", 15: "fog",
}
TYPE_NUMBERS = {v: k for k, v in TYPES.items()}
TYPE_NUMBERS["enemy"] = 3  # MOH_enemy_Struct: every AI soldier, allies included

# Class CRCs named in propdat.cpp (record word 0x48, or 0x0 for a few).
CRCS = {
    0x5B607813: "MGPoint", 0x29F985D6: "MGGun0", 0xF6798FE8: "MGGun1", 0x6E39BE8F: "MGGun2",
    0x271BD574: "PlayerStart", 0xFD092133: "PlayerRestart", 0x4D078F23: "CompartmentLoader",
    0xD4717F38: "PlayerPathController", 0x35FB0439: "FogParams",
}

CORE_SIZE = 0x70  # the core properties end at 0x6C; type-specific data starts at 0x70

# Fields every record has: (offset, format, name). Pointers are offsets from
# the record's start until PatchUpCore fixes them up.
CORE_FIELDS = [
    (0x00, "I", "classCRC"), (0x04, "I", "size"), (0x08, "I", "word08"), (0x0C, "I", "type"),
    (0x10, "3f", "position"), (0x1C, "4f", "orientation_wxyz"),
    (0x2C, "h", "p8_shape"), (0x2E, "h", "p9_extent0_12.4"), (0x30, "h", "p10_extent1_12.4"),
    (0x32, "h", "p11_extent2_12.4"), (0x34, "B", "flags_p18_p20"), (0x35, "B", "team_p4"),
    (0x36, "h", "p0_category"), (0x38, "h", "p2"), (0x3A, "h", "p19"), (0x3C, "h", "p21"),
    (0x40, "I", "script_ptr"), (0x44, "I", "groups_ptr"), (0x48, "I", "kindCRC_p5"),
    (0x4C, "I", "ptr4C"), (0x50, "I", "creates_p7"), (0x54, "I", "ptr54"),
    (0x58, "I", "playerEnter_list"), (0x5C, "I", "playerLeave_list"), (0x60, "I", "objEnter_list"),
    (0x64, "I", "objLeave_list"), (0x68, "I", "playerActivate_list"), (0x6C, "I", "objActivate_dropped"),
]

# Type-specific fields known from the swaps and the property readers.
TYPE_FIELDS = {
    "soldier": [
        (0x70, "B", "p22"), (0x71, "B", "dumpType_p24"), (0x72, "B", "aiStatus2_p26"),
        (0x73, "B", "aiSkill_p30"), (0x74, "B", "p31"), (0x75, "B", "aimTime_p32"),
        (0x76, "B", "p38"), (0x77, "B", "p39"), (0x78, "B", "p40"), (0x79, "B", "searchDelay_p41"),
        (0x7A, "B", "p43"), (0x7B, "B", "p50"), (0x7C, "B", "p51"),
        (0x7E, "h", "range_p35_12.4"), (0x80, "h", "sight_p36_12.4"), (0x82, "h", "hearing_p37_12.4"),
        (0x84, "h", "p42"), (0x86, "h", "p45_12.4"), (0x88, "h", "p46_12.4"), (0x8A, "h", "p47_12.4"),
        (0x8C, "h", "p48_12.4"), (0x8E, "h", "p49_12.4"),
        (0x90, "i", "dumpId_p23"), (0x94, "i", "p25"), (0x98, "i", "p27"), (0x9C, "i", "p28"),
        (0xA0, "i", "p29"), (0xA4, "i", "p33"), (0xA8, "i", "p34"), (0xAC, "i", "p44"),
    ],
    "mechanic": [(0x70, "B", "p22"), (0x71, "B", "p24"), (0x74, "I", "p23")],
    "light": [
        (0x2E, "h", "radius_12.4"), (0x48, "I", "id"), (0x70, "B", "mode"), (0x72, "h", "numFrames"),
        (0x74, "I", "colors_ptr"), (0x78, "I", "intensities_ptr"),
    ],
    "fog": [(0x70, "h", "w70"), (0x72, "h", "w72"), (0x74, "h", "w74"), (0x78, "f", "f78"), (0x7C, "f", "f7C")],
}


def stage_viv(disc, stage):
    mission = stage.split("_")[0]
    path = Path(disc) / "files/DATA" / mission / stage / "level.viv"
    if not path.exists():
        sys.exit(f"{path}: no such stage")
    return path


def all_stages(disc):
    data = Path(disc) / "files/DATA"
    for mission in sorted(p for p in data.iterdir() if p.is_dir() and p.name.isdigit()):
        for stage in sorted(p for p in mission.iterdir() if (p / "level.viv").exists()):
            yield stage.name


def cstr_at(d, o):
    end = d.find(b"\0", o)
    if end < 0 or end - o > 64:
        return None
    s = d[o:end]
    if not all(32 <= c < 127 for c in s):
        return None
    return s.decode("latin1")


def unpack(d, o, fmt):
    v = struct.unpack_from("<" + fmt, d, o)
    return v[0] if len(v) == 1 else list(v)


def yaw_degrees(q):
    w, x, y, z = q
    return math.degrees(math.atan2(2 * (w * z + x * y), 1 - 2 * (y * y + z * z)))


class Bpd:
    """The parsed file: header counts and the property records."""

    def __init__(self, data, name=""):
        self.d = data
        self.name = name
        self.problems = []
        h = struct.unpack_from("<22I", data, 0)
        self.header = {
            "polyPaths": (h[4], h[5]), "pathNodes": (h[6], h[7]), "textures": (h[8], h[9]),
            "properties": (h[10], h[11]), "particles": (h[12], h[13]), "lights": (h[14], h[15]),
            "lightVolumes": (h[16], h[17]), "tweakers0": (h[18], h[19]), "tweakers1": (h[20], h[21]),
        }
        self.records = []
        off, count = self.header["properties"]
        for i in range(count):
            if off + 0x10 > len(data):
                self.problems.append(f"record {i} at {off:#x} runs past the file")
                break
            size, rtype = unpack(data, off + 4, "I"), unpack(data, off + 0xC, "I")
            # Type 0 records (skipped by the game) can be shorter than the core.
            smallest = 0x10 if rtype == 0 else CORE_SIZE
            if size < smallest or off + size > len(data):
                self.problems.append(f"record {i} at {off:#x}: bad size {size:#x} for type {rtype}")
                break
            self.records.append(self.record(i, off, size))
            off += size

    def record(self, index, off, size):
        d = self.d
        r = {"index": index, "offset": off}
        for o, fmt, name in CORE_FIELDS:
            # Fields past a short record's end read as zero.
            fits = o + struct.calcsize(fmt) <= size
            r[name] = unpack(d, off + o, fmt) if fits else unpack(bytes(16), 0, fmt)
        t = r["type"]
        r["typeName"] = TYPES.get(t, f"type{t}")
        if t not in TYPES:
            self.problems.append(f"record {index}: unknown type {t}")
        r["script"] = None
        if r["script_ptr"]:
            r["script"] = cstr_at(d, off + r["script_ptr"])
            if r["script"] is None:
                self.problems.append(f"record {index}: script pointer {r['script_ptr']:#x} isn't a name")
        r["groups"] = self.list_at(index, off, r["groups_ptr"], "groups")
        for key in ("playerEnter_list", "playerLeave_list", "objEnter_list", "objLeave_list",
                    "playerActivate_list"):
            r[key] = self.list_at(index, off, r[key], key)
        r["kind"] = CRCS.get(r["kindCRC_p5"]) or CRCS.get(r["classCRC"]) or f"{r['kindCRC_p5']:08X}"
        r["yaw"] = yaw_degrees(r["orientation_wxyz"])
        for o, fmt, name in TYPE_FIELDS.get(r["typeName"], []):
            if o + struct.calcsize(fmt) <= r["size"]:
                r[name] = unpack(d, off + o, fmt)
        return r

    def list_at(self, index, off, ptr, what):
        """A [count, entries...] list at a record-relative offset."""
        if not ptr:
            return []
        o = off + ptr
        if o + 4 > len(self.d):
            self.problems.append(f"record {index}: {what} list past the file")
            return []
        n = unpack(self.d, o, "I")
        if n > 4096 or o + 4 + 4 * n > len(self.d):
            self.problems.append(f"record {index}: {what} list count {n}")
            return []
        return list(struct.unpack_from(f"<{n}I", self.d, o + 4))


def load(disc, stage):
    files = read_viv(stage_viv(disc, stage))
    names = [n for n in files if n.endswith(".bpd")]
    if len(names) != 1:
        sys.exit(f"{stage}: expected one .bpd, found {names}")
    return Bpd(files[names[0]], names[0])


def fixed(v):
    return v / 16.0


def line(r):
    x, y, z = r["position"]
    team = {0: "-", 1: "ally", 2: "enemy"}.get(r["team_p4"], str(r["team_p4"]))
    groups = ",".join(f"{g >> 16}:{g & 0xFFFF}" for g in r["groups"])
    return (f"{r['index']:4} {r['typeName']:<10} {r['kind']:<20.20} {r['script'] or '-':<24.24} "
            f"{team:<5} ({x:9.2f} {y:9.2f} {z:8.2f}) yaw {r['yaw']:7.1f}  cat {r['p0_category']:<4} "
            f"size {r['size']:#05x}{'  groups ' + groups if groups else ''}")


def show_record(bpd, r):
    print(line(r))
    print()
    named = {name for _, _, name in CORE_FIELDS} | {n for _, _, n in TYPE_FIELDS.get(r["typeName"], [])}
    for key, value in r.items():
        if key not in named:
            continue
        if key.endswith("12.4"):
            print(f"  {key:<24} {value} ({fixed(value):.3f})")
        elif isinstance(value, int) and (key.endswith("ptr") or "CRC" in key or key.endswith("list")):
            print(f"  {key:<24} {value:#x}")
        else:
            print(f"  {key:<24} {value}")
    for key in ("groups", "playerEnter_list", "playerLeave_list", "objEnter_list", "objLeave_list",
                "playerActivate_list"):
        if r.get(key):
            print(f"  {key:<24} {[hex(v) for v in r[key]]}")
    print()
    d = bpd.d[r["offset"]:r["offset"] + r["size"]]
    for o in range(0, len(d), 16):
        chunk = d[o:o + 16]
        print(f"  {o:04x}  {chunk.hex(' ')}")


def show_varies(bpd, type_name):
    """Per byte offset of the type's records: how many distinct values."""
    rs = [r for r in bpd.records if r["typeName"] == type_name]
    if not rs:
        sys.exit(f"no {type_name} records")
    size = min(r["size"] for r in rs)
    known = set()
    for o, fmt, _ in CORE_FIELDS + TYPE_FIELDS.get(type_name, []):
        known.update(range(o, o + struct.calcsize(fmt)))
    print(f"{len(rs)} {type_name} records, sizes {sorted({r['size'] for r in rs})}")
    print("offset distinct  known  sample values")
    for o in range(size):
        values = {bpd.d[r["offset"] + o] for r in rs}
        if len(values) > 1:
            sample = " ".join(f"{v:02x}" for v in sorted(values)[:8])
            print(f"  {o:04x} {len(values):6}  {'yes' if o in known else 'NO ':5}  {sample}")


def check(disc):
    bad = 0
    total = 0
    for stage in all_stages(disc):
        bpd = load(disc, stage)
        total += len(bpd.records)
        counts = {}
        for r in bpd.records:
            counts[r["typeName"]] = counts.get(r["typeName"], 0) + 1
        mark = "ok " if not bpd.problems else "BAD"
        top = ", ".join(f"{k} {v}" for k, v in sorted(counts.items(), key=lambda kv: -kv[1])[:5])
        print(f"{mark} {stage:5} {bpd.name:<16} {len(bpd.records):4} records  {top}")
        for p in bpd.problems[:5]:
            print(f"      {p}")
        bad += bool(bpd.problems)
    print(f"{total} records; {bad} stage(s) with problems")
    return 1 if bad else 0


def main():
    signal.signal(signal.SIGPIPE, signal.SIG_DFL)  # quiet when piped into head
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("stage", nargs="?", help="disc folder, e.g. 6_1")
    ap.add_argument("--disc", default=DEFAULT_DISC)
    ap.add_argument("--type", help="only this type (name or number)")
    ap.add_argument("--record", type=int)
    ap.add_argument("--varies", metavar="TYPE")
    ap.add_argument("--json", action="store_true")
    ap.add_argument("--check", action="store_true")
    a = ap.parse_args()
    if a.check:
        sys.exit(check(a.disc))
    if not a.stage:
        ap.error("name a stage, or use --check")
    bpd = load(a.disc, a.stage)
    for p in bpd.problems:
        print(f"warning: {p}", file=sys.stderr)
    if a.record is not None:
        show_record(bpd, bpd.records[a.record])
        return
    if a.varies:
        show_varies(bpd, a.varies)
        return
    rs = bpd.records
    if a.type:
        t = int(a.type) if a.type.isdigit() else TYPE_NUMBERS.get(a.type)
        if t is None:
            sys.exit(f"unknown type {a.type}; one of {', '.join(TYPE_NUMBERS)}")
        rs = [r for r in rs if r["type"] == t]
    if a.json:
        json.dump(rs, sys.stdout, indent=1)
        print()
        return
    h = bpd.header
    print(f"{a.stage}: {bpd.name}, {len(bpd.records)} records, {h['polyPaths'][1]} AI paths, "
          f"{h['pathNodes'][1]} path nodes, {h['particles'][1]} particle defs, {h['lights'][1]} light defs, "
          f"{h['lightVolumes'][1]} light volumes")
    for r in rs:
        print(line(r))


if __name__ == "__main__":
    main()
