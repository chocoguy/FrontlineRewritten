#!/usr/bin/env python3
"""What drawing costs, by stage, from FRONTLINE_PERF's lines.

Each stage is warped into on Hard and played headless by a script: stood still
for a while, then walked, turned, aimed and fired, with the player kept from
being hurt (FRONTLINE_SHOT_TRACE=2). The seconds of each stretch are averaged
into a line. Stages run one after another, since runs side by side slow each
other's GPU; leave the Mac alone meanwhile.

    python3 tools/render_bench.py                          # the four baseline stages at 1080p
    python3 tools/render_bench.py --lines 2160 --stages 6_1
    python3 tools/render_bench.py --set FRONTLINE_RENDER=old

The columns, all milliseconds a frame but the counts: the game thread's own CPU
time, how much of it draws (submit: the draw half of the game loop; link: the
render list handing it to the renderer), the particles' share by the clock, the
GPU's time, and how many draws were made, GX's and native.

The game thread's times aren't steady: one build has measured 2.9 and 5.3 ms for
the same scene. Trust differences of a factor of two, not of ten percent; for
those, time the code itself (docs/port/renderer-plan.md, E2.1).
"""

import argparse
import os
import re
import statistics
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
STAGES = ["6_1", "5_4", "3_3", "1_2"]
IDLE = (9, 18)    # seconds of the run
FIGHT = (20, 38)
SECONDS = 38
PLAY = "19:SUP+4,23:@LOOKRIGHT+0.6,24:@FIRE+2,26:SUP+3,29:@AIM+4,30:@FIRE+2,33:SUP+2,35:@LOOKLEFT+0.6,36:@FIRE+2"

PATTERNS = {
    "gpu": r"\[perf\] [\d.]+ fps .*? gpu ([\d.]+)",
    "gx": r"\[perf\] [\d.]+ fps .*?\| (\d+) draws",
    "fps": r"\[perf\] ([\d.]+) fps",
    "thread": r"\[perf\] game thread: ([\d.]+)",
    "draw": r"\[perf\] game thread: .*?drawing ([\d.]+)",
    "submit": r"\[perf\] game thread: .*?submit ([\d.]+)",
    "link": r"\[perf\] game thread: .*?link ([\d.]+)",
    "particles": r"\[perf\] particles.*?cpu ([\d.]+)",
    "native": r"\[perf\] native: (\d+) draws",
}


def seconds(log: str) -> list:
    """The values of each second of the run: a [perf] fps line starts one."""
    out = []
    for line in log.splitlines():
        if re.match(PATTERNS["fps"], line):
            out.append({})
        if out:
            for name, pattern in PATTERNS.items():
                m = re.match(pattern, line)
                if m:
                    out[-1][name] = float(m.group(1))
    return out


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--build", default="build/release")
    parser.add_argument("--disc", default="orig/GMFE69/disc")
    parser.add_argument("--stages", nargs="*", default=STAGES)
    parser.add_argument("--lines", type=int, default=1080, help="the render's height (default 1080)")
    parser.add_argument("--msaa", type=int, default=4)
    parser.add_argument("--set", nargs="*", default=[], metavar="NAME=VALUE", help="more environment settings")
    args = parser.parse_args()

    build = ROOT / args.build
    env = dict(os.environ, FRONTLINE_GAME_IMAGE=str(build / "game/FrontlineGame.so"), FRONTLINE_PERF="1",
               FRONTLINE_INPUT=PLAY, FRONTLINE_SHOT_TRACE="2", FRONTLINE_RESOLUTION=str(args.lines),
               FRONTLINE_WIDESCREEN="16:9", FRONTLINE_MSAA=str(args.msaa), FRONTLINE_DRAW_DISTANCE="2")
    env.update(pair.split("=", 1) for pair in args.set)
    print(f"{args.lines} lines, 16:9, {args.msaa}x MSAA, 2x draw distance {' '.join(args.set)}")
    print("| Stage | | fps | game thread | drawing | submit | link | particles | GPU | GX draws | native draws |")
    print("|---|---|---|---|---|---|---|---|---|---|---|")
    failed = 0
    for stage in args.stages:
        with tempfile.TemporaryFile("w+", errors="replace") as log:
            code = subprocess.run([str(build / "apps/headless/frontline_headless"), str((ROOT / args.disc).resolve()),
                                   str(SECONDS)], env=dict(env, FRONTLINE_WARP=f"{stage}:hard"), stdout=log,
                                  stderr=subprocess.STDOUT, timeout=SECONDS + 60).returncode
            log.seek(0)
            found = seconds(log.read())
        if code != 0 or len(found) < FIGHT[0]:
            print(f"{stage}: failed (exit {code}, {len(found)} seconds)")
            failed = 1
            continue
        for name, (first, last) in (("still", IDLE), ("fighting", FIGHT)):
            part = found[first:last]

            def mean(key: str, digits: int) -> str:
                values = [s.get(key, 0.0) for s in part]
                return f"{statistics.fmean(values):.{digits}f}"

            share = 100 * sum(s.get("draw", 0) for s in part) / max(sum(s.get("thread", 0) for s in part), 1e-9)
            print(f"| {stage} | {name} | {mean('fps', 1)} | {mean('thread', 2)} | {mean('draw', 2)} ({share:.0f}%) | "
                  f"{mean('submit', 2)} | {mean('link', 2)} | {mean('particles', 2)} | {mean('gpu', 2)} | "
                  f"{mean('gx', 0)} | {mean('native', 0)} |", flush=True)
    return failed


if __name__ == "__main__":
    sys.exit(main())
