#!/usr/bin/env python3
"""The disc's models, stage by stage, for Rewritten's cross-stage imports
(a stage borrowing models, textures, animations and sounds from another;
docs/port/imports-plan.md once written, the plan in the meantime).

    tools/assets.py catalog soldiers            every soldier type (lfc type 9) and its stages
    tools/assets.py catalog guns                first-person guns (type 0x13)
    tools/assets.py catalog enemy-guns          the 45 weapon types: model, stages that hold
                                                the model, stages whose soldiers carry it
    tools/assets.py catalog props               static objects (type 0xA) with a mesh
    tools/assets.py catalog banks               each stage's sound banks (kind, bank id, size)
        [--stage 6_2]                           only what one stage holds
    tools/assets.py where BM16.dmf              which stages hold a file
    tools/assets.py where BT01                  a pack texture: which stages, and which share pixels
    tools/assets.py where 0xFA80585F            a model CRC (decimal works too)
    tools/assets.py closure 1_2:0xFA80585F --into 6_2
                                                what importing that model into 6_2 pulls in:
                                                files to borrow, its home pack's textures, banks,
                                                animation states 6_2 lacks
    tools/assets.py closure weapon:22 --into 6_2 [--from 4_2]
                                                an enemy gun: its model and a gun-bank donor
    tools/assets.py closure type:kriegsmarine_officer --into 6_2
                                                a composed soldier type (soldier-types.json):
                                                its parts, where each comes from, problems
    tools/assets.py crc kriegsmarine_officer    the CRC a composed soldier type of that name
                                                gets (crc32), and whether the disc uses it
    tools/assets.py check                       the facts imports rely on, and soldier-types.json
                                                if there is one; exit 1 if one fails
        [--types FILE]                          another soldier-types.json (default:
                                                $FRONTLINE_OVERLAYS, then content/levels)

Stages are disc folders (6_2 is D-Day's second stage, not mission 6). The
formats:
- level.viv: bsdis.read_viv. levelfile.lfc (game/world/LevelFile.cpp,
  little-endian): resources of a type, each a list of fields; kinds 0 and 4
  are offsets to strings. Type 9 = soldier type (0 skeleton, 1 body .dmf,
  2 uniform texture, 3 face .dmf, 4 face texture, 7 headgear .msh, 11-13 hit
  boxes, 14 CRC; game/anim/AnimObjectFactory.cpp), 0x13 = first-person gun
  (0 skeleton, 1 .dmf, 2 pickup .msh, 6 name, 7 CRC), 0xA = static object
  (0 mesh, 1 CRC, 5 motion), 0x15 = hier object (1 CRC, 5/7 + 3i part mesh
  and motion; game/world/StaticObjectFactory.cpp), 0xD field 28 = the pack.
- .tpk: extract_textures.read_tpk. .dmf texture names: CDMesh 0x30/0x34
  (game/render/DynamicMesh.h), 16 bytes each; "mohf_body"/"mohf_head" take
  the soldier's own uniform and face textures.
- weapbul_*.dat: weapon_survey.read_table. .bpd soldiers' guns: tools/bpd.py
  (p27-p29 = record words 0x98, 0x9C, 0xA0).
- emt_<stage>.emt (game/anim/AnimFileList.h, little-endian): header, then
  the state list (count, 0x14-byte states, the state id first).
- .abk module banks (game/ea/snd/aems.h, big-endian MODULEBANK): bank id at
  0x14, module count at 0xC.
"""

import argparse
import collections
import glob
import hashlib
import re
import struct
import sys
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import bpd as B  # noqa: E402
from bsdis import read_viv  # noqa: E402
from extract_textures import read_tpk  # noqa: E402
from weapon_survey import EXPECTED, read_table  # noqa: E402

DATA = B.DEFAULT_DISC / "files/DATA"
CONTENT_LEVELS = B.ROOT / "content/levels"

RES_SOLDIER, RES_PROP, RES_GUN, RES_HIER, RES_SETTINGS = 0x9, 0xA, 0x13, 0x15, 0xD
CRC_FIELD = {RES_SOLDIER: 14, RES_GUN: 7, RES_PROP: 1, RES_HIER: 1}
KIND_NAMES = {RES_SOLDIER: "soldier", RES_GUN: "gun", RES_PROP: "prop", RES_HIER: "hier"}
SHARED_TEXTURES = {"mohf_body", "mohf_head", "gi_256"}
GLOBAL_TABLES = ("bsbifunc.dat", "weapbul_easy.dat", "weapbul_medium.dat", "weapbul_hard.dat",
                 "weapbul_mp.dat", "soldier.skl", "eventsystem.aem")
MODEL_EXTENSIONS = (".dmf", ".msh", ".skl", ".cls", ".mvd", ".mpk", ".gsh", ".tpk")


def u32s(v):
    return v & 0xFFFFFFFF


def crc_text(v):
    return f"0x{u32s(v):08X}"


def parse_crc(text):
    try:
        return u32s(int(text, 0))
    except ValueError:
        return None


# --- the disc ---------------------------------------------------------------------

class Stage:
    def __init__(self, name, path):
        self.name = name
        self.files = read_viv(path)
        self._records = None
        self._pack = None

    @property
    def records(self):
        """[(type, [field values])]; string fields as str, the rest (and empty strings) as int."""
        if self._records is None:
            self._records = lfc_records(self.files["levelfile.lfc"])
        return self._records

    def of_type(self, kind):
        return [f for k, f in self.records if k == kind]

    def find(self, crc):
        """(type, fields) of the model record with this CRC, or None."""
        for k, f in self.records:
            i = CRC_FIELD.get(k)
            if i is not None and len(f) > i and isinstance(f[i], int) and u32s(f[i]) == crc:
                return k, f
        return None

    @property
    def pack_name(self):
        return self.of_type(RES_SETTINGS)[0][28].lower()

    @property
    def pack(self):
        """{texture name (lower): md5 of its shape} of the stage's .tpk."""
        if self._pack is None:
            self._pack = {n.lower(): hashlib.md5(blob).hexdigest()
                          for n, _, blob in read_tpk(self.files[self.pack_name])}
        return self._pack

    def has(self, name):
        return name.lower().split("\\")[-1] in self.files


def lfc_records(lfc):
    version, _, count, table = struct.unpack_from("<4I", lfc, 0)
    if version != 1:
        raise ValueError(f"levelfile.lfc version {version}")
    out = []
    for i in range(count):
        kind, nfields, fields = struct.unpack_from("<3I", lfc, table + i * 12)
        values = []
        for j in range(nfields):
            fkind, v = struct.unpack_from("<2i", lfc, fields + j * 8)
            # An empty string field is 0, as the game reads it (kinds differ between stages).
            if fkind in (0, 4) and v != 0:
                values.append(lfc[v:lfc.index(b"\0", v)].decode("latin1"))
            else:
                values.append(v)
        out.append((kind, values))
    return out


_stages = None


def stages():
    global _stages
    if _stages is None:
        _stages = {}
        for path in sorted(glob.glob(str(DATA / "*/*/level.viv"))):
            name = Path(path).parent.name
            _stages[name] = Stage(name, path)
    return _stages


def stage(name):
    s = stages().get(name)
    if s is None:
        sys.exit(f"{name}: no such stage (stages are disc folders such as 6_2)")
    return s


def single_player(name):
    return not name.startswith("7_")


def dmf_textures(data):
    """A version-6 .dmf's texture names (None for the v5 leftovers)."""
    if len(data) < 0x38 or data[4] != 6:
        return None
    n, off = struct.unpack_from(">II", data, 0x30)
    return [data[off + i * 16:off + i * 16 + 16].split(b"\0")[0].decode("latin1") for i in range(n)]


def dmf_drawn(data):
    """The textures a version-6 .dmf's parts draw with (it names others too)."""
    names = dmf_textures(data) or []
    n, off = struct.unpack_from(">II", data, 0x28)
    return list(dict.fromkeys(names[struct.unpack_from(">I", data, off + i * 0x38 + 0x28)[0]]
                              for i in range(n if names else 0)))


def emt_states(name):
    """(object type, file number, set of state ids) of DATA/emt_<stage>.emt."""
    d = (DATA / f"emt_{name}.emt").read_bytes()
    _, _, otype, fnum, _, _, states, _, _ = struct.unpack_from("<IIHHHHIII", d, 0)
    count = struct.unpack_from("<I", d, states)[0]
    ids = {struct.unpack_from("<H", d, states + 4 + i * 0x14)[0] for i in range(count)}
    return otype, fnum, ids


def banks(name):
    """{kind: (bank id, modules, bytes)} of a stage's .abk files."""
    mission = name.split("_")[0]
    out = {}
    for path in sorted((DATA / mission / name).glob("*.abk")):
        d = path.read_bytes()
        kind = re.sub(r"^\d\d", "", path.stem)
        out[kind] = (struct.unpack_from(">H", d, 0x14)[0], struct.unpack_from(">i", d, 0xC)[0], len(d))
    return out


# --- what a record is and what it pulls in -----------------------------------------

def headgear_name(msh):
    if not msh:
        return "no headgear"
    stem = Path(msh).stem
    return stem.split("_", 1)[1] if "_" in stem else stem


def describe(kind, f):
    if kind == RES_SOLDIER:
        body = Path(f[1]).stem if f[1] else "?"
        return f"{body}/{f[2] or '-'} face {f[4] or '-'}, {headgear_name(f[7])}"
    if kind == RES_GUN:
        return f"{f[6]} ({Path(f[1]).stem if f[1] else '?'})"
    if kind == RES_PROP:
        return Path(f[0]).stem if f[0] else "(no mesh)"
    if kind == RES_HIER:
        return f"{f[0]}-part hier object, first part {f[5]}"
    return "?"


def record_files(kind, f):
    """The files a model record names (lower case, archive names)."""
    names = []
    if kind == RES_SOLDIER:
        names = [f[0], f[1], f[3], f[7], f[11], f[12], f[13]]
    elif kind == RES_GUN:
        names = [f[0], f[1], f[2], f[3], f[4], f[5]]
    elif kind == RES_PROP:
        names = [f[0], f[5]]
    elif kind == RES_HIER:
        for i in range(f[0]):
            names += [f[5 + 3 * i], f[7 + 3 * i]]
    return [n.lower().split("\\")[-1] for n in names
            if isinstance(n, str) and n.lower().endswith(MODEL_EXTENSIONS)]


def record_textures(st, kind, f):
    """Pack texture names the record and its .dmf files use (lower case)."""
    names = []
    if kind == RES_SOLDIER:
        names += [f[2], f[4]]
        meshes = [f[1], f[3]]
    elif kind == RES_GUN:
        meshes = [f[1]]
    else:
        return []
    for m in meshes:
        if isinstance(m, str) and m.lower() in st.files:
            names += dmf_textures(st.files[m.lower()]) or []
    out = []
    for n in names:
        if isinstance(n, str) and n and n.lower() not in SHARED_TEXTURES and n.lower() not in out:
            out.append(n.lower())
    return out


class Weapons:
    """The global weapon table, with readable names and where each gun is."""

    def __init__(self):
        sts = stages()
        self.table, _, _ = read_table(sts["6_2"].files["weapbul_hard.dat"])
        gun_names = {}
        for st in sts.values():
            for f in st.of_type(RES_GUN):
                gun_names.setdefault(u32s(f[7]), f[6])
        self.names = {}
        for t, w in self.table.items():
            crc = u32s(w["crc"])
            name = gun_names.get(crc) or next((n for n, c in EXPECTED.values() if c == crc), None)
            self.names[t] = name or (Path(w["model"]).stem if w["model"] else f"type {t}")

    def type_of(self, text):
        if text.isdigit() and int(text) in self.table:
            return int(text)
        crc = parse_crc(text)
        for t, w in self.table.items():
            if self.names[t].lower() == text.lower() or (crc is not None and u32s(w["crc"]) == crc):
                return t
        return None

    def carried(self):
        """{weapon CRC: [stages whose placed soldiers carry it]}."""
        out = collections.defaultdict(list)
        for name in stages():
            records = B.load(B.DEFAULT_DISC, name).records
            seen = set()
            for r in records:
                if r["typeName"] != "soldier":
                    continue
                for key in ("p27", "p28", "p29"):
                    v = r.get(key)
                    if v:
                        seen.add(u32s(v))
            for crc in seen:
                out[crc].append(name)
        return out


# --- commands ---------------------------------------------------------------------------

def gather(kind, only):
    """{crc: (fields, [stages])} for a record type."""
    out = {}
    for name, st in stages().items():
        if only and name != only:
            continue
        for f in st.of_type(kind):
            crc = u32s(f[CRC_FIELD[kind]])
            if kind == RES_PROP and not f[0]:
                continue
            entry = out.setdefault(crc, (f, []))
            if name not in entry[1]:
                entry[1].append(name)
    return out


def stage_list(names):
    return " ".join(names) if len(names) <= 8 else " ".join(names[:8]) + f" (+{len(names) - 8})"


def cmd_catalog(args):
    what = args.what
    if what in ("soldiers", "guns", "props"):
        kind = {"soldiers": RES_SOLDIER, "guns": RES_GUN, "props": RES_PROP}[what]
        rows = gather(kind, args.stage)
        for crc, (f, sts) in sorted(rows.items(), key=lambda r: describe(kind, r[1][0]).lower()):
            print(f"{crc_text(crc)}  {describe(kind, f):60s} {stage_list(sts)}")
        print(f"{len(rows)} {what}")
    elif what == "enemy-guns":
        w = Weapons()
        carried = w.carried()
        for t in sorted(w.table):
            entry = w.table[t]
            model = entry["model"] or "-"
            holders = [n for n, st in stages().items() if model != "-" and st.has(model)]
            if args.stage and args.stage not in holders and args.stage not in carried.get(u32s(entry["crc"]), []):
                continue
            print(f"type {t:2d} {crc_text(entry['crc'])} {w.names[t]:24s} model {model:22s} sound {entry['sound']:3d} "
                  f"hand {entry['hand']}")
            print(f"    model in: {stage_list(holders) or 'nowhere'}")
            print(f"    carried in: {stage_list(carried.get(u32s(entry['crc']), [])) or 'no placed soldier'}")
    elif what == "banks":
        for name in stages():
            if args.stage and name != args.stage:
                continue
            parts = [f"{k} id {b[0]} ({b[1]} modules, {b[2] // 1024} KB)" for k, b in banks(name).items()]
            print(f"{name}: " + ", ".join(parts))


def cmd_where(args):
    text = args.name
    crc = parse_crc(text) if re.fullmatch(r"(0x[0-9a-fA-F]+|-?\d+)", text) else None
    if crc is not None:
        hits = [(n, st.find(crc)) for n, st in stages().items()]
        hits = [(n, r) for n, r in hits if r]
        if not hits:
            print(f"{crc_text(crc)}: no model record on the disc")
        for kind, f in {r[0]: r for _, r in hits}.values():
            names = [n for n, r in hits if r[0] == kind]
            print(f"{crc_text(crc)} {KIND_NAMES[kind]}: {describe(kind, f)}")
            print(f"    in {stage_list(names)}")
        return
    name = text.lower()
    holders = [n for n, st in stages().items() if name in st.files]
    if holders:
        size = len(stages()[holders[0]].files[name])
        print(f"{text}: {size} bytes, in {stage_list(holders)}")
        return
    variants = collections.defaultdict(list)
    for n, st in stages().items():
        h = st.pack.get(name)
        if h:
            variants[h].append(n)
    if variants:
        print(f"{text}: a pack texture, {len(variants)} version(s)")
        for i, (_, names) in enumerate(sorted(variants.items(), key=lambda v: v[1])):
            print(f"    {chr(65 + i)}: {stage_list(names)}")
        return
    print(f"{text}: not found (file names, pack textures or model CRCs)")


def closure_record(donor, crc, host):
    rec = donor.find(crc)
    if rec is None:
        sys.exit(f"{donor.name} has no model record {crc_text(crc)}")
    kind, f = rec
    print(f"{KIND_NAMES[kind]} {crc_text(crc)} from {donor.name}: {describe(kind, f)}")
    if host is not None and host.find(crc):
        print(f"  {host.name} already has this CRC: the import is skipped (the host wins) unless aliased")
    print("  files:")
    for name in record_files(kind, f):
        if name not in donor.files:
            where = "MISSING in its own stage"
        elif host is None:
            where = f"{len(donor.files[name])} bytes"
        elif name in host.files:
            where = "already in the host"
        else:
            where = f"borrow ({len(donor.files[name])} bytes)"
        print(f"    {name:44s} {where}")
    textures = record_textures(donor, kind, f)
    if textures:
        print(f"  textures, from {donor.name}'s pack {donor.pack_name}:")
        for t in textures:
            h = donor.pack.get(t)
            if h is None:
                note = "not in its home pack either (the part draws untextured at home too)"
            elif host is None:
                note = "in the pack"
            elif t not in host.pack:
                note = "the host's pack lacks it"
            elif host.pack[t] == h:
                note = "the host's pack has the same pixels"
            else:
                note = "the host's pack has a DIFFERENT texture of this name"
            print(f"    {t:20s} {note}")
        if host is not None and donor.pack_name != host.pack_name:
            print(f"  so the import loads {donor.pack_name} and its own copy of each .dmf")
    if host is not None:
        dk = {k: b for k, b in banks(donor.name).items()}
        hk = banks(host.name)
        kinds = ["VocBnk", "ScrBnk", "StrBnk"] if kind == RES_SOLDIER else ["GunBnk"] if kind == RES_GUN else []
        if kinds:
            print(f"  sound banks a voice or gun may need (I5 routes to them): "
                  + ", ".join(f"{k} id {dk[k][0]} ({dk[k][2] // 1024} KB)" for k in kinds if k in dk and k in hk))
        if kind in (RES_GUN, RES_SOLDIER) and single_player(donor.name):
            _, _, dstates = emt_states(donor.name)
            _, _, hstates = emt_states(host.name)
            print(f"  animation states in emt_{donor.name} that emt_{host.name} lacks: {len(dstates - hstates)} "
                  f"of {len(dstates)} (I6 picks the ones the import needs)")


def closure_weapon(text, host, donor_name):
    w = Weapons()
    t = w.type_of(text)
    if t is None:
        sys.exit(f"{text}: no weapon type of that number, name or CRC (see catalog enemy-guns)")
    entry = w.table[t]
    crc = u32s(entry["crc"])
    model = entry["model"].lower() if entry["model"] else None
    print(f"weapon type {t} {crc_text(crc)}: {w.names[t]}, sound type {entry['sound']}, hand {entry['hand']}")
    holders = [n for n, st in stages().items() if model and st.has(model)]
    if model:
        if host is not None and host.has(model):
            print(f"  enemy model {model}: already in {host.name}")
        else:
            print(f"  enemy model {model}: borrow from {holders[0] if holders else 'NOWHERE'} "
                  f"(also in {stage_list(holders[1:]) or 'no other stage'})")
    carriers = w.carried().get(crc, [])
    guns = [n for n, st in stages().items() if st.find(crc)]
    donor = donor_name or next(iter(carriers + guns), None)
    print(f"  carried by soldiers in: {stage_list(carriers) or 'none'}; player gun in: {stage_list(guns) or 'none'}")
    if donor:
        b = banks(donor).get("GunBnk")
        print(f"  gun-bank donor: {donor}" + (f" (GunBnk id {b[0]}, {b[2] // 1024} KB)" if b else "")
              + ("" if donor_name else "  [first stage that uses it; pick another with --from]"))
    if guns:
        print(f"  with \"player\": true, the first-person gun comes too:")
        closure_record(stage(guns[0] if not donor_name or not stage(donor_name).find(crc) else donor_name), crc, host)


# --- composed soldier types (soldier-types.json) ---------------------------------------

def types_path(explicit=None):
    if explicit:
        return Path(explicit)
    import os
    for folder in (os.environ.get("FRONTLINE_OVERLAYS"), CONTENT_LEVELS):
        if folder and (Path(folder) / "soldier-types.json").exists():
            return Path(folder) / "soldier-types.json"
    return None


def read_types(path):
    import json
    root = json.loads(Path(path).read_text())
    return root.get("types", [])


def parse_hex(text):
    """Hex digits, with or without 0x (as the platform reads them)."""
    try:
        return u32s(int(text, 16))
    except ValueError:
        return None


def split_part(text):
    """("1_2", "BM16.dmf") of "1_2:BM16.dmf", or None."""
    m = re.fullmatch(r"(\d+_\d+):(.+)", text or "")
    return (m.group(1), m.group(2)) if m else None


def type_report(t):
    """([lines], [problems]) for one composed type."""
    lines, problems = [], []
    name = t.get("name", "?")
    crc = zlib.crc32(name.encode("latin1"))
    if crc in disc_crcs():
        problems.append(f"its CRC {crc_text(crc)} is a disc CRC: rename it")
    base = split_part(t.get("base"))
    bcrc = parse_hex(base[1]) if base else None
    if bcrc is None:
        problems.append('"base" isn\'t "<stage>:<soldier CRC>"')
        return lines, problems
    bst = stage(base[0])
    rec = bst.find(bcrc)
    if rec is None or rec[0] != RES_SOLDIER:
        problems.append(f"{base[0]} has no soldier {crc_text(bcrc)}")
        return lines, problems
    f = rec[1]
    lines.append(f"type {name} = {crc_text(crc)}, on {base[0]}'s {crc_text(bcrc)} ({describe(RES_SOLDIER, f)})")
    parts = [("body", 1, "file"), ("uniform", 2, "texture"), ("face", 3, "file"), ("faceTexture", 4, "texture"),
             ("headgear", 7, "file")]
    for key, field, kind in parts:
        text = t.get(key)
        if key == "headgear" and text == "none":
            lines.append("    headgear     none")
            continue
        part = split_part(text) if text else (base[0], f[field] if isinstance(f[field], str) else None)
        if part is None:
            problems.append(f'"{key}" isn\'t "<stage>:<name>"')
            continue
        st_name, value = part
        if value is None:
            lines.append(f"    {key:12s} none (the base has none)")
            continue
        st = stage(st_name)
        if kind == "file":
            ok = value.lower() in st.files
        else:
            ok = value.lower() in st.pack
        where = "" if text else " (the base's)"
        lines.append(f"    {key:12s} {st_name}:{value}{where}" + ("" if ok else "  MISSING"))
        if not ok:
            problems.append(f"{st_name} has no {kind} {value} ({key})")
    if t.get("voice") and not re.fullmatch(r"\d+_\d+", t["voice"]):
        problems.append('"voice" isn\'t a stage')
    return lines, problems


def check_types(path):
    """True if every type in the file is sound; prints a line per type."""
    names = set()
    ok = True
    for t in read_types(path):
        lines, problems = type_report(t)
        if t.get("name") in names:
            problems.append("listed twice")
        names.add(t.get("name"))
        print(lines[0] if lines else f"type {t.get('name', '?')}")
        for p in problems:
            ok = False
            print("  FAIL " + p)
    return ok


def cmd_closure(args):
    if args.what.lower().startswith("type:"):
        name = args.what.split(":", 1)[1]
        path = types_path(args.types)
        if path is None:
            sys.exit("no soldier-types.json (content/levels, $FRONTLINE_OVERLAYS or --types)")
        t = next((t for t in read_types(path) if t.get("name") == name), None)
        if t is None:
            sys.exit(f"{path} has no type {name}")
        lines, problems = type_report(t)
        print("\n".join(lines))
        for p in problems:
            print("  PROBLEM " + p)
        if args.into:
            host = stage(args.into)
            print(f"  in {host.name}: parts from other stages load as those stages' own copies, with their packs")
        return
    host = stage(args.into) if args.into else None
    if args.what.lower().startswith("weapon:"):
        closure_weapon(args.what.split(":", 1)[1], host, args.donor)
        return
    m = re.fullmatch(r"(\d_\d):(.+)", args.what)
    crc = parse_crc(m.group(2)) if m else None
    if crc is None:
        sys.exit("closure takes STAGE:CRC (e.g. 1_2:0xFA80585F) or weapon:TYPE")
    closure_record(stage(m.group(1)), crc, host)


def disc_crcs():
    out = set()
    for st in stages().values():
        for k, f in st.records:
            i = CRC_FIELD.get(k)
            if i is not None and len(f) > i and isinstance(f[i], int):
                out.add(u32s(f[i]))
    for w in Weapons().table.values():
        out.add(u32s(w["crc"]))
    return out


def cmd_crc(args):
    crc = zlib.crc32(args.name.encode("latin1"))
    used = crc in disc_crcs()
    print(f"{args.name}: {crc_text(crc)}" + (" COLLIDES with a disc CRC: pick another name" if used else " (unused on the disc)"))
    sys.exit(1 if used else 0)


def cmd_check(_args):
    sts = stages()
    failures = 0

    def fail(msg):
        nonlocal failures
        failures += 1
        print("  FAIL " + msg)

    # 1. A file name means the same bytes everywhere (levelfile.lfc aside).
    by_name = collections.defaultdict(set)
    for st in sts.values():
        for n, d in st.files.items():
            if n != "levelfile.lfc":
                by_name[n].add(hashlib.md5(d).hexdigest())
    differ = [n for n, h in by_name.items() if len(h) > 1]
    for n in differ:
        fail(f"{n} differs between stages")
    shared = sum(1 for n in by_name if sum(n in st.files for st in sts.values()) > 1)
    print(f"files: {len(by_name)} names, {shared} in more than one stage, {len(differ)} differing")

    # 2. A model CRC means the same record everywhere.
    records = collections.defaultdict(dict)
    for st in sts.values():
        for k, f in st.records:
            i = CRC_FIELD.get(k)
            if i is None or len(f) <= i:
                continue
            key = (k, u32s(f[i]))
            prev = records[key].get(st.name)
            if prev is not None and prev != f:
                fail(f"{st.name}: two different {KIND_NAMES[k]} records with CRC {crc_text(key[1])}")
            records[key][st.name] = f
    bad = 0
    for (k, crc), per in records.items():
        if len({tuple(map(str, f)) for f in per.values()}) > 1:
            bad += 1
            fail(f"{KIND_NAMES[k]} {crc_text(crc)} differs between {stage_list(sorted(per))}")
    print(f"records: {len(records)} model CRCs, {sum(len(p) > 1 for p in records.values())} in more than one "
          f"stage, {bad} differing")

    # 3. The tables every stage shares.
    for name in GLOBAL_TABLES:
        versions = {hashlib.md5(st.files[name]).hexdigest() for st in sts.values() if name in st.files}
        holders = sum(name in st.files for st in sts.values())
        if len(versions) != 1:
            fail(f"{name} has {len(versions)} versions")
        print(f"{name}: {holders} stages, {len(versions)} version(s)")

    # 4. No model record names a file its own stage lacks.
    missing = 0
    for st in sts.values():
        for k, f in st.records:
            if k in CRC_FIELD:
                for n in record_files(k, f):
                    if n not in st.files:
                        missing += 1
                        fail(f"{st.name}: {KIND_NAMES[k]} {crc_text(f[CRC_FIELD[k]])} names {n}, not in its archive")
    print(f"model files: {missing} missing from their own stage")

    # 5. Pack textures are not global: report how many names differ (expected, not a failure).
    tex = collections.defaultdict(set)
    for st in sts.values():
        for n, h in st.pack.items():
            tex[n].add(h)
    print(f"pack textures: {len(tex)} names, {sum(len(h) > 1 for h in tex.values())} with versions that differ "
          f"between stages (why imports bring their home pack)")

    # 6. Every emt is object type 0, file number 0 (I6 renumbers the donor's).
    numbers = {emt_states(n)[:2] for n in sts}
    if numbers != {(0, 0)}:
        fail(f"emt object type / file number: {sorted(numbers)}")
    print(f"emt: object type and file number {sorted(numbers)} in all {len(sts)} files")

    # 7. Each sound bank kind has one bank id (I5 loads a donor's under a new id).
    ids = collections.defaultdict(set)
    for n in sts:
        for kind, b in banks(n).items():
            ids[re.sub(r"\d+$", "", kind)].add(b[0])
    for kind, v in sorted(ids.items()):
        if len(v) != 1:
            fail(f"{kind} has bank ids {sorted(v)}")
    print("banks: " + ", ".join(f"{k} {sorted(v)[0] if len(v) == 1 else sorted(v)}" for k, v in sorted(ids.items())))

    # 8. The composed soldier types, if there's a file.
    path = types_path(getattr(_args, "types", None))
    if path is not None:
        print(f"soldier types: {path}")
        if not check_types(path):
            failures += 1

    print("ok" if failures == 0 else f"FAILED ({failures})")
    return failures == 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("catalog")
    p.add_argument("what", choices=("soldiers", "guns", "enemy-guns", "props", "banks"))
    p.add_argument("--stage")
    p.set_defaults(fn=cmd_catalog)
    p = sub.add_parser("where")
    p.add_argument("name")
    p.set_defaults(fn=cmd_where)
    p = sub.add_parser("closure")
    p.add_argument("what")
    p.add_argument("--into", metavar="STAGE")
    p.add_argument("--from", dest="donor", metavar="STAGE")
    p.add_argument("--types", metavar="FILE")
    p.set_defaults(fn=cmd_closure)
    p = sub.add_parser("crc")
    p.add_argument("name")
    p.set_defaults(fn=cmd_crc)
    p = sub.add_parser("check")
    p.add_argument("--types", metavar="FILE")
    p.set_defaults(fn=lambda a: sys.exit(0 if cmd_check(a) else 1))
    args = ap.parse_args()
    args.fn(args)


if __name__ == "__main__":
    main()
