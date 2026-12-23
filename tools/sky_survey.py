#!/usr/bin/env python3
"""Before/after survey of the skies the GPU draws (ROADMAP GR9,
docs/port/skybox-plan.md): warps into each stage headless, keeps the whole sky
unrolled (the disc's and the new one) and two frames of play with each, measures
them, and writes a sheet to look at.

    tools/sky_survey.py                  every stage content/levels/sky.json has
    tools/sky_survey.py 3_2 2_2          only those (disc folder names)
    tools/sky_survey.py --no-play        only the unrolled skies: quicker

The sheet is build/sky_survey/index.html. Measured, of the sky above the horizon:

- Brightness: the mean of every direction, 0 to 255, and by height. The new sky
  should be within a fifth of the disc's (GUARD), so it fits the baked levels.
- Seams: across each edge of the cube, how much the picture jumps where a slope
  wouldn't, against the same just beside it. Clouds and stars give up to 2.5; the
  disc's skies all have seams, of 3.4 to 8.3, and have to show them (it's the
  check that this sees them); but for 3_1's, which is one flat color.

It exits with 1 if a stage failed to run, has a seam or is past the guard (the
sheet says which); the guard may be passed on purpose.
"""

import argparse
import concurrent.futures
import html
import json
import math
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import bpd as B  # noqa: E402
from grade_survey import read_ppm, to_png  # noqa: E402

SKY_FILE = ROOT / "content/levels/sky.json"
GUARD = 0.20
SEAM = 2.9  # times what's beside it
HEIGHTS = (75, 55, 35, 20, 10, 5)  # degrees
# Seconds after the start, and what the player does: up, then a third of the way round.
LOOK = "9:@LOOKUP+0.45,13:@LOOKRIGHT+2.1"
FRAMES = ((11, "ahead"), (16, "to the right"))


class Sky:
    """An unrolled sky: the way around across, straight up at the top."""

    def __init__(self, path):
        self.width, self.height, self.pixels = read_ppm(path)

    def at(self, x, y):
        """The brightness at a place, between its four pixels."""
        x, y = x * self.width - 0.5, min(max(y * self.height - 0.5, 0.0), self.height - 1.001)
        x0, y0 = math.floor(x), math.floor(y)
        fx, fy = x - x0, y - y0
        total = 0.0
        for dy, wy in ((0, 1 - fy), (1, fy)):
            for dx, wx in ((0, 1 - fx), (1, fx)):
                i = ((y0 + dy) * self.width + (x0 + dx) % self.width) * 3
                total += wx * wy * sum(self.pixels[i:i + 3])
        return total / 3

    def towards(self, d):
        length = math.sqrt(sum(c * c for c in d))
        x = math.atan2(-d[0], -d[1]) / (2 * math.pi) % 1.0
        return self.at(x, math.acos(max(-1.0, min(1.0, d[2] / length))) / math.pi)

    def row(self, y, step=4):
        start = y * self.width * 3
        row = self.pixels[start:start + self.width * 3]
        return sum(sum(row[c::3 * step]) for c in range(3)) / (3 * len(row[::3 * step]))

    def brightness(self):
        total = weights = 0.0
        for y in range(2, self.height // 2, 4):
            weight = math.sin((y + 0.5) / self.height * math.pi)  # a row near the top is a small circle
            total += weight * self.row(y)
            weights += weight
        return total / weights

    def by_height(self):
        return [round(sum(self.row(int(self.height * (0.5 - h / 180)) + k) for k in range(-6, 7, 3)) / 5)
                for h in HEIGHTS]

    def seams(self):
        """The worst edge: (the jump across it, that against the same beside it)."""
        # The upper cube's edges, by the two axes whose faces meet there.
        edges = [((0, s), (1, t)) for s in (1, -1) for t in (1, -1)]
        edges += [((a, s), (2, 1)) for a in (0, 1) for s in (1, -1)]
        worst = (0.0, 0.0)
        for (a, s), (b, t) in edges:
            along = 3 - a - b
            low = 0.12 if along == 2 else -0.95

            def jump(beside):
                values = []
                for i in range(160):
                    def at(angle):
                        d = [0.0, 0.0, 0.0]
                        d[a] = s * math.cos(math.pi / 4 + beside + angle) * math.sqrt(2)
                        d[b] = t * math.sin(math.pi / 4 + beside + angle) * math.sqrt(2)
                        d[along] = low + (0.95 - low) * i / 159
                        return self.towards(d)
                    hair = 0.0035  # about a pixel
                    # A slope is twice as big twice as far apart; a break isn't.
                    values.append(2 * (at(hair) - at(-hair)) - (at(2 * hair) - at(-2 * hair)))
                # A break goes one way for a good stretch of the edge; detail doesn't.
                return sum(abs(sum(values[k:k + 10])) / 10 for k in range(0, 160, 10)) / 16

            across = jump(0.0)
            ratio = across / max(sum(map(jump, (0.02, -0.02, 0.035, -0.035, 0.05, -0.05))) / 6, 0.05)
            if ratio > worst[1]:
                worst = (across, ratio)
        return worst


def run(stage, kind, folder, args):
    """One run: `kind` new or original. Its log."""
    folder.mkdir(parents=True, exist_ok=True)
    for old in folder.iterdir():
        old.unlink()
    env = dict(os.environ, FRONTLINE_WARP=f"{stage}:easy", FRONTLINE_RESOLUTION=str(args.resolution),
               FRONTLINE_WIDESCREEN="16:9", FRONTLINE_INPUT=LOOK,
               FRONTLINE_SKY="original" if kind == "original" else "realistic")
    seconds = 9 if args.no_play else FRAMES[-1][0] + 1
    if kind == "new":
        env["FRONTLINE_SKY_DUMP"] = str(folder)
    command = [str(ROOT / args.build / "apps/headless/frontline_headless"), str(B.DEFAULT_DISC), str(seconds)]
    if not args.no_play:
        command.append(str(folder))
    with open(folder / "log.txt", "w") as log:
        code = subprocess.run(command, env=env, stdout=log, stderr=subprocess.STDOUT, check=False,
                              timeout=300).returncode
    keep = {f"frame{second:03d}.ppm" for second, _ in FRAMES}
    for frame in folder.glob("frame*.ppm"):
        if frame.name not in keep:
            frame.unlink()
    return code


def measure(path):
    sky = Sky(path)
    step, ratio = sky.seams()
    result = {"mean": sky.brightness(), "heights": sky.by_height(), "step": step, "ratio": ratio}
    result["png"] = to_png(path)
    path.unlink()
    return result


def survey(stage, args, out):
    folder = out / stage
    kinds = ("new",) if args.no_play else ("new", "original")
    with concurrent.futures.ThreadPoolExecutor(len(kinds)) as pool:
        code = max(abs(c) for c in pool.map(lambda kind: run(stage, kind, folder / kind, args), kinds))
    result = {"stage": stage, "code": code, "problems": [], "frames": []}
    if code != 0:
        result["problems"].append(f"the game ended with {code}")
    for kind in ("original", "new"):
        dumps = list((folder / "new").glob(f"*_{kind}.ppm"))
        if not dumps:
            result["problems"].append("no sky was drawn: see its log")
            return result
        result[kind] = measure(dumps[0])
    for second, what in FRAMES:
        pair = [folder / kind / f"frame{second:03d}.ppm" for kind in ("original", "new")]
        if all(p.exists() for p in pair):
            result["frames"].append((what, [to_png(p) for p in pair]))
        for p in pair:
            p.unlink(missing_ok=True)
    result["change"] = result["new"]["mean"] / max(result["original"]["mean"], 1e-6) - 1
    if abs(result["change"]) > GUARD:
        result["problems"].append(f"brightness {result['change']:+.0%}, past the guard")
    if result["new"]["ratio"] > SEAM:
        result["problems"].append(f"a seam: {result['new']['ratio']:.1f} times what's beside it")
    return result


def sheet(results, out):
    def picture(path):
        return f"<img src='{path.relative_to(out)}'>"

    def caption(m):
        heights = ", ".join(f"{v} at {h}°" for h, v in zip(HEIGHTS, m["heights"]))
        return (f"<small>brightness {m['mean']:.0f} ({heights}) · worst edge {m['ratio']:.1f} times "
                f"what's beside it</small>")

    rows = []
    for r in results:
        state = "; ".join(r["problems"]) or "ok"
        change = f" · brightness {r['change']:+.0%}" if "change" in r else ""
        rows.append(f"<h2>{r['stage']}<span class='{'bad' if r['problems'] else 'ok'}'>{html.escape(state)}</span>"
                    f"<small>{change}</small></h2>")
        if "new" in r:
            rows.append("<table><tr>" + "".join(f"<td>{picture(r[k]['png'])}{caption(r[k])}</td>"
                                                for k in ("original", "new")) + "</tr>")
            for what, pair in r["frames"]:
                rows.append("<tr>" + "".join(f"<td>{picture(p)}<small>{what}</small></td>" for p in pair) + "</tr>")
            rows.append("</table>")
    (out / "index.html").write_text(
        "<!DOCTYPE html><html><head><meta charset='utf-8'><title>Sky survey</title><style>"
        "body{font:14px -apple-system,sans-serif;background:#1c1c1e;color:#eee;margin:24px}"
        "table{border-collapse:collapse}td{padding:6px;vertical-align:top;width:50%}img{width:100%;display:block}"
        "small{color:#aaa;font-weight:normal}h2 span{font-size:14px;margin:0 8px}.ok{color:#7c7}.bad{color:#f88}"
        "</style></head><body><h1>Sky survey</h1><p>Left: the disc's. Right: the GPU's.</p>"
        + "".join(rows) + "</body></html>")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("stages", nargs="*")
    ap.add_argument("--no-play", action="store_true", help="only the unrolled skies")
    ap.add_argument("--jobs", type=int, default=5, help="stages at once, two games each (default 5)")
    ap.add_argument("--resolution", type=int, default=720)
    ap.add_argument("--build", default="build/release")
    ap.add_argument("--out", default="build/sky_survey")
    args = ap.parse_args()
    stages = args.stages or [s for s, sky in sorted(json.loads(SKY_FILE.read_text())["stages"].items())
                             if sky != "original" and "." not in s and not s.startswith("7_")]
    out = ROOT / args.out
    out.mkdir(parents=True, exist_ok=True)
    results = []
    with concurrent.futures.ProcessPoolExecutor(args.jobs) as pool:
        for r in pool.map(survey, stages, [args] * len(stages), [out] * len(stages)):
            results.append(r)
            if "new" in r:
                o, n = r["original"], r["new"]
                print(f"{r['stage']}: brightness {o['mean']:.0f} -> {n['mean']:.0f} ({r['change']:+.0%}), worst edge "
                      f"{o['ratio']:.1f} -> {n['ratio']:.1f}  {'; '.join(r['problems']) or 'ok'}", flush=True)
            else:
                print(f"{r['stage']}: {'; '.join(r['problems'])}", flush=True)
    sheet(results, out)
    print(f"sheet: {out / 'index.html'}")
    sys.exit(1 if any(r["problems"] for r in results) else 0)


if __name__ == "__main__":
    main()
