#!/usr/bin/env python3
"""What's brighter than white with HDR (ROADMAP GR3, docs/port/hdr-plan.md), and that nothing
else is: runs the game headless and reads the real colors, which can't be judged on a screen
without HDR.

    tools/hdr_survey.py                       all of it, a minute and a half
    tools/hdr_survey.py --only stages         each stage from its start, stopped, with and
                                              without HDR in one run: nothing may differ
    tools/hdr_survey.py --only sky            the sun or moon of each stage that has one
    tools/hdr_survey.py --only blasts         each blast and fire, through its life
    tools/hdr_survey.py --only sky 3_2 5_1    only those stages (or blasts, by name)

The sheet is build/hdr_survey/index.html: each picture as a screen without HDR has it, and
beside it what's over white in false colors: blue just over it, green twice as bright, yellow
three times, red four and more; the rest in gray. "Times white" is light, before it's fitted
to a screen (platform/src/render/hdr.h).

It exits with 1 if
- a stage differs with HDR where nothing burns or shines: pixels off by more than 8 of 255 in
  a block of 2 x 2 (as tools/picture_diff.py), or anything over white;
- a clear sun, moon, flash or fire is brighter than its kind may be (MOST), or fire isn't
  over white at all;
- a blast puts more than a quarter of the picture over white.

A sun or moon that's hidden from the stage's start, by a roof or in a cave, is only noted.
"""

import argparse
import array
import concurrent.futures
import html
import json
import math
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import bpd as B  # noqa: E402
from effects_survey import BLASTS, STANDING  # noqa: E402
from grade_survey import to_png  # noqa: E402

STAGES = ["1_1", "1_2", "1_3", "1_4", "2_1", "2_2", "2_3", "3_1", "3_2", "3_3", "4_1", "4_2", "4_3",
          "5_1", "5_2", "5_3", "5_4", "6_1", "6_2"]
FIELD = "2_1"  # which starts in a field by day, where the blasts are set off
WHITE = 1.01  # times white: what rounding may come to
MOST = {"sun": 4.3, "moon": 1.6, "blast": 5.5, "fire": 2.0}
# (These have fire in them, by their looks in content/levels/effects.json.)
FIRE = ("flash", "fireball", "flame")
WIDTH, HEIGHT = 640, 360
LONGEST = 60  # seconds a run may take to get to what's looked at
D_DAY = "7:START,9:A,11:START,13:A"  # 6_1 waits for a button before it starts


def light(coded):
    return coded / 12.92 if coded <= 0.04045 else ((coded + 0.055) / 1.055) ** 2.4


class Picture:
    """A .pfm: what the display showed, 1 for white."""

    def __init__(self, path):
        with open(path, "rb") as f:
            f.readline()
            self.width, self.height = map(int, f.readline().split())
            f.readline()
            self.values = array.array("f")
            self.values.frombytes(f.read())
        if len(self.values) != self.width * self.height * 3:
            raise ValueError(f"{path}: cut short")  # (the game ended as it was written)
        self.peak, self.share = light(max(self.values)), 0.0
        if self.peak > WHITE:  # (most have nothing over it, and there are hundreds)
            self.share = sum(m > 1.004 for m in self.most()) / (self.width * self.height)

    def most(self):
        """Each pixel's brightest channel."""
        v = self.values
        return [max(rgb) for rgb in zip(v[0::3], v[1::3], v[2::3])]

    def false_colors(self, path):
        stops = ((26, 51, 255), (0, 230, 51), (255, 230, 0), (255, 26, 0))
        out, most = bytearray(), self.most()
        for y in range(self.height - 1, -1, -1):  # (a .pfm goes from the bottom up)
            for x in range(y * self.width, (y + 1) * self.width):
                m = most[x]
                if m <= 1.004:
                    out += bytes((int(max(m, 0) * 120),)) * 3
                    continue
                far = min(light(m) - 1, 2.999)
                a, b, t = stops[int(far)], stops[int(far) + 1], far % 1
                out += bytes(int(p + (q - p) * t) for p, q in zip(a, b))
        path.write_bytes(b"P6\n%d %d\n255\n" % (self.width, self.height) + bytes(out))


def run(stage, folder, args, ready, linger, **more):
    """A run of the game that keeps what the display shows, until `linger` seconds after its log is
    `ready` (however slowly it loads). What's wrong, or "", and the log."""
    shutil.rmtree(folder, ignore_errors=True)
    folder.mkdir(parents=True)
    env = dict(os.environ, FRONTLINE_WARP=f"{stage}:hard", FRONTLINE_RESOLUTION="720", FRONTLINE_WIDESCREEN="16:9",
               FRONTLINE_MSAA="4", FRONTLINE_RAYS="1", FRONTLINE_HDR="1", FRONTLINE_HDR_HEADROOM="100",
               FRONTLINE_DISPLAY_RATE="30", FRONTLINE_OFFSCREEN_SIZE=f"{WIDTH}x{HEIGHT}",
               FRONTLINE_DISPLAY_DUMP=str(folder))
    env.update(more)
    if stage == "6_1":
        env.setdefault("FRONTLINE_INPUT", D_DAY)
    build = ROOT / args.build
    env["FRONTLINE_GAME_IMAGE"] = str(build / "game/FrontlineGame.so")
    path = folder / "log.txt"
    problem = ""
    with open(path, "w") as log:
        game = subprocess.Popen([str(build / "apps/headless/frontline_headless"), str(B.DEFAULT_DISC), str(LONGEST + 60)],
                                env=env, stdout=log, stderr=subprocess.STDOUT)
        end = time.time() + LONGEST
        try:
            while game.poll() is None and not ready(path.read_text(errors="replace")):
                if time.time() > end:
                    problem = f"not ready after {LONGEST} s"
                    break
                time.sleep(0.2)
            if game.poll() is None and not problem:
                time.sleep(linger)
            if game.poll() is not None:
                problem = f"the game ended by itself, with {game.returncode}"
        finally:
            if game.poll() is None:
                game.terminate()
                game.wait()
    return problem, path.read_text(errors="replace")


def clear(folder, keep=()):
    for path in list(folder.glob("*.ppm")) + list(folder.glob("*.pfm")):
        if path not in keep:
            path.unlink()


def clusters(a, b):
    """The pixels of two .ppm that are off by more than 8 in a block of 2 x 2, and the most any is off by."""
    p, q = (path.read_bytes()[-WIDTH * HEIGHT * 3:] for path in (a, b))
    if p == q:
        return 0, 0
    apart = [abs(x - y) for x, y in zip(p, q)]
    off = [max(rgb) > 8 for rgb in zip(apart[0::3], apart[1::3], apart[2::3])]
    count = 0
    for i, one in enumerate(off):
        if one and i % WIDTH + 1 < WIDTH and i + WIDTH < len(off) and off[i + 1] and off[i + WIDTH] and off[i + WIDTH + 1]:
            count += 1
    return count, max(apart)


def turns(log, after):
    """The pictures of a run by turns with and without HDR, once frame `after` is past: [(with, name)], one from
    the middle of each turn."""
    out, now = [], None
    for line in log.splitlines():
        if m := re.match(r"\[hdr\] frame (\d+): (with|without)$", line):
            if now and now[0] and len(now[2]) > 2:
                out.append((now[1], now[2][len(now[2]) // 2]))
            now = (int(m[1]) > after, m[2] == "with", [])
        elif now and (m := re.match(r"\[dump\] (display\d+)\.ppm$", line)):
            now[2].append(m[1])
    return out


def look_at_stage(job):
    """One stopped moment, with and without HDR by turns."""
    stage, args = job
    folder = args.folder / "stages" / stage
    freeze = 16 if stage == "6_1" else 3
    shots = []

    def settled(text):
        """Whether every second one of the last four is the same. (Subtitles go on fading, though the game's stopped.)"""
        found = turns(text, freeze * 60)
        if len(found) < 4 or found[-4:] == shots:
            return False
        shots[:] = found[-4:]
        return same(shots)

    def same(four):
        path = [folder / f"{name}.ppm" for _, name in four]
        return path[0].read_bytes() == path[2].read_bytes() and path[1].read_bytes() == path[3].read_bytes()

    problem, _ = run(stage, folder, args, settled, 0, FRONTLINE_HDR="alternate",
                       FRONTLINE_PERF="1", FRONTLINE_FREEZE_AT=str(freeze), FRONTLINE_DISPLAY_DUMP_RATE="5", FRONTLINE_EFFECTS_TRACE="1")
    result = {"name": stage, "problem": problem, "note": "", "pictures": []}
    if problem:
        clear(folder)
        return result
    shots = [(hdr, folder / f"{name}.ppm") for hdr, name in shots]
    count, most = clusters(shots[2][1], shots[3][1])
    peak = max(Picture(path.with_suffix(".pfm")).peak for _, path in shots[2:])
    result["note"] = f"at most {most} of 255 apart"
    if count:
        result["problem"] = f"{count} pixels differ in clusters"
    elif peak > WHITE:
        result["problem"] = f"{peak:.2f} times white, where nothing should be over it"
    if result["problem"]:
        result["pictures"] = [shown(path, "with HDR" if hdr else "without") for hdr, path in shots[2:]]
    clear(folder)
    return result


def shown(ppm, caption, picture=None):
    """The .png of a picture, and of its false colors, for the sheet."""
    pngs = [to_png(ppm)]
    if picture is not None:
        out = ppm.with_name(ppm.stem + "_over.ppm")
        picture.false_colors(out)
        pngs.append(to_png(out))
    return pngs, caption


def skies():
    """What each stage's sky shines with: the way from its start to it, for FRONTLINE_LOOK_FROM."""
    root = json.loads((ROOT / "content/levels/sky.json").read_text())
    out = {}
    for stage, sky in root["stages"].items():
        if stage not in STAGES or not isinstance(sky, dict) or not sky.get("disk"):
            continue
        way = sky["sun"]
        start = next(r for r in B.load(B.DEFAULT_DISC, stage).records if r["kind"] == "PlayerStart")
        x, y, z = start["position"]
        up = math.degrees(math.asin(way[2] / math.sqrt(sum(c * c for c in way))))
        out[stage] = ("moon" if sky.get("moon") else "sun", sky.get("over", 0),
                      f"{x:.2f},{y:.2f},{z + 1.5:.2f},{math.degrees(math.atan2(way[1], way[0])):.1f},0,{up:.1f}")
    return out


def look_at_sky(job):
    stage, (what, over, place), args = job
    folder = args.folder / "sky" / stage
    drawn = f"frontline: sky {stage}: "
    problem, _ = run(stage, folder, args, lambda text: any(line.startswith(drawn) and "a side" in line for line in text.splitlines())
                     and text.count(" fps |") > 8, 2.5, FRONTLINE_LOOK_FROM=place, FRONTLINE_PERF="1")
    shots = [p for p in sorted(folder.glob("*.ppm")) if p.with_suffix(".pfm").exists()][-3:-1]
    result = {"name": f"{stage}, the {what}", "problem": problem or ("" if shots else "no pictures"), "note": "", "pictures": []}
    if result["problem"]:
        return result
    picture = Picture(shots[-1].with_suffix(".pfm"))
    # What's in the middle of the picture, where it is.
    most = picture.most()
    middle = [most[y * WIDTH + x] for y in range(HEIGHT // 2 - 20, HEIGHT // 2 + 20)
              for x in range(WIDTH // 2 - 20, WIDTH // 2 + 20)]
    peak = light(max(middle))
    result["note"] = f"{peak:.2f} times white, {picture.share:.2%} of the picture over it"
    if peak > (over * 1.25 if over else MOST[what]):
        result["problem"] = f"{peak:.2f} times white is more than a {what} should be"
    elif peak <= WHITE:
        result["note"] += ": hidden from the start, or by a cloud"
    result["pictures"].append(shown(shots[-1], result["note"], picture))
    clear(folder)
    return result


def kinds():
    """Each effect's kind of look, following those that are the same as another's."""
    looks = json.loads((ROOT / "content/levels/effects.json").read_text())["effects"]

    def of(name):
        look = looks.get(name)
        while isinstance(look, str):
            look = looks.get(look)
        return look or {}
    return of


def look_at_blast(job):
    name, (parts, ahead, up), args = job
    folder = args.folder / "blasts" / name.replace(" ", "_")
    standing = name in STANDING
    # (Blasts in slow motion, with every frame kept: some flashes last two.)
    more = {"FRONTLINE_DISPLAY_DUMP_RATE": "3"} if standing else {"FRONTLINE_DISPLAY_DUMP_RATE": "30", "FRONTLINE_RETRACE_RATE": "30"}
    problem, _ = run(FIELD, folder, args, lambda text: "[effect] " in text, 6 if standing else 2,
                     FRONTLINE_EFFECT_AT=f"{parts},0,{ahead},{up},{4 if standing else 1.5}", FRONTLINE_DISPLAY_DUMP_FROM="4", **more)
    result = {"name": name, "problem": problem, "note": "", "pictures": []}
    if problem:
        clear(folder)
        return result
    of = kinds()
    looks = [of(part) for part in parts.split("+")]
    burns = [look for look in looks if (look.get("look") in FIRE and look.get("size", 1) > 0) or look.get("flash")]
    pictures = []
    for path in sorted(folder.glob("*.pfm")):
        try:
            pictures.append((path, Picture(path)))
        except ValueError:
            pass
    peak = max((p.peak for _, p in pictures), default=0)
    share = max((p.share for _, p in pictures), default=0)
    bright = sum(p.peak > WHITE for _, p in pictures)
    result["note"] = f"{peak:.2f} times white at most, {share:.2%} of the picture over it"
    most = MOST["fire" if burns and all(look.get("look") == "flame" for look in burns) else "blast"] if burns else WHITE
    if any(look.get("over") for look in burns):
        most = max(most, 1.4 * max(look.get("over", 0) for look in burns))
    if not pictures:
        result["problem"] = "no pictures"
    elif peak > most:
        result["problem"] = f"{peak:.2f} times white is more than it should be" if burns else f"{peak:.2f} times white, though none of it burns"
    elif burns and not bright:
        result["problem"] = "it burns, but isn't over white"
    elif share > 0.25:
        result["problem"] = f"{share:.0%} of the picture is over white"
    # The brightest, and what's left of it.
    if bright:
        best = max(range(len(pictures)), key=lambda i: pictures[i][1].peak)
        for i in dict.fromkeys(min(best + k, len(pictures) - 1) for k in ((0,) if standing else (0, 2, 5, 9))):
            path, p = pictures[i]
            result["pictures"].append(shown(path.with_suffix(".ppm"), f"{p.peak:.2f} times white, {p.share:.2%}", p))
    clear(folder)
    return result


def sheet(parts, out):
    body = []
    for title, results in parts:
        body.append(f"<h2>{title}</h2>")
        for r in results:
            body.append(f"<h3>{html.escape(r['name'])}<span class='{'bad' if r['problem'] else 'ok'}'>"
                        f"{html.escape(r['problem'] or 'ok')}</span><small>{html.escape(r['note'])}</small></h3><div class='row'>")
            for pngs, caption in r["pictures"]:
                images = "".join(f"<img src='{png.relative_to(out)}'>" for png in pngs)
                body.append(f"<figure>{images}<figcaption>{html.escape(caption)}</figcaption></figure>")
            body.append("</div>")
    (out / "index.html").write_text(
        "<!DOCTYPE html><html><head><meta charset='utf-8'><title>HDR survey</title><style>"
        "body{font:14px -apple-system,sans-serif;background:#1c1c1e;color:#eee;margin:24px}.row{display:flex;overflow-x:auto;gap:10px}"
        "figure{margin:0;flex:0 0 440px}img{width:100%;display:block}small,figcaption{color:#aaa;font-weight:normal;font-size:12px}"
        "h3{margin:14px 0 6px}h3 span{font-size:13px;margin:0 8px}.ok{color:#7c7}.bad{color:#f88}</style></head><body><h1>HDR survey</h1>"
        "<p>Above, as a screen without HDR has it. Below, what's over white: blue just over it, green twice as bright, "
        "yellow three times, red four and more.</p>" + "".join(body) + "</body></html>")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("names", nargs="*", help="stages, or blasts (all of them unless given)")
    ap.add_argument("--only", choices=("stages", "sky", "blasts"))
    ap.add_argument("--jobs", type=int, default=8, help="games at once (default 8)")
    ap.add_argument("--build", default="build/release")
    ap.add_argument("--out", default="build/hdr_survey")
    args = ap.parse_args()
    args.folder = ROOT / args.out
    args.folder.mkdir(parents=True, exist_ok=True)
    asked = set(args.names)
    shine = {k: v for k, v in skies().items() if not asked or k in asked} if args.only in (None, "sky") else {}
    stages = [s for s in STAGES if not asked or s in asked] if args.only in (None, "stages") else []
    blasts = {k: v for k, v in BLASTS.items() if not asked or k in asked} if args.only in (None, "blasts") else {}
    unknown = asked - set(STAGES) - set(BLASTS)
    if unknown or not (shine or stages or blasts):
        ap.error(f"nothing to look at: {', '.join(sorted(unknown or asked))}")
    parts = []
    with concurrent.futures.ProcessPoolExecutor(args.jobs) as pool:
        at_stages = [pool.submit(look_at_stage, (s, args)) for s in stages]
        at_blasts = [pool.submit(look_at_blast, (name, blast, args)) for name, blast in blasts.items()]
        at_skies = [pool.submit(look_at_sky, (s, sky, args)) for s, sky in shine.items()]
        for title, futures in (("Stages, with and without HDR", at_stages), ("The sun and the moon", at_skies),
                               ("Blasts and fires", at_blasts)):
            if futures:
                parts.append((title, [f.result() for f in futures]))
    failed = 0
    for title, results in parts:
        print(title)
        for r in results:
            failed += bool(r["problem"])
            print(f"  {r['name']}: {'FAILED: ' + r['problem'] + '; ' if r['problem'] else ''}{r['note']}")
    sheet(parts, args.folder)
    print(f"{'all passed' if not failed else f'{failed} failed'}; sheet: {args.folder / 'index.html'}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
