#!/usr/bin/env python3
"""Audio: what the disc's sounds are made of (docs/port/native-audio-plan.md).

    tools/audio.py                  the survey: formats, rates, channels, loops, and what
                                    the sound modules drive (reverb, filters, time stretch)
        [--banks]                   also a line per bank
        [--disc FOLDER]

Three kinds of file hold sound:
- Module banks (.abk): AEMS modules (graphs that start and steer sounds) with a
  sample bank ('BNKb') inside. A bank's patches are tag streams, one or more
  timbres each (game/ea/snd/stpparse.c has the tags).
- Streams (.ast, .asf, .mus): SCHl chunks, a tag stream each, then the data.
- Movies (.mpc): the same chunks between the picture's.

A module's players take eleven inputs (AEMSCOMPDYNAMICPLAYER in aems.h). An
input no component drives is 0, so what drives fx, lowpass, highpass, timemult
and dry says whether the game asks for an effect at all.
"""

import argparse
import collections
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DISC = ROOT / "orig/GMFE69/disc"

# aemscompinfo[type].staticSize (game/ea/snd/saems.c), and the kinds' names.
STATIC_SIZE = [0, 0x0C, 0x0C, 0x0C, 0x14, 0x1C, 0x18, 0x18, 0x1C, 0x10, 0x10, 0x14, 0x10, 0x14, 0x10, 0x0C, 0x0C,
               0x18, 0x10, 0x10, 0x10, 0x10, 0x0C, 0x10, 0x10, 0x14, 0, 0, 0x0C, 0x14, 0x20, 0x0C, 0x0C]
KINDS = {1: "event parameter", 5: "range trigger", 6: "envelope", 7: "counter", 8: "random", 9: "mux", 10: "demux",
         11: "sum", 12: "difference", 13: "scale", 14: "product", 15: "quotient", 16: "modulo", 17: "curve",
         18: "delayed trigger", 19: "delay line", 21: "oscillator", 22: "warp", 23: "max", 24: "min", 25: "states",
         30: "curve", 31: "ramp", 32: "merge"}
PLAYER, STATIC = 4, 0x14
INPUTS = ["pitch", "timemult", "vol", "azimuth", "distance", "fx", "index", "gate", "lowpass", "highpass", "dry"]

# Tag 0xA0: how the samples are coded (MIX_playinit in smixer.c, SNDPLATFORM_playtimbre in snddrv.c).
FORMATS = {4: "MicroTalk", 7: "PCM16", 8: "PCM16", 9: "PCM16 (raw)", 10: "EA-XA", 14: "MicroTalk", 15: "MicroTalk",
           16: "MicroTalk", 0x12: "DSP ADPCM"}


def u16(b, at):
    return struct.unpack_from(">H", b, at)[0]


def s16(b, at):
    return struct.unpack_from(">h", b, at)[0]


def s32(b, at):
    return struct.unpack_from(">i", b, at)[0]


def timbres(b, p, end):
    """The timbres of the patch whose tags start at p: a {tag: value or size} each."""
    out, tags = [], {}
    while p < end:
        tag = b[p]
        p += 1
        if tag == 0xFC or tag == 0xFD:
            continue
        if tag in (0xFE, 0xFF):
            out.append(tags)
            tags = {}
            if tag == 0xFF:
                break
            continue
        size = b[p]
        p += 1
        if size == 0xFF:
            size = s32(b, p)
            p += 4
        tags[tag] = int.from_bytes(b[p:p + size], "big") if size <= 4 else ("bytes", size)
        p += size
    return out


def describe(tags):
    """What the mixer needs to know of a timbre or stream."""
    mode = tags.get(0x8C, 0x200)
    return {
        "format": FORMATS.get(tags.get(0xA0, 7), f"format {tags.get(0xA0, 7)}"),
        "rate": tags.get(0x84, 24000),
        "channels": tags.get(0x82, 1),
        "samples": tags.get(0x85, 0),
        "loop": (tags.get(0x87, -1) if isinstance(tags.get(0x87, -1), int) else -1) not in (-1, 0xFFFFFFFF),
        "mixer": "DSP" if mode & 0x200 else "CPU" if mode & 4 else f"mode {mode:#x}",
        "fx": tags.get(0x13, 0),
        "stretch": any(t in tags for t in (0x98, 0x99, 0x9A, 0x9B)),
        "pitch lfo": 0x1D in tags or 0x20 in tags,
        "envelope": 0x19 in tags,
    }


def bank_sounds(b):
    """The timbres of a module bank's sample bank."""
    at, size = s32(b, 0x1C), s32(b, 0x20)
    if size <= 0 or at <= 0 or b[at:at + 3] != b"BNK":
        return []
    out = []
    for i in range(u16(b, at + 6)):
        slot = at + 0x14 + 4 * i
        offset = s32(b, slot)
        if offset:
            out += [describe(t) for t in timbres(b, slot + offset + 4, len(b))]
    return out


def players(b):
    """Each player of a module bank's modules: {input: what drives it}."""
    out = []
    version, count, modules = b[2], s32(b, 0xC), s32(b, 0x10)
    for m in range(count):
        mod = modules + m * (0x1C if version >= 8 else 0x14)
        comps, at = [], s32(b, mod + 0xC)
        for _ in range(s16(b, mod + 4)):
            comps.append(at)
            at += STATIC_SIZE[b[at + 4]]
        drives = collections.defaultdict(list)  # (component, input) -> what drives it
        for c in comps:
            kind = b[c + 4]
            for k in range(b[c + 6]):
                o = s32(b, c + 8) + 8 * k
                for t in range(s16(b, o + 4)):
                    target = s32(b, o) + 4 * t
                    source = ("static", s32(b, c + 0xC)) if kind == STATIC else (KINDS.get(kind, f"kind {kind}"),)
                    drives[u16(b, target), u16(b, target + 2)].append(source)
        for i, c in enumerate(comps):
            if b[c + 4] == PLAYER:
                table = s32(b, c + 0xC)
                entries = s32(b, table)
                kinds = {u16(b, entries + 4 * e + 2) >> 14 for e in range(s16(b, table + 4))}
                out.append({"module": u16(b, mod), "stream": 3 in kinds,
                            "inputs": {INPUTS[n]: drives.get((i, n), []) for n in range(min(b[c + 5], len(INPUTS)))}})
    return out


def streams(b):
    """Each stream's header (SCHl chunk) in a file. Movies have theirs between the picture's chunks."""
    at = b.find(b"SCHl")
    while at >= 0:
        size = struct.unpack_from("<I", b, at + 4)[0]
        if 12 <= size < 0x1000 and b[at + 8:at + 10] == b"PT":
            for t in timbres(b, at + 12, at + size)[:1]:
                yield describe(t)
        at = b.find(b"SCHl", at + 4)


def tally(title, counter, unit=""):
    print(f"  {title}: " + (", ".join(f"{k}{unit} ×{n}" for k, n in counter.most_common(12)) or "none"))


def summary(name, sounds):
    print(f"\n{name}: {len(sounds)} sounds")
    for key, unit in (("format", ""), ("mixer", ""), ("rate", " Hz"), ("channels", ""), ("fx", "")):
        title = {"fx": "authored reverb send"}.get(key, key)
        tally(title, collections.Counter(s[key] for s in sounds), unit)
    for key in ("loop", "stretch", "envelope", "pitch lfo"):
        print(f"  {key}: {sum(s[key] for s in sounds)}")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--banks", action="store_true")
    ap.add_argument("--disc", type=Path, default=DISC)
    args = ap.parse_args()
    files = args.disc / "files"
    if not files.is_dir():
        sys.exit(f"no disc at {args.disc}")

    sounds, plays = [], []
    for path in sorted(p for p in files.rglob("*") if p.suffix.lower() == ".abk"):
        b = path.read_bytes()
        if b[:2] != b"AB":
            print(f"{path.name}: not a module bank")
            continue
        s, p = bank_sounds(b), players(b)
        sounds += s
        plays += p
        if args.banks:
            print(f"{str(path.relative_to(files)):<34} bank {u16(b, 0x14):>5}  {len(s):>4} sounds  {len(p):>3} players")
    summary("Banks", sounds)

    for kind in (".ast", ".asf", ".mus", ".mpc"):
        found = []
        for path in sorted(p for p in files.rglob("*") if p.suffix.lower() == kind):
            found += list(streams(path.read_bytes()))
        summary(f"Streams in {kind}", found)

    print(f"\nPlayers in the modules: {len(plays)}, {sum(p['stream'] for p in plays)} of them streams")
    for name in ("fx", "lowpass", "highpass", "timemult", "dry", "distance"):
        by = collections.Counter()
        for p in plays:
            for source in p["inputs"].get(name) or [("nothing",)]:
                by[" ".join(map(str, source))] += 1
        tally(f"{name} driven by", by)


if __name__ == "__main__":
    main()
