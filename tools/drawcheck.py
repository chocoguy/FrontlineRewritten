#!/usr/bin/env python3
"""Names what drawing changed, from headless logs made with FRONTLINE_DRAW_CHECK=1.

    python3 tools/drawcheck.py build/smoke/<time>/*.log
    python3 tools/drawcheck.py --image build/release/game/FrontlineGame.so --all 6_1.log

The game prints each change to an object by class and field, and each to its own
static data as an offset (game/core/DrawCheck.h). This finds the variable at
each offset in the image's symbols, leaves out the ones only drawing uses
(RENDERER, below), and lists the rest. It exits 1 if anything is left, or if a
log shows no frame checked. The image must be the one that made the logs.
See docs/architecture/0005-update-and-drawing.md.
"""

import argparse
import bisect
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

# Static data drawing may change: whole folders and files, and variables of others.
RENDERER = [
    r"^render/",  # bins, texture and matrix scratch, what's in view
    r"^core/DrawCheck\.cpp:",
    r"^ai/ShotTrace\.cpp:",  # notes who was in view, for the shot log
    r"^math/MatrixStack\.cpp:",  # the transform stack drawing pushes on
    r"^core/ScratchPad\.cpp:",
    r"^core/Profiler\.cpp:",
    r"^core/Main\.cpp:_(g_fog|g_viewport|g_screen|theRenderList)$",
    r"^core/Main\.cpp:_g_scene$",  # an object too: DrawCheck.cpp's kSceneFields decide
    r"^world/Compartment\.cpp:",  # the world's bins, matrices and light links
    r"^world/Corpses\.cpp:.*s_(drawPass|lastDrawn)",  # which bodies are out of view, to make room among them
    r"^weapons/ProjectileBullet\.cpp:.*g_(pContext|BulletBin|WorldToCamera|Eye|pFog|NearPlane|FarPlane)",
    r"^weapons/PlayerWeaponObject\.cpp:.*g_(Cam2clip|FlashBin)",
    r"^weapons/IronSights\.cpp:_g_nativeSightsDrawn$",
    r"^weapons/IronSights\.cpp:__MergedGlobals$",  # its FRONTLINE_SIGHT_* switches, read on first use
    r"^weapons/RewrittenWeapons\.cpp:.*NativeWeaponName.*(renamed|slam)",  # the name being drawn
    r"^ui/UserInterface\.cpp:_TempVerts$",  # the quad being drawn
    # The sprites and quads made for the damage vignette, hit and grenade markers.
    r"^player/RegenHealth\.cpp:.*(s_vignette|NativeDamageVignette.*verts)",
    r"^ui/(HitMarkers|GrenadeIndicator)\.cpp:.*s_(arc|glyph|arrow|verts)",
    r"^audio/Sound\.cpp:.*gAEMSStreamBuf",  # a host thread reads the disc into it meanwhile
]


def symbols(image: Path) -> list:
    """(address, name, "folder/File.cpp") of the image's data, by address."""
    files = {}
    statics = []
    folder = unit = ""
    out = subprocess.run(["nm", "-ap", str(image)], capture_output=True, text=True, check=True).stdout
    plain = []
    for line in out.splitlines():
        m = re.match(r"^([0-9a-f]{16}) - \S+ \S+\s+(SO|OSO|GSYM|STSYM) ?(.*)$", line)
        if m:
            kind, name = m.group(2), m.group(3)
            if kind == "SO" and name.endswith("/"):
                folder = name
            elif kind == "SO" and name:
                unit = (folder + name).split("/game/", 1)[-1]
            elif kind == "GSYM":
                files[name] = unit
            elif kind == "STSYM":
                statics.append((int(m.group(1), 16), name, unit))
            continue
        m = re.match(r"^([0-9a-f]{16}) ([dDbBsS]) (\S+)$", line)
        if m:
            plain.append((int(m.group(1), 16), m.group(3)))
    known = {(a, n) for a, n, _ in statics}
    table = statics + [(a, n, files.get(n, "?")) for a, n in plain if (a, n) not in known]
    return sorted(table)


def demangle(names: list) -> dict:
    out = subprocess.run(["c++filt", "-_"], input="\n".join(names), capture_output=True, text=True).stdout
    return dict(zip(names, out.splitlines()))


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("logs", nargs="+", type=Path)
    parser.add_argument("--image", type=Path, default=ROOT / "build/release/game/FrontlineGame.so")
    parser.add_argument("--all", action="store_true", help="also list what's left out as the renderer's")
    args = parser.parse_args()

    table = symbols(args.image)
    starts = [a for a, _, _ in table]
    found = {}
    skipped = {}
    unchecked = []
    for log in args.logs:
        text = log.read_text(errors="replace")
        if "[drawcheck]" not in text:
            unchecked.append(log.name)
        for line in text.splitlines():
            m = re.match(r"^\[drawcheck\] image (0x[0-9a-f]+)-(0x[0-9a-f]+)", line)
            if m:
                at, end = int(m.group(1), 16), int(m.group(2), 16)
                while at < end:
                    i = bisect.bisect_right(starts, at) - 1
                    while i > 0 and starts[i - 1] == starts[i]:
                        i -= 1
                    start, name, unit = table[i] if i >= 0 else (0, "?", "?")
                    left_out = any(re.search(r, f"{unit}:{name}") for r in RENDERER)
                    (skipped if left_out else found).setdefault((unit, name, at - start), set()).add(log.stem)
                    at += 4
                continue
            m = re.match(r"^\[drawcheck\] (.*) \(drawing \d+\)$", line)
            if m:
                found.setdefault(("object", m.group(1), 0), set()).add(log.stem)

    names = demangle(sorted({n for _, n, _ in found} | {n for _, n, _ in skipped}))

    def show(table: dict) -> None:
        grouped = {}
        for (unit, name, offset), logs in table.items():
            g = grouped.setdefault((unit, name), [set(), set()])
            g[0].add(offset)
            g[1].update(logs)
        for (unit, name), (offsets, logs) in sorted(grouped.items()):
            where = "" if offsets == {0} else f" ({len(offsets)} words, first at +{min(offsets):#x})"
            some = sorted(logs)
            print(f"  {unit}: {names.get(name, name)}{where}  [{', '.join(some[:4])}{', ...' if len(some) > 4 else ''}]")

    if args.all and skipped:
        print("only drawing uses:")
        show(skipped)
    if found:
        print("drawing changed:")
        show(found)
    for name in unchecked:
        print(f"{name}: no frame was checked")
    if not found and not unchecked:
        print(f"drawing changed nothing in {len(args.logs)} log{'s' if len(args.logs) != 1 else ''}")
    return 1 if found or unchecked else 0


if __name__ == "__main__":
    sys.exit(main())
