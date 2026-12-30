#!/usr/bin/env python3
"""Survey of the stages' other time of day (ROADMAP ME7, docs/architecture/0023-day-and-night.md):
warps into each stage headless as it is on the disc and at the other time, stops the game,
looks from the same places, and puts the two side by side.

    tools/time_survey.py                every stage that has another time
    tools/time_survey.py 1_1 2_2        only those (disc folder names)
    tools/time_survey.py 1_1 --reuse    keeps the disc's pictures of the last survey: quicker,
                                        while a look is being made
    tools/time_survey.py check          the files only: that each stage has its one version,
                                        with a stamp and a sky, and that they're well-formed

The sheet is build/time_survey/index.html. Measured, of the whole of each view: how bright
it is, 0 to 255. By night a stage should be darker than the disc's and by day brighter
(DARKER, BRIGHTER), and never too dark to play (LEAST, on average over its views).

A look is content/levels/<stage>.night.json or .day.json, with "<stage>.night" or ".day" in
sky.json. 1_2, aboard the U-boat, and 5_2, down the mine, never see the sky and have none.

It exits with 1 if a stage failed to run or is past a guard (the sheet says which).
"""

import argparse
import concurrent.futures
import html
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
from grade_survey import read_ppm, to_png  # noqa: E402
from water_survey import tour  # noqa: E402

LEVELS = ROOT / "content/levels"
DARKER, BRIGHTER, LEAST = 0.8, 1.25, 9.0
NONE = ("1_2", "5_2")
UNSTAMPED = ("6_1", "6_2")  # (the disc has no date for D-Day's)
# Where to look from: a place, its compartments and one of the tour's six ways round
# (game/world/WorldTour.h). Outdoors mostly, and a room or two.
VIEWS = {
    "1_1": (
        "16.98,36.35,-1.89,1,4,3,2,0",
        "-12.79,50.94,1.20,2,5,4,3,4",
        "-18.02,48.11,-1.78,6,3,4,5,0",
        "-124.19,67.92,-1.89,6,3,4,5,4",
        "31.62,-17.37,-1.95,2,5,4,3,2",
    ),
    "1_3": (
        "75.38,-40.50,-2.82,4,1,2,3,0",
        "75.38,-40.50,-2.82,4,1,2,3,2",
        "66.39,-76.93,-2.49,4,1,2,3,0",
        "66.39,-76.93,-2.49,4,1,2,3,2",
    ),
    "1_4": (
        "-7.58,263.46,-2.99,1,2,3,4,4",
        "1.03,343.61,-8.00,2,3,4,5,0",
        "101.31,220.71,-2.49,2,3,4,5,0",
        "133.58,185.64,-2.49,1,2,3,4,0",
        "112.34,231.08,-2.49,2,3,4,5,4",
    ),
    "2_1": (
        "-139.33,207.91,-41.72,0,3,2,1,0",
        "-139.33,207.91,-41.72,0,3,2,1,2",
        "-409.47,74.94,-41.68,6,3,5,4,2",
        "-20.85,112.93,-41.38,1,3,2,4,2",
    ),
    "2_2": (
        "-26.54,88.38,11.93,4,3,2,1,0",
        "-59.58,248.05,11.94,11,10,9,8,0",
        "-2.55,63.91,11.93,5,1,3,2,0",
        "-42.25,25.47,11.92,0,1,3,2,0",
        "67.75,378.21,7.75,14,13,12,11,0",
    ),
    "2_3": (
        "196.88,54.07,1.60,11,10,9,8,0",
        "155.23,50.80,5.88,7,6,5,4,0",
        "269.72,20.69,23.83,13,12,11,10,0",
        "5.98,-25.90,3.51,0,3,2,1,0",
        "95.23,69.00,4.59,6,9,8,7,0",
    ),
    "3_1": (
        "78.36,259.71,6.05,6,3,5,4,0",
        "81.79,237.44,10.02,6,3,5,4,0",
        "4.83,-9.77,19.86,2,3,5,4,3",
        "-4.17,60.68,19.77,3,6,5,4,0",
        "0.35,-71.38,19.79,1,3,2,4,0",
    ),
    "3_2": (
        "-8.53,-55.94,1.60,0,1,2,3,4",
        "-5.00,-57.99,1.60,5,1,2,3,4",
        "-17.24,35.72,1.80,9,8,7,6,2",
        "-27.43,37.28,1.60,5,8,7,6,0",
        "29.37,67.92,2.00,9,8,7,6,4",
    ),
    "3_3": (
        "-88.96,41.69,1.72,5,3,2,4,2",
        "-145.83,43.41,2.03,4,6,5,7,2",
        "-86.56,48.64,1.62,1,3,2,4,2",
        "-67.35,56.12,1.60,4,3,2,1,2",
        "-184.63,52.44,1.62,7,6,5,4,2",
    ),
    "4_1": (
        "-83.15,-31.56,-0.60,12,11,10,9,0",
        "-74.57,-48.22,-4.77,9,10,11,12,0",
        "17.75,6.23,-5.00,4,1,2,3,0",
        "-114.10,-23.93,-1.42,12,11,10,9,0",
        "-79.43,-51.77,-5.42,10,7,8,9,0",
    ),
    "4_2": (
        "-17.54,1.90,5.07,1,2,3,4,0",
        "58.23,0.83,3.61,3,4,5,6,0",
        "158.23,0.83,4.34,5,2,3,4,0",
        "200.73,0.83,4.36,7,4,5,6,0",
        "87.61,1.68,4.41,3,4,5,6,4",
    ),
    "4_3": (
        "388.80,-254.92,34.12,6,5,4,3,0",
        "473.14,-268.29,34.11,1,4,3,2,0",
        "476.40,-265.49,34.13,1,4,3,2,2",
        "349.01,-249.06,34.09,4,3,2,1,0",
        "488.29,-355.91,34.12,2,3,4,5,2",
    ),
    "5_1": (
        "163.76,84.94,0.59,6,9,8,7,2",
        "186.92,100.27,0.57,7,9,8,10,0",
        "-10.26,-4.11,3.51,0,1,2,3,0",
        "-10.26,-4.11,3.51,0,1,2,3,4",
        "164.75,58.95,2.46,8,6,5,7,2",
    ),
    "5_3": (
        "-52.51,-834.05,-0.38,4,3,2,1,4",
        "-29.54,-791.28,-2.12,0,3,2,1,2",
        "-81.36,-680.65,-8.92,0,3,2,1,4",
        "-109.28,-634.22,-4.38,0,1,2,3,0",
        "-109.28,-634.22,-4.38,0,1,2,3,4",
    ),
    "5_4": (
        "-64.75,12.29,1.97,0,1,2,3,0",
        "-22.75,7.09,1.97,0,1,2,3,0",
        "-97.06,5.77,1.97,0,1,2,3,4",
        "-84.31,-3.33,1.97,0,1,2,3,4",
        "-43.00,31.79,1.97,0,1,2,3,2",
    ),
    "6_1": (
        "49.93,-319.48,-20.50,0,1,2,3,0",
        "49.93,-319.48,-20.50,0,1,2,3,2",
        "49.93,-319.48,-20.50,0,1,2,3,4",
    ),
    "6_2": (
        "40.79,10.26,13.61,12,13,10,11,2",
        "40.79,10.26,13.61,12,13,10,11,3",
        "40.79,10.26,13.61,12,13,10,11,4",
        "50.67,-6.83,1.54,4,1,2,3,1",
        "59.10,-3.44,1.54,4,1,2,3,4",
    ),
}


def other(stage):
    """The variant a stage has, or None."""
    have = [v for v in ("night", "day") if (LEVELS / f"{stage}.{v}.json").exists()]
    return have[0] if len(have) == 1 else None


def check():
    problems = []
    sky = json.loads((LEVELS / "sky.json").read_text())["stages"]
    for stage in sorted([*VIEWS, *NONE]):
        have = [v for v in ("night", "day") if (LEVELS / f"{stage}.{v}.json").exists()]
        if len(have) != (0 if stage in NONE else 1):
            problems.append(f"{stage}: {' and '.join(have) or 'no other time'}")
        for variant in have:
            name = f"{stage}.{variant}"
            root = json.loads((LEVELS / f"{name}.json").read_text())
            level = root.get("level", {})
            if root.get("format") != "frontline-level-overlay" or root.get("stage") != stage:
                problems.append(f"{name}: not this stage's overlay")
            if root.get("edits") or set(root) - {"format", "version", "stage", "edits", "level"}:
                problems.append(f"{name}: only its lighting and stamp are used; the rest belongs in {stage}.json")
            needs = ["worldTint", "volumeTint", "fog"] + ([] if stage in UNSTAMPED else ["stamp"])
            problems += [f"{name}: no {part}" for part in needs if part not in level]
            if name not in sky:
                problems.append(f"{name}: no sky in sky.json")
    for key in sky:
        stage, _, variant = key.partition(".")
        if variant and not (LEVELS / f"{key}.json").exists():
            problems.append(f"sky.json: {key} is a time the stage hasn't got")
    return problems


def brightness(path):
    width, height, rgb = read_ppm(path)
    row = width * 3
    rows = [rgb[y * row:(y + 1) * row] for y in range(0, height, 4)]
    return sum(0.2126 * sum(r[0::12]) + 0.7152 * sum(r[1::12]) + 0.0722 * sum(r[2::12]) for r in rows) / (
        len(rows) * len(rows[0][0::12]))


def pictures(stage, variant, args, out):
    """[(picture, how bright it is)] of a stage's views; variant "" for the disc's."""
    folder = out / stage / (variant or "disc")
    kept = folder / "views.json"
    if args.reuse and not variant and kept.exists():
        return [(folder / name, bright) for name, bright in json.loads(kept.read_text())]
    name = f"{stage}.{variant}" if variant else stage
    log, done = tour(name, folder, args, ";".join(VIEWS[stage]), FRONTLINE_WORLD_TOUR_HOLD="8")
    views = []
    for i, view in enumerate(VIEWS[stage]):
        path = folder / f"at{i}_{view.rpartition(',')[2]}_realistic.ppm"
        if not done or not path.exists():
            return None
        views.append((to_png(path).name, brightness(path)))
    for ppm in folder.glob("*.ppm"):
        ppm.unlink()
    kept.write_text(json.dumps(views))
    return [(folder / png, bright) for png, bright in views]


def judge(stage, variant, disc, relit):
    if disc is None or relit is None:
        return ["the game ended before the tour did: see its log"], (0.0, 0.0)
    was, now = (sum(b for _, b in views) / len(views) for views in (disc, relit))
    problems = []
    if variant == "night" and now > was * DARKER:
        problems.append("hardly darker than by day")
    if variant == "day" and now < was * BRIGHTER:
        problems.append("hardly brighter than by night")
    if now < LEAST:
        problems.append("too dark to play")
    return problems, (was, now)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("stages", nargs="*")
    ap.add_argument("--reuse", action="store_true", help="keep the disc's pictures of the last survey")
    ap.add_argument("--jobs", type=int, default=6, help="games at once (default 6)")
    ap.add_argument("--resolution", type=int, default=540)
    ap.add_argument("--build", default="build/release")
    ap.add_argument("--out", default="build/time_survey")
    args = ap.parse_args()
    args.nodes = 0
    problems = check()
    for p in problems:
        print(p)
    if args.stages == ["check"]:
        print("ok" if not problems else f"{len(problems)} problem(s)")
        sys.exit(1 if problems else 0)
    stages = args.stages or [s for s in VIEWS if other(s)]
    if unknown := [s for s in stages if s not in VIEWS or not other(s)]:
        ap.error(f"no other time: {', '.join(unknown)}")
    out = ROOT / args.out
    out.mkdir(parents=True, exist_ok=True)
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        runs = {(s, v): pool.submit(pictures, s, v, args, out) for s in stages for v in ("", other(s))}
    rows, failed = [], bool(problems)
    for stage in stages:
        variant = other(stage)
        disc, relit = runs[stage, ""].result(), runs[stage, variant].result()
        wrong, (was, now) = judge(stage, variant, disc, relit)
        failed |= bool(wrong)
        state = "; ".join(wrong) or "ok"
        print(f"{stage} by {variant}: brightness {was:.0f} -> {now:.0f}  {state}", flush=True)
        rows.append(f"<h2>{stage} by {variant}<span class='{'bad' if wrong else 'ok'}'>{html.escape(state)}</span>"
                    f"<small>{was:.0f} to {now:.0f}</small></h2><table>")
        for (a, x), (b, y) in zip(disc or [], relit or []):
            rows.append("<tr>" + "".join(f"<td><img src='{p.relative_to(out)}'><small>{v:.0f}</small></td>"
                                         for p, v in ((a, x), (b, y))) + "</tr>")
        rows.append("</table>")
    style = ("body{font:14px -apple-system,sans-serif;background:#1c1c1e;color:#eee;margin:24px}td{padding:4px;width:50%}"
             "img{display:block;width:100%}small{color:#aaa;font-weight:normal}h2 span{font-size:14px;margin:0 8px}"
             ".ok{color:#7c7}.bad{color:#f88}")
    page = out / "index.html"
    page.write_text(f"<!DOCTYPE html><html><head><meta charset='utf-8'><title>Day and night</title><style>{style}</style></head>"
                    "<body><h1>Day and night</h1><p>Left: as on the disc. Right: at the other time.</p>" + "".join(rows) + "</body></html>")
    print(f"sheet: {page}")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
