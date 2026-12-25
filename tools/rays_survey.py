#!/usr/bin/env python3
"""Before/after survey of ray tracing (ROADMAP GR1, docs/port/ray-tracing-plan.md): warps
into each stage headless, stops the game, goes round the places people walk, and draws
each view without what the rays add and with it. It writes a sheet of those where they
add most.

    tools/rays_survey.py                    what glass and metal mirror, in every stage
    tools/rays_survey.py 4_1 5_2            only those (disc folder names)
    tools/rays_survey.py 2_2 --of rays      all of ray tracing: the water too
    tools/rays_survey.py 4_1 --at=-80,-40,-4,8,9,10,11   from there, all six ways round
    tools/rays_survey.py --cost             what it costs, not how it looks
    tools/rays_survey.py 1_3 --sheets       the stage's textures, for shine.json

The sheets are build/rays_survey/index.html and textures_<stage>.html. The places are the
picture tour's own (game/world/WorldTour.h): the start, the loaders and some of the path
nodes, six ways round each. As the game is stopped, only what's compared can differ, and
there's no gunfire to light anything.

Measured where the two differ: the mean color of each. What shines should stay within 20
of 255 of its brightness (GUARD), or it doesn't fit the baked level any more. (Not a share
of it: at night most of it is nearly black, and any glint is half as much again.)

--cost times the GPU at the views that showed most in the last survey: each is held
without and then with it, one stage at a time, at --resolution (1440 unless given) with
--msaa, the game sped up to keep the GPU at its full clock. Leave the Mac alone meanwhile.
About 25 s a stage. `--of rays` times all of ray tracing (after a survey of either).

--sheets lists the textures the tour's views are made of, those that cover the most of
them first: each one's picture (build/textures, from tools/extract_textures.py), where it
is in a view, its key, and what content/levels/shine.json has it as. That's for finding
what else should shine; `--least` leaves out those that cover less of all the views.

It exits with 1 if a stage failed to run or is past the guard (the sheet says which); the
guard may be passed on purpose.
"""

import argparse
import collections
import concurrent.futures
import html
import json
import re
import shutil
import struct
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
from grade_survey import read_ppm, to_png  # noqa: E402
from water_survey import choose, compare, tour  # noqa: E402

SHINE_FILE = ROOT / "content/levels/shine.json"
TEXTURES = ROOT / "build/textures"
GUARD = 20  # of 255
STAGES = [f"{m}_{s}" for m, count in enumerate((4, 3, 3, 3, 4, 2), 1) for s in range(1, count + 1)]
WITHOUT = {"shine": "without", "rays": "ray tracing off"}
# The tour is only pictures: it needn't take as long as the game would.
FAST = {"FRONTLINE_RAYS": "1", "FRONTLINE_RETRACE_RATE": "240"}
STYLE = ("<!DOCTYPE html><html><head><meta charset='utf-8'><title>{title}</title><style>"
         "body{{font:14px -apple-system,sans-serif;background:#1c1c1e;color:#eee;margin:24px}}"
         "table{{border-collapse:collapse}}td{{padding:6px;vertical-align:top}}img{{display:block}}"
         "small{{color:#aaa;font-weight:normal}}h2 span{{font-size:14px;margin:0 8px}}.ok{{color:#7c7}}.bad{{color:#f88}}"
         "i{{display:inline-block;width:12px;height:12px;margin:0 5px;vertical-align:-1px;border:1px solid #555}}"
         ".pair td{{width:50%}}.pair img{{width:100%}}.tiles{{display:flex;flex-wrap:wrap;gap:14px}}"
         ".tile{{width:392px}}.tile div{{display:flex;gap:4px;height:194px}}.tile .t{{width:192px;height:192px;object-fit:contain;"
         "background:#000;image-rendering:pixelated;border:1px solid #444}}.shines .t{{border-color:#fd4}}"
         "code{{font-size:12px;user-select:all}}</style></head><body><h1>{title}</h1>")


def places_of(log):
    return dict(re.findall(r"tour: (\S+) is (\S+)", log))


def survey(stage, args, out):
    folder = out / stage
    log, done = tour(stage, folder, args, args.at or "stops", FRONTLINE_WORLD_TOUR_OF=args.of, **FAST)
    result = {"stage": stage, "problems": [] if done else ["the game ended before the tour did: see its log"], "views": []}
    if "rays from" in log or "error" in log.lower():
        result["problems"].append("the GPU failed: see its log")
    where = places_of(log)
    views = []
    for first in sorted(folder.glob("*_original.ppm")):
        stop, look = re.fullmatch(r"(.+)_(\d)_original\.ppm", first.name).groups()
        pair = [first, first.with_name(f"{stop}_{look}_realistic.ppm")]
        share, colors = compare(pair)
        views.append({"stop": stop, "look": look, "pair": pair, "share": share, "colors": colors})
    if args.at:
        kept = views
    else:
        places = {stop: [float(v) for v in at.split(",")[:3]] for stop, at in where.items()}
        kept = choose([v for v in views if v["share"] > 0], places, args.views)
        (folder / "views.json").write_text(json.dumps(
            [dict(at=where[v["stop"]], **{k: v[k] for k in ("stop", "look", "share")}) for v in kept]))
    result["note"] = f"it shows in {len(views)} views from {len({v['stop'] for v in views})} of {len(where)} places"
    for v in views:
        if v in kept:
            v["png"] = [to_png(p) for p in v["pair"]]
        for p in v["pair"]:
            p.unlink()
        del v["pair"]
    result["views"] = kept
    weight = sum(v["share"] for v in views)
    if weight > 0:
        result["mean"] = [sum(v["share"] * sum(v["colors"][k]) / 3 for v in views) / weight for k in range(2)]
        result["change"] = result["mean"][1] - result["mean"][0]
        if args.of == "shine" and abs(result["change"]) > GUARD:
            result["problems"].append(f"brightness {result['change']:+.0f}, past the guard")
    return result


def sheet(results, args, out):
    def color(c):
        text = ", ".join(f"{v:.0f}" for v in c)
        return f"<i style='background:rgb({text})'></i>{text}"

    rows = [STYLE.format(title="Ray tracing survey"),
            f"<p>Left: {WITHOUT[args.of]}. Right: with. The squares are the mean color of what changed.</p>"]
    for r in results:
        state = "; ".join(r["problems"]) or "ok"
        change = f" · brightness there {r['mean'][0]:.0f} to {r['mean'][1]:.0f} ({r['change']:+.0f})" if "mean" in r else ""
        rows.append(f"<h2>{r['stage']}<span class='{'bad' if r['problems'] else 'ok'}'>{html.escape(state)}</span>"
                    f"<small>{r['note']}{change}</small></h2><table class='pair'>")
        for v in r["views"]:
            what = f"{v['stop']}, look {v['look']} · {v['share']:.1%} changed · "
            rows.append("<tr>" + "".join(f"<td><img src='{png.relative_to(out)}'><small>{text}{color(c)}</small></td>"
                                         for png, c, text in zip(v["png"], v["colors"], (what, ""))) + "</tr>")
        rows.append("</table>")
    path = out / "index.html"
    path.write_text("".join(rows) + "</body></html>")
    return path


def cost(stages, args, out):
    """Times each stage's best views; a line for each."""
    print(f"GPU, milliseconds a frame at {args.resolution} lines, MSAA {args.msaa}: {WITHOUT[args.of]}, with")
    worst = most = 0.0
    failed = False
    for stage in stages:
        path = out / stage / "views.json"
        views = json.loads(path.read_text())[:args.views] if path.exists() else []
        if not views:
            print(f"{stage}: no views; survey it first" if not path.exists() else f"{stage}: nothing shows", flush=True)
            failed |= not path.exists()
            continue
        at = ";".join(f"{v['at']},{v['look']}" for v in views)
        log, done = tour(stage, out / stage / "cost", args, at, FRONTLINE_WORLD_TOUR_HOLD="700", FRONTLINE_PERF="1",
                         FRONTLINE_RAYS="1", FRONTLINE_RETRACE_RATE="300",  # (kept busy, or the GPU slows its clock)
                         FRONTLINE_MSAA=str(args.msaa), FRONTLINE_WORLD_TOUR_OF=args.of)
        for p in (out / stage / "cost").glob("*.ppm"):
            p.unlink()
        # The last whole second of each stretch.
        times = [re.findall(r"\[perf\] [\d.]+ fps .*? gpu ([\d.]+)", part)[1:]
                 for part in re.split(r"tour: at \S+ look \d with(?:out)? \w+\n", log)[1:]]
        for i, view in enumerate(views):
            pair = times[2 * i:2 * i + 2]
            if not done or len(pair) < 2 or not all(pair):
                print(f"{stage} {view['stop']}: not timed, see its log")
                failed = True
                continue
            old, new = (float(p[-2] if len(p) > 1 else p[0]) for p in pair)
            worst, most = max(worst, new - old), max(most, new)
            print(f"{stage} {view['stop']} look {view['look']} ({view['share']:.1%} of it): {old:.2f}, {new:.2f} "
                  f"({new - old:+.2f})", flush=True)
    print(f"the most: {worst:+.2f}, and {most:.2f} in all")
    return failed


def write_png(path, width, height, rgb):
    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))
    rows = b"".join(b"\0" + rgb[y * width * 3:(y + 1) * width * 3] for y in range(height))
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)) +
                     chunk(b"IDAT", zlib.compress(rows, 6)) + chunk(b"IEND", b""))


def crop(view, x, y, path, size=192):
    """The part of a view around a place in it, which is marked."""
    width, height, rgb = view
    left = min(max(int(x * width) - size // 2, 0), width - size)
    top = min(max(int(y * height) - size // 2, 0), height - size)
    out = bytearray(b"".join(rgb[((top + r) * width + left) * 3:((top + r) * width + left + size) * 3] for r in range(size)))
    at = int(x * width) - left, int(y * height) - top
    for d in range(-7, 8):
        for px, py in ((at[0] + d, at[1]), (at[0], at[1] + d)):
            if abs(d) > 2 and 0 <= px < size and 0 <= py < size:
                out[(py * size + px) * 3:(py * size + px) * 3 + 3] = b"\xff\x40\x40"
    write_png(path, size, size, bytes(out))


def textures(stage, args, out):
    """A sheet of the textures the stage's views are made of."""
    folder = out / stage / "textures"
    (folder / "game").mkdir(parents=True, exist_ok=True)
    log, done = tour(stage, folder, args, args.at or "stops", FRONTLINE_WORLD_TOUR_OF="shine",
                     FRONTLINE_SHINE_SEEN=str(folder / "game"), FRONTLINE_WORLD_TOUR_ALL="1", **FAST)
    seen, rays = collections.Counter(), 0
    best = {}  # by key: how much of a view it is at most, which, and where in it
    views, view = [], None
    for line in log.splitlines():  # (what a view has is said once, after the view it's in)
        if at := re.search(r"tour: at (\S+) look (\d)", line):
            view = at.groups()
        elif line.startswith("[seen] ") and view is not None:
            views.append((*view, *line[7:].partition(" ")[::2]))
            view = None
    for stop, look, total, line in views:
        rays += int(total)
        here = collections.Counter()
        place = {}
        for item in line.split():
            key, count, _, x, y = item.split(":")
            here[key] += int(count)
            place[key] = max(place.get(key, (0,)), (int(count), float(x), float(y)))
        seen.update(here)
        for key, count in here.items():
            if count > best.get(key, (0,))[0]:
                best[key] = (count, f"{stop}_{look}", *place[key][1:])
    shine = json.loads(SHINE_FILE.read_text())["textures"]
    known = {t["hash"]: t for t in json.loads((TEXTURES / "index.json").read_text())["textures"]}
    kept = [k for k, n in seen.most_common() if n >= args.least * rays]
    pictures = {}
    tiles = []
    for i, key in enumerate(kept, 1):
        _, view, x, y = best[key]
        path = folder / f"{view}_realistic.ppm"
        if view not in pictures and path.exists():
            pictures = {view: read_ppm(path)}  # (one at a time: they're big)
        where = ""
        if view in pictures:
            crop(pictures[view], x, y, folder / f"{key}.png")
            where = f"<img src='{stage}/textures/{key}.png' title='{view}'>"
        texture, entry = known.get(key), shine.get(key)
        picture = "<span class='t'>?</span>"
        if texture:  # (a copy, so that the sheet has all it shows)
            shutil.copyfile(TEXTURES / texture["png"], folder / f"{key}_t.png")
        elif (folder / "game" / f"{key}.ppm").exists():  # (one the dump doesn't know: as the game has it)
            write_png(folder / f"{key}_t.png", *read_ppm(folder / "game" / f"{key}.ppm"))
        if (folder / f"{key}_t.png").exists():
            picture = f"<img class='t' src='{stage}/textures/{key}_t.png'>"
        size = f"{texture['width']} x {texture['height']}" if texture else "not on the disc"
        what = f"<b>{html.escape(entry.get('what', ''))}: {entry['kind']}</b>" if entry else ""
        tiles.append(f"<div class='tile{' shines' if entry else ''}'><div>{picture}{where}</div>"
                     f"<b>{i}</b> <code>{key}</code> <small>{size} · {seen[key] / rays:.2%} · {view}</small> {what}</div>")
    for p in [*folder.glob("*.ppm"), *(folder / "game").glob("*.ppm")]:
        p.unlink()
    path = out / f"textures_{stage}.html"
    path.write_text(STYLE.format(title=f"Textures of {stage}") +
                    f"<p>{len(kept)} of {len(seen)}, from {len(views)} views, those that cover the most first. Right: where it is. "
                    "Yellow: it shines already.</p><div class='tiles'>" + "".join(tiles) + "</div></body></html>")
    return {"stage": stage, "path": path, "kept": len(kept), "seen": len(seen), "views": len(views),
            "shine": sum(1 for k in kept if k in shine), "problems": [] if done and views else ["the tour failed: see its log"]}


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("stages", nargs="*")
    ap.add_argument("--of", choices=("shine", "rays"), default="shine", help="what's compared (default shine)")
    ap.add_argument("--views", type=int, default=5, help="views of each stage in the sheet (default 5)")
    ap.add_argument("--nodes", type=int, default=24, help="path nodes to look from (default 24)")
    ap.add_argument("--at", help="<x>,<y>,<z>[,<four compartments>][;...]: from there instead, all six ways")
    ap.add_argument("--jobs", type=int, default=5, help="stages at once, a game each (default 5)")
    ap.add_argument("--resolution", type=int)
    ap.add_argument("--msaa", type=int, default=4, help="for --cost")
    ap.add_argument("--cost", action="store_true", help="time the views of the last survey")
    ap.add_argument("--sheets", action="store_true", help="the stages' textures")
    ap.add_argument("--least", type=float, default=0.0002, help="for --sheets: of all the views, at least this (default 0.0002)")
    ap.add_argument("--build", default="build/release")
    ap.add_argument("--out", default="build/rays_survey")
    args = ap.parse_args()
    args.resolution = args.resolution or (1440 if args.cost else 540 if args.sheets else 720)
    if args.at and len(args.stages) != 1:
        ap.error("--at is for one stage")
    unknown = [s for s in args.stages if s.partition(".")[0] not in STAGES]
    if unknown:
        ap.error(f"no such stage: {', '.join(unknown)}")
    if args.sheets and not (TEXTURES / "index.json").exists():
        ap.error("no build/textures: run tools/extract_textures.py first")
    stages = args.stages or STAGES
    out = ROOT / args.out
    out.mkdir(parents=True, exist_ok=True)
    if args.cost:
        sys.exit(1 if cost(stages, args, out) else 0)
    results = []
    with concurrent.futures.ProcessPoolExecutor(args.jobs) as pool:
        for r in pool.map(textures if args.sheets else survey, stages, [args] * len(stages), [out] * len(stages)):
            results.append(r)
            state = "; ".join(r["problems"]) or "ok"
            if args.sheets:
                print(f"{r['stage']}: {r['kept']} textures of {r['seen']} in {r['views']} views, {r['shine']} shine  {state}  "
                      f"{r['path']}", flush=True)
            else:
                change = f", brightness {r['mean'][0]:.0f} -> {r['mean'][1]:.0f} ({r['change']:+.0f})" if "mean" in r else ""
                print(f"{r['stage']}: {len(r['views'])} views{change}  {state}", flush=True)
    if not args.sheets:
        print(f"sheet: {sheet(results, args, out)}")
    sys.exit(1 if any(r["problems"] for r in results) else 0)


if __name__ == "__main__":
    main()
