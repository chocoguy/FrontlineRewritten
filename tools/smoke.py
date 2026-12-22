#!/usr/bin/env python3
"""Smoke test: boot the game and play every stage headless, on your disc.

Together with tools/codecheck.py it replaces the decomp's regress.py, now
that there's no GameCube build to match. It checks that nothing crashes:

- Boot: the intro and the shell for --boot seconds. A scripted controller
  (BOOT_INPUT) answers the no-card prompt, skips the logos and browses the
  main menu's entries.
- Stages: each stage warped into on Hard (FRONTLINE_WARP) and left running for
  --seconds.

A run passes if it lasts its time without crashing or hanging. With
--draw-check it must also draw without changing the game (FRONTLINE_DRAW_CHECK,
named by tools/drawcheck.py): the logs are checked together at the end.

With --picture-check the scene renderer's picture must match the GX path's
(FRONTLINE_RENDER=verify, platform/src/render/): both draw every frame and the
two are compared, single edge pixels aside. --nudge <steps> also moves each draw
but the level's by that many float steps, to see what rounding alone does to the
picture ("1w": steps of the world's coordinates); with it, a cluster isn't a
failure.

    python3 tools/smoke.py                       # boot + missions 1-6, into build/smoke/<time>
    python3 tools/smoke.py --stages 1_1 6_1 --seconds 30

Frame hashes don't make a picture check here: the menus animate and headless
timing isn't deterministic, so two runs of one build shared as little as half
their frames (2026-12-19). For changes meant to leave the program alone,
compare the compiled code with tools/codecheck.py instead.

Mission 7 (the multiplayer maps) is left out unless named: warping into one
crashes in its level script (CAnimObject::SetAnimationState from
BIFunc_PlayAnimationOnOther), as it did before the restructure.
"""

import argparse
import concurrent.futures
import datetime
import json
import os
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

STAGES = ["1_1", "1_2", "1_3", "1_4", "2_1", "2_2", "2_3", "3_1", "3_2", "3_3", "4_1", "4_2", "4_3",
          "5_1", "5_2", "5_3", "5_4", "6_1", "6_2"]
MULTIPLAYER = ["7_1", "7_2", "7_3", "7_4", "7_5", "7_6", "7_7", "7_8"]

# --draw-check's stages: walk, look round, aim and fire, so there's more to draw.
PLAY_INPUT = "8:SUP+12,22:@LOOKRIGHT+1,24:SUP+8,33:@AIM+3,34:@FIRE+1,37:SUP+10,48:@LOOKLEFT+2,51:SUP+10"

# --picture-check fails a stage with clusters in more than one copy in this
# many. Rounding alone makes one in some 15,000 (docs/port/renderer-plan.md);
# the log lists every copy with one.
PICTURE_ODDS = 1000

# The no-card prompt, the EA logo and title skipped, then the main menu's
# entries (Play, Personal Records, Credits, Options, Multiplayer) and back.
BOOT_INPUT = "3:A,8:START,12:START,17:RIGHT,20:RIGHT,23:RIGHT,26:RIGHT,29:LEFT,32:LEFT,35:LEFT,38:LEFT"



def run(headless: Path, image: Path, disc: Path, seconds: int, log: Path, env: dict) -> int:
    env = dict(os.environ, FRONTLINE_GAME_IMAGE=str(image), **env)
    with open(log, "w") as out:
        try:
            return subprocess.run([str(headless), str(disc), str(seconds)], env=env, stdout=out,
                                  stderr=subprocess.STDOUT, timeout=seconds + 120).returncode
        except subprocess.TimeoutExpired:
            out.write("\nsmoke.py: timed out\n")
            return -1


def lasted(log: Path, seconds: int) -> bool:
    return f"[headless] {seconds} s:" in log.read_text(errors="replace")


def pictures(log: Path) -> dict:
    """What FRONTLINE_RENDER=verify made of a run: its last summary."""
    text = log.read_text(errors="replace")
    sums = re.findall(r"^\[scene\] (\d+) frame copies compared: (\d+) differ, ([\d.]+) pixels a copy off by more "
                      r"than \d+; (\d+) with clusters, the largest (\d+) pixels$", text, re.M)
    if not sums:
        return {"copies": 0}
    copies, differ, off, clustered, largest = sums[-1]
    return {"copies": int(copies), "differ": int(differ), "off": float(off), "clustered": int(clustered),
            "largest": int(largest)}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--build", default="build/release", help="the build folder (default build/release)")
    parser.add_argument("--disc", default="orig/GMFE69/disc", help="the extracted disc")
    parser.add_argument("--stages", nargs="*", help="stages to play (default: missions 1-6; 'all' adds mission 7, 'none' plays none)")
    parser.add_argument("--seconds", type=int, default=75, help="seconds a stage runs (default 75)")
    parser.add_argument("--boot", type=int, default=45, help="seconds of the boot run; 0 skips it (default 45)")
    parser.add_argument("--jobs", type=int, default=4, help="stages run at once (default 4)")
    parser.add_argument("--draw-check", action="store_true",
                        help="also check that drawing changes nothing in the game (docs/architecture/0005)")
    parser.add_argument("--picture-check", action="store_true",
                        help="also compare the scene renderer's picture with the GX path's, frame by frame")
    parser.add_argument("--nudge", help="with --picture-check: move things by this many float steps, to see what rounding does")
    parser.add_argument("--out", help="where the logs go (default build/smoke/<time>)")
    args = parser.parse_args()

    build = ROOT / args.build
    headless = build / "apps/headless/frontline_headless"
    image = build / "game/FrontlineGame.so"
    disc = (ROOT / args.disc).resolve()
    for path in (headless, image, disc):
        if not path.exists():
            sys.exit(f"smoke.py: {path} is missing")
    stages = args.stages if args.stages else STAGES
    if stages == ["all"]:
        stages = STAGES + MULTIPLAYER
    elif stages == ["none"]:
        stages = []
    out = Path(args.out) if args.out else ROOT / "build/smoke" / datetime.datetime.now().strftime("%Y%m%d-%H%M%S")
    out.mkdir(parents=True, exist_ok=True)
    results = {"stages": {}}
    failed = []

    if args.boot > 0:
        log = out / "boot.log"
        code = run(headless, image, disc, args.boot, log, {"FRONTLINE_INPUT": BOOT_INPUT})
        ok = code == 0 and lasted(log, args.boot)
        results["boot"] = {"exit": code, "ok": ok}
        print(f"boot: {'ok' if ok else 'FAILED'} (exit {code})")
        if not ok:
            failed.append("boot")

    def stage(name: str):
        log = out / f"{name}.log"
        env = {"FRONTLINE_WARP": f"{name}:hard"}
        if args.draw_check:
            env.update(FRONTLINE_DRAW_CHECK="1", FRONTLINE_INPUT=PLAY_INPUT)
        if args.picture_check:
            env.update(FRONTLINE_RENDER="verify", FRONTLINE_INPUT=PLAY_INPUT)
            if args.nudge:
                env["FRONTLINE_VERIFY_NUDGE"] = args.nudge
        code = run(headless, image, disc, args.seconds, log, env)
        return name, code, code == 0 and lasted(log, args.seconds)

    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        for name, code, ok in pool.map(stage, stages):
            results["stages"][name] = {"exit": code, "ok": ok}
            said = ""
            if args.picture_check:
                p = results["stages"][name]["picture"] = pictures(out / f"{name}.log")
                if p["copies"] == 0:
                    said = "; nothing for the scene to draw"
                else:
                    said = (f"; {p['copies']} copies, {p['off']:.1f} pixels off a copy, {p['clustered']} with clusters "
                            f"(largest {p['largest']} pixels)")
                    if p["clustered"] > p["copies"] / PICTURE_ODDS and not args.nudge:
                        ok = results["stages"][name]["ok"] = False
            print(f"{name}: {'ok' if ok else 'FAILED'} (exit {code}){said}")
            if not ok:
                failed.append(name)

    if args.draw_check and stages:
        logs = [str(out / f"{name}.log") for name in stages]
        check = subprocess.run([sys.executable, str(ROOT / "tools/drawcheck.py"), "--image", str(image)] + logs)
        results["drawing"] = {"ok": check.returncode == 0}
        if check.returncode != 0:
            failed.append("drawing")

    (out / "results.json").write_text(json.dumps(results, indent=2) + "\n")
    print(f"\n{'all passed' if not failed else 'failed: ' + ', '.join(failed)}; logs in {out}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
