#!/usr/bin/env python3
"""Before/after survey of Rewritten's color palette (ROADMAP GR7,
docs/port/color-palette-plan.md): warps into each stage headless with the
grade off and on, keeps a few frames of each, measures them, and writes a
contact sheet to look at.

    tools/grade_survey.py                  every stage (but folder 7's
                                           multiplayer arenas, which don't
                                           warp as single-player stages)
    tools/grade_survey.py 1_1 2_2          only those (disc folder names)
    tools/grade_survey.py --preview        no "on" runs: the "off" frames are
                                           graded here, from grade.json, to
                                           try values quickly
    tools/grade_survey.py --reuse          keep frames already dumped

The sheet is build/grade_survey/index.html. The game runs at 720p 4:3, in
Rewritten with its defaults, at FRONTLINE_RESOLUTION and the build in
--build (default build/ninja). Real "on" frames are the truth: --preview
grades the whole frame, the HUD too, which the game doesn't.

Measured over every 4th pixel each way: mean luma (Rec. 709), mean chroma
(largest channel less smallest) and the share of pixels with a channel at
254 or more (clipped).
"""

import argparse
import concurrent.futures
import html
import json
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import bpd as B  # noqa: E402

GRADE_FILE = ROOT / "content/levels/grade.json"
FIELDS = ("temperature", "tint", "exposure", "contrast", "saturation", "vibrance", "shadows", "highlights")
IDENTITY = {"temperature": 0.0, "tint": 0.0, "exposure": 1.0, "contrast": 1.0, "saturation": 1.0,
            "vibrance": 0.0, "shadows": [0.0, 0.0, 0.0], "highlights": [0.0, 0.0, 0.0]}
LUMA = (0.2126, 0.7152, 0.0722)
PIVOT = 0.30  # gx_grade.cpp kPivot


def read_ppm(path):
    data = Path(path).read_bytes()
    parts, i = [], 0
    while len(parts) < 4:  # P6, width, height, max
        while data[i:i + 1].isspace():
            i += 1
        j = i
        while not data[j:j + 1].isspace():
            j += 1
        parts.append(data[i:j])
        i = j
    return int(parts[1]), int(parts[2]), data[i + 1:]


def write_ppm(path, width, height, pixels):
    Path(path).write_bytes(b"P6\n%d %d\n255\n" % (width, height) + bytes(pixels))


def to_png(ppm):
    png = Path(ppm).with_suffix(".png")
    subprocess.run(["sips", "-s", "format", "png", str(ppm), "--out", str(png)], check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return png


def measure(ppm):
    width, height, px = read_ppm(ppm)
    n = luma = chroma = clipped = 0
    for y in range(0, height, 4):
        row = y * width * 3
        for x in range(0, width, 4):
            k = row + x * 3
            r, g, b = px[k], px[k + 1], px[k + 2]
            luma += LUMA[0] * r + LUMA[1] * g + LUMA[2] * b
            chroma += max(r, g, b) - min(r, g, b)
            clipped += 1 if max(r, g, b) >= 254 else 0
            n += 1
    return {"luma": luma / n / 255, "chroma": chroma / n / 255, "clipped": clipped / n}


def load_grades():
    root = json.loads(GRADE_FILE.read_text())
    fallback = dict(IDENTITY)
    fallback.update(root.get("default", {}))
    return fallback, root.get("stages", {})


def stage_grade(stage, fallback, stages):
    entry = stages.get(stage)
    if entry == "original":
        return None
    grade = dict(fallback)
    grade.update(entry or {})
    return grade


def uniforms(g):
    """gx_grade.cpp MakeGradeUniforms."""
    wb = [max(0.0, 1 + g["temperature"]), max(0.0, 1 + g["tint"]), max(0.0, 1 - g["temperature"])]
    luma = sum(w * l for w, l in zip(wb, LUMA))
    scale = g["exposure"] / luma if luma > 0 else g["exposure"]
    return [w * scale for w in wb]


def grade_pixels(width, height, px, g):
    """gx_shader.cpp grade_fragment, on 8-bit pixels."""
    gain = uniforms(g)
    contrast, sat, vib = g["contrast"], g["saturation"], g["vibrance"]
    sh, hi = g["shadows"], g["highlights"]
    out = bytearray(len(px))
    cache = {}
    for k in range(0, len(px), 3):
        key = bytes(px[k:k + 3])
        done = cache.get(key)
        if done is None:
            c = [(key[i] / 255 * gain[i] - PIVOT) * contrast + PIVOT for i in range(3)]
            l = sum(c[i] * LUMA[i] for i in range(3))
            chroma = min(1.0, max(0.0, max(c) - min(c)))
            s = sat * (1 + vib * (1 - chroma))
            t = min(1.0, max(0.0, l))
            c = [l + (c[i] - l) * s + sh[i] * (1 - t) * (1 - t) + hi[i] * t * t for i in range(3)]
            done = bytes(int(min(1.0, max(0.0, v)) * 255 + 0.5) for v in c)
            if len(cache) < 200000:
                cache[key] = done
        out[k:k + 3] = done
    return out


def run(stage, grade, folder, args):
    folder.mkdir(parents=True, exist_ok=True)
    if args.reuse and (folder / f"frame{max(args.seconds):03d}.ppm").exists():
        return
    env = dict(os.environ, FRONTLINE_MODE="rewritten", FRONTLINE_RESOLUTION=str(args.resolution),
               FRONTLINE_WARP=stage, FRONTLINE_GRADE=grade)
    headless = ROOT / args.build / "apps/headless/frontline_headless"
    with open(folder / "log.txt", "w") as log:
        subprocess.run([str(headless), str(B.DEFAULT_DISC), str(max(args.seconds) + 1), str(folder)],
                       env=env, stdout=log, stderr=subprocess.STDOUT, check=False, timeout=600)


def seconds(text):
    if not text.isdigit():  # (int() takes "2_1" as 21: a stage after --seconds)
        raise argparse.ArgumentTypeError(f"not a number of seconds: {text}")
    return int(text)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("stages", nargs="*")
    ap.add_argument("--preview", action="store_true", help="grade the off frames here instead of running on")
    ap.add_argument("--reuse", action="store_true", help="keep frames already dumped")
    ap.add_argument("--seconds", type=seconds, nargs="+", default=[50, 80], help="frames kept (seconds after boot)")
    ap.add_argument("--jobs", type=int, default=4)
    ap.add_argument("--resolution", type=int, default=720)
    ap.add_argument("--build", default="build/ninja")
    ap.add_argument("--out", default="build/grade_survey")
    args = ap.parse_args()
    stages = args.stages or [s for s in B.all_stages(B.DEFAULT_DISC) if not s.startswith("7_")]
    out = ROOT / args.out
    fallback, stage_entries = load_grades()

    jobs = [(s, "0", out / s / "off") for s in stages]
    if not args.preview:
        jobs += [(s, "1", out / s / "on") for s in stages]
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        for f in [pool.submit(run, s, g, d, args) for s, g, d in jobs]:
            f.result()

    rows = []
    for stage in stages:
        grade = stage_grade(stage, fallback, stage_entries)
        for second in args.seconds:
            off = out / stage / "off" / f"frame{second:03d}.ppm"
            if not off.exists():
                continue
            if args.preview:
                on = out / stage / "preview" / off.name
                on.parent.mkdir(parents=True, exist_ok=True)
                w, h, px = read_ppm(off)
                write_ppm(on, w, h, grade_pixels(w, h, px, grade) if grade else px)
            else:
                on = out / stage / "on" / off.name
            if not on.exists():
                continue
            rows.append((stage, second, grade is not None, to_png(off), to_png(on), measure(off), measure(on)))
            m0, m1 = rows[-1][5], rows[-1][6]
            print(f"{stage} {second:3d}s {'graded' if grade else 'original'}: luma {m0['luma']:.3f} -> "
                  f"{m1['luma']:.3f}, chroma {m0['chroma']:.3f} -> {m1['chroma']:.3f}, clipped "
                  f"{m0['clipped']:.1%} -> {m1['clipped']:.1%}")

    title = "Color palette survey" + (" (preview: graded offline, HUD included)" if args.preview else "")
    parts = [f"<!DOCTYPE html><html><head><meta charset='utf-8'><title>{title}</title><style>"
             "body{font:14px -apple-system,sans-serif;background:#1c1c1e;color:#eee;margin:24px}"
             "table{border-collapse:collapse}td{padding:6px;vertical-align:top}"
             "img{width:480px;display:block}small{color:#aaa}</style></head><body>"
             f"<h1>{html.escape(title)}</h1><p>Left: original. Right: Vivid "
             f"({html.escape(GRADE_FILE.name)}). Stats: mean luma, mean chroma, clipped pixels.</p><table>"]
    for stage, second, graded, off, on, m0, m1 in rows:
        def stats(m):
            return f"luma {m['luma']:.3f} · chroma {m['chroma']:.3f} · clipped {m['clipped']:.1%}"
        parts.append(
            f"<tr><td colspan=2><b>{stage}</b> at {second} s {'' if graded else '(original: D-Day or set so)'}"
            f"</td></tr><tr><td><img src='{off.relative_to(out)}'><small>{stats(m0)}</small></td>"
            f"<td><img src='{on.relative_to(out)}'><small>{stats(m1)}</small></td></tr>")
    parts.append("</table></body></html>")
    (out / "index.html").write_text("".join(parts))
    print(f"sheet: {out / 'index.html'}")


if __name__ == "__main__":
    main()
