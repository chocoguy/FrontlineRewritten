#!/usr/bin/env python3
"""Plays D-Day's landing headless and counts who crosses the beach (ROADMAP GP2,
docs/port/dday-plan.md; the director is game/world/Beach.cpp).

    tools/beach_survey.py                 four landings at once, about a minute; exit 1 if a target is missed
    tools/beach_survey.py --disc          the disc's beach, to compare (FRONTLINE_BEACH=off; it misses the targets)
    tools/beach_survey.py check           content/levels/beach.json only: that its places are clear
                                          of what's in the way and of each other

Each landing is on your disc, on Easy, at four times the speed. The boat ride
plays out (105 s of the game), then the player is put at one of four places and
left there. The targets are the plan's: 60 men alive a minute after the
landing, 15 of them on the sand, and 45 to 55% of 200 men reaching the shingle.
Of the men still on their way at the end, nobody knows; so only the first ones
to land count, those who had time to get there or fall.
"""

import argparse
import concurrent.futures
import json
import os
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
FILE = ROOT / "content/levels/beach.json"
LANDING = 105  # seconds of the game until the player surfaces
# In the surf, on the sand to either side, and at the shingle.
PLACES = {"surf": "62,-122,-21,0", "left": "14,-98,-20,-0.6", "right": "90,-96,-20,0.6", "shingle": "46,-66,-18.5,3.14"}
CLEAR = 0.6    # meters between a place and what's in the way
APART = 1.0    # and between two places

LINE = re.compile(r"\[beach\] (\d+) s: (\d+) alive of (\d+) soldiers; .*; boats (\d+), surf (\d+), low (\d+), "
                  r"middle (\d+), high (\d+), shingle (\d+); landed (\d+), died (\d+), arrived (\d+)")
MAN = re.compile(r"\[beach\] man (\d+) (landed|fell|was killed|made it|left).* at ([\d.]+) s")


def check():
    beach = json.loads(FILE.read_text())["stages"]["6_1"]
    problems = []
    places = [("cover", p) for p in beach["cover"]] + [("holds", p) for p in beach["holds"]]
    for kind, (x, y, how) in places:
        for sx, sy, hx, hy in beach["solid"]:
            if abs(x - sx) < hx + CLEAR and abs(y - sy) < hy + CLEAR:
                problems.append(f"{kind} {x}, {y} is in or against what's at {sx}, {sy}")
        for kx, ky, r in beach["keepOut"]:
            if (x - kx) ** 2 + (y - ky) ** 2 < r * r:
                problems.append(f"{kind} {x}, {y} is where nobody should be ({kx}, {ky})")
        if not beach["landX"][0] <= x <= beach["landX"][1]:
            problems.append(f"{kind} {x}, {y} is off the beach")
    for i, (kind, a) in enumerate(places):
        for other, b in places[:i]:
            if (a[0] - b[0]) ** 2 + (a[1] - b[1]) ** 2 < APART ** 2:
                problems.append(f"{kind} {a[0]}, {a[1]} and {other} {b[0]}, {b[1]} are too close")
    if beach["hold"] > len(beach["holds"]):
        problems.append(f"{beach['hold']} men are to stay at the shingle, and there are {len(beach['holds'])} places")
    for p in problems:
        print("  FAIL", p)
    print(f"beach.json: {len(beach['solid'])} things in the way, {len(beach['cover'])} covers, "
          f"{len(beach['holds'])} places at the shingle, {len(problems)} problems")
    return not problems


def land(name, args, out):
    folder = out / name
    (folder / "saves").mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, FRONTLINE_SAVES=str(folder / "saves"), FRONTLINE_NO_AUDIO="1", FRONTLINE_WARP="6_1:easy",
               FRONTLINE_RETRACE_RATE="240", FRONTLINE_BEACH_TRACE="1", FRONTLINE_INPUT="24:SUP+0.2",
               FRONTLINE_PLACE=f"{LANDING + 7}:{PLACES[name]}")
    if args.disc:
        env["FRONTLINE_BEACH"] = "off"
    log = folder / "log.txt"
    with open(log, "w") as f:
        code = subprocess.run([ROOT / f"build/{args.build}/apps/headless/frontline_headless", ROOT / "orig/GMFE69/disc",
                               str((LANDING + args.seconds) // 4 + 4), "-"], env=env, stdout=f,
                              stderr=subprocess.STDOUT, timeout=300).returncode
    return name, code, log.read_text(errors="replace")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("what", nargs="?", choices=["check"])
    parser.add_argument("--disc", action="store_true", help="the disc's beach")
    parser.add_argument("--seconds", type=int, default=125, help="seconds of the game after the landing (default 125)")
    parser.add_argument("--build", default="release")
    parser.add_argument("--out", type=Path, default=ROOT / "build/beach_survey")
    args = parser.parse_args()
    good = check()
    if args.what == "check":
        return 0 if good else 1

    made = fell = 0
    minute = []
    with concurrent.futures.ThreadPoolExecutor(len(PLACES)) as pool:
        for name, code, text in pool.map(lambda n: land(n, args, args.out), PLACES):
            rows = [tuple(map(int, m.groups())) for m in LINE.finditer(text)]
            if code != 0 or not rows:
                print(f"{name:8} FAILED: exit {code}, {len(rows)} lines; see {args.out / name / 'log.txt'}")
                good = False
                continue
            start = next((r[0] for r in rows if r[1] > 0), rows[-1][0])
            at = min(rows, key=lambda r: abs(r[0] - start - 60))
            sand = sum(at[5:8])
            minute.append((at[1], sand))
            # A man's story: when he landed, and how it ended.
            men = {}
            for m in MAN.finditer(text):
                men.setdefault(int(m[1]), {}).setdefault(m[2], float(m[3]))
            last = rows[-1][0]
            old = [m for m in men.values() if m.get("landed", last) < last - 75]
            ok = sum("made it" in m for m in old)
            dead = sum("made it" not in m and ("fell" in m or "was killed" in m) for m in old)
            shells = sum("was killed" in m for m in old)
            by = "" if args.disc else f" ({shells} to shells)"
            made += ok
            fell += dead
            stuck = text.count("[beach] stuck")
            print(f"{name:8} a minute in: {at[1]} alive, {sand} on the sand, {at[8]} at the shingle, {at[4]} in the surf; "
                  f"of the first {len(old)}: {ok} made it, {dead} fell{by}; at the end {rows[-1][8]} "
                  f"at the shingle; stuck {stuck}")
    if minute:
        share = made / max(1, made + fell)
        print(f"{made + fell} men: {share:.0%} reached the shingle")
        for what, value, ok in (("alive a minute in", min(a for a, _ in minute), min(a for a, _ in minute) >= 60),
                                ("on the sand", min(s for _, s in minute), min(s for _, s in minute) >= 15),
                                ("share who made it", f"{share:.0%}", 0.45 <= share <= 0.55)):
            print(f"  {'ok  ' if ok else 'MISS'} {what}: {value}")
            good = good and ok
    return 0 if good else 1


if __name__ == "__main__":
    sys.exit(main())
