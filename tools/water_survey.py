#!/usr/bin/env python3
"""Before/after survey of the water the GPU draws (ROADMAP GR10,
docs/port/water-plan.md): warps into each stage headless, stops the game, goes
round the places people walk, and draws each view with the disc's water and with
the new one. It writes a sheet of those where the water shows most.

    tools/water_survey.py                    every stage content/levels/water.json has
    tools/water_survey.py 3_1 3_1.night      only those (disc folder names)
    tools/water_survey.py 1_3 --views 8      more of it
    tools/water_survey.py 6_1 --at=48,-120,-20.5   from there, all six ways round
    tools/water_survey.py --cost             what it costs, not how it looks

The sheet is build/water_survey/index.html. The places are the picture tour's own
(game/world/WorldTour.h): the start, the loaders and some of the path nodes, six
ways round each. As the game is stopped, only the water can differ: the views
that differ most show most of it.

Measured where the two differ: the mean color of each. The new water should be
within a third of the disc's brightness (GUARD), so it fits the baked level.

--cost times the GPU at the views that showed most in the last survey: each is held
with one water and then the other, one stage at a time, at --resolution (1440
unless given) with --msaa, with the game sped up to keep the GPU at its full
clock. Leave the Mac alone meanwhile. About 25 s a stage.

It exits with 1 if a stage failed to run, has no water or is past the guard (the
sheet says which); the guard may be passed on purpose.
"""

import argparse
import concurrent.futures
import html
import json
import math
import os
import re
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import bpd as B  # noqa: E402
from grade_survey import read_ppm, to_png  # noqa: E402

WATER_FILE = ROOT / "content/levels/water.json"
GUARD = 0.33
OFF = 4  # of 255: a pixel this different is water
APART = 15.0  # between two places shown, if there are enough
# When to stop the game, in seconds: once the picture is up, and a scene before it over.
FREEZE, FREEZE_AT = 10, {"4_1": 15, "6_1": 33}
# More places to look from: 6_1 has no path nodes, so on its beach and in its
# surf; in 1_1 and 5_2 the tour's own don't see the water.
MORE = {"1_1": "60,-10,-1.9,1,4,3,2;-150,20,-3,6,3,4,5", "5_2": "-70,-505,-32",
        "6_1": "48,-122,-20.7;100,-112,-20.5;75,-100,-19.5;110,-135,-21"}
LIMIT = 150  # seconds for a tour


def tour(stage, folder, args, at, **more):
    """Goes round it. The log, and whether it got to the end."""
    folder.mkdir(parents=True, exist_ok=True)
    for old in [p for p in folder.iterdir() if p.is_file()]:
        old.unlink()
    name, _, variant = stage.partition(".")
    freeze = FREEZE_AT.get(name, FREEZE)
    env = dict(os.environ, FRONTLINE_WARP=f"{name}:easy", FRONTLINE_RESOLUTION=str(args.resolution),
               FRONTLINE_WIDESCREEN="16:9", FRONTLINE_NO_AUDIO="1", FRONTLINE_WATER="realistic",
               FRONTLINE_TIME_OF_DAY=variant or "original", FRONTLINE_FREEZE_AT=str(freeze),
               FRONTLINE_WORLD_TOUR=str(folder), FRONTLINE_WORLD_TOUR_AT=at,
               FRONTLINE_WORLD_TOUR_NODES=str(args.nodes), **more)
    command = [str(ROOT / args.build / "apps/headless/frontline_headless"), str(B.DEFAULT_DISC), str(freeze + LIMIT)]
    path = folder / "log.txt"
    with open(path, "w") as log:
        game = subprocess.Popen(command, env=env, stdout=log, stderr=subprocess.STDOUT)
        try:
            while game.poll() is None and "tour: done" not in path.read_text(errors="replace"):
                time.sleep(0.25)
        finally:
            if game.poll() is None:
                game.terminate()
                game.wait()
    text = path.read_text(errors="replace")
    return text, "tour: done" in text


def compare(pair):
    """How much of a view differs, and the mean color of each there."""
    (width, height, a), (_, _, b) = (read_ppm(p) for p in pair)
    count = total = 0
    sums = [[0, 0, 0], [0, 0, 0]]
    for y in range(0, height, 6):
        for k in range(y * width * 3, (y + 1) * width * 3, 18):
            total += 1
            p, q = a[k:k + 3], b[k:k + 3]
            if p != q and max(abs(p[0] - q[0]), abs(p[1] - q[1]), abs(p[2] - q[2])) > OFF:
                count += 1
                for c in range(3):
                    sums[0][c] += p[c]
                    sums[1][c] += q[c]
    return count / total, [[v / max(count, 1) for v in s] for s in sums]


def choose(views, places, most):
    """The best views: one from a place, places apart from each other first."""
    chosen, waiting = [], []
    for view in sorted(views, key=lambda v: -v["share"]):
        if any(view["stop"] == v["stop"] for v in chosen + waiting):
            continue
        near = any(math.dist(places[view["stop"]], places[v["stop"]]) < APART for v in chosen)
        (waiting if near else chosen).append(view)
    return (chosen + waiting)[:most]


def survey(stage, args, out):
    folder = out / stage
    log, done = tour(stage, folder, args, args.at or ";".join(["stops", *filter(None, [MORE.get(stage.partition(".")[0])])]))
    result = {"stage": stage, "problems": [] if done else ["the game ended before the tour did"], "views": [], "note": ""}
    made = re.search(r"water \S+: (\d+ triangles replaced, a map of \d+ x \d+)", log)
    result["note"] = made.group(1) if made else ""
    if not made:
        why = re.search(r"frontline: (water \S+: none.*)", log)
        result["problems"].append(why.group(1) if why else "it has no new water: see its log")
    where = dict(re.findall(r"tour: (\S+) is (\S+)", log))
    views = []
    for first in sorted(folder.glob("*_original.ppm")):
        stop, look = re.fullmatch(r"(.+)_(\d)_original\.ppm", first.name).groups()
        pair = [first, first.with_name(f"{stop}_{look}_realistic.ppm")]
        share, colors = compare(pair)
        views.append({"stop": stop, "look": look, "pair": pair, "share": share, "colors": colors,
                      "what": f"{stop} ({where.get(stop, '--at')}), look {look}"})
    seen = len(views)
    if not args.at:
        places = {stop: [float(v) for v in at.split(",")[:3]] for stop, at in where.items()}
        kept = choose(views, places, args.views)
        result["note"] += f", seen in {seen} views from {len({v['stop'] for v in views})} of {len(places)} places"
    else:
        kept = views
    for v in views:
        if v in kept:
            v["png"] = [to_png(p) for p in v["pair"]]
        for p in v["pair"]:
            p.unlink()
    result["views"] = kept
    if not args.at:
        (folder / "views.json").write_text(json.dumps(
            [dict(at=where[v["stop"]], **{k: v[k] for k in ("stop", "look", "share")}) for v in kept]))
    weight = sum(v["share"] for v in views)
    if weight > 0:
        result["mean"] = [sum(v["share"] * sum(v["colors"][k]) / 3 for v in views) / weight for k in range(2)]
        result["change"] = result["mean"][1] / max(result["mean"][0], 1e-6) - 1
        if abs(result["change"]) > GUARD:
            result["problems"].append(f"brightness {result['change']:+.0%}, past the guard")
    elif made:
        result["problems"].append("no view shows it")
    return result


def cost(stages, args, out):
    """Times each stage's best views; a line for each."""
    print(f"GPU, milliseconds a frame at {args.resolution} lines, MSAA {args.msaa}: the disc's water, the new")
    worst = 0.0
    for stage in stages:
        views = json.loads((out / stage / "views.json").read_text())[:args.views]
        at = ";".join(f"{v['at']},{v['look']}" for v in views)
        log, done = tour(stage, out / stage / "cost", args, at, FRONTLINE_WORLD_TOUR_HOLD="700", FRONTLINE_PERF="1",
                         FRONTLINE_RETRACE_RATE="300",  # (kept busy, or the GPU slows its clock)
                         FRONTLINE_MSAA=str(args.msaa))
        for p in (out / stage / "cost").glob("*.ppm"):
            p.unlink()
        # The last whole second of each stretch.
        times = [re.findall(r"\[perf\] [\d.]+ fps .*? gpu ([\d.]+)", part)[1:]
                 for part in re.split(r"tour: at .* water\n", log)[1:]]
        for i, view in enumerate(views):
            pair = times[2 * i:2 * i + 2]
            if not done or len(pair) < 2 or not all(pair):
                print(f"{stage} {view['stop']}: not timed, see its log")
                continue
            old, new = (float(p[0]) for p in pair)
            worst = max(worst, new - old)
            print(f"{stage} {view['stop']} look {view['look']} ({view['share']:.0%} of it water): {old:.2f}, {new:.2f} "
                  f"({new - old:+.2f})", flush=True)
    print(f"the most: {worst:+.2f}")


def sheet(results, out):
    def color(c):
        text = ", ".join(f"{v:.0f}" for v in c)
        return f"<i style='background:rgb({text})'></i>{text}"

    rows = []
    for r in results:
        state = "; ".join(r["problems"]) or "ok"
        change = f" · the water's brightness {r['mean'][0]:.0f} to {r['mean'][1]:.0f} ({r['change']:+.0%})" if "mean" in r else ""
        rows.append(f"<h2>{r['stage']}<span class='{'bad' if r['problems'] else 'ok'}'>{html.escape(state)}</span>"
                    f"<small>{r['note']}{change}</small></h2><table>")
        for v in r["views"]:
            rows.append("<tr>" + "".join(
                f"<td><img src='{png.relative_to(out)}'><small>{what}{color(c)}</small></td>"
                for png, c, what in zip(v["png"], v["colors"], (f"{v['what']} · {v['share']:.0%} changed · ", ""))) + "</tr>")
        rows.append("</table>")
    (out / "index.html").write_text(
        "<!DOCTYPE html><html><head><meta charset='utf-8'><title>Water survey</title><style>"
        "body{font:14px -apple-system,sans-serif;background:#1c1c1e;color:#eee;margin:24px}"
        "table{border-collapse:collapse}td{padding:6px;vertical-align:top;width:50%}img{width:100%;display:block}"
        "small{color:#aaa;font-weight:normal}h2 span{font-size:14px;margin:0 8px}.ok{color:#7c7}.bad{color:#f88}"
        "i{display:inline-block;width:12px;height:12px;margin:0 5px;vertical-align:-1px;border:1px solid #555}"
        "</style></head><body><h1>Water survey</h1><p>Left: the disc's. Right: the GPU's. The squares are the mean "
        "color of what changed.</p>" + "".join(rows) + "</body></html>")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("stages", nargs="*")
    ap.add_argument("--views", type=int, default=5, help="views of each stage in the sheet (default 5)")
    ap.add_argument("--nodes", type=int, default=24, help="path nodes to look from (default 24)")
    ap.add_argument("--at", help="<x>,<y>,<z>[,<four compartments>][;...]: from there instead, all six ways")
    ap.add_argument("--jobs", type=int, default=6, help="stages at once, a game each (default 6)")
    ap.add_argument("--resolution", type=int)
    ap.add_argument("--msaa", type=int, default=4, help="for --cost")
    ap.add_argument("--cost", action="store_true", help="time the views of the last survey")
    ap.add_argument("--build", default="build/release")
    ap.add_argument("--out", default="build/water_survey")
    args = ap.parse_args()
    args.resolution = args.resolution or (1440 if args.cost else 720)
    if args.at and len(args.stages) != 1:
        ap.error("--at is for one stage")
    stages = args.stages or [s for s, water in sorted(json.loads(WATER_FILE.read_text())["stages"].items())
                             if water != "original"]
    out = ROOT / args.out
    out.mkdir(parents=True, exist_ok=True)
    if args.cost:
        cost(stages, args, out)
        return
    results = []
    with concurrent.futures.ProcessPoolExecutor(args.jobs) as pool:
        for r in pool.map(survey, stages, [args] * len(stages), [out] * len(stages)):
            results.append(r)
            change = f", brightness {r['mean'][0]:.0f} -> {r['mean'][1]:.0f} ({r['change']:+.0%})" if "mean" in r else ""
            print(f"{r['stage']}: {len(r['views'])} views{change}  {'; '.join(r['problems']) or 'ok'}", flush=True)
    sheet(results, out)
    print(f"sheet: {out / 'index.html'}")
    sys.exit(1 if any(r["problems"] for r in results) else 0)


if __name__ == "__main__":
    main()
