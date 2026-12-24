#!/usr/bin/env python3
"""Before/after survey of the explosions and fires the GPU draws (ROADMAP GR11,
docs/port/effects-plan.md): warps into a stage headless, stops the game, and sets
each blast off before the camera, going through its life with our looks and with the
disc's pictures.

    tools/effects_survey.py                    every blast, and every effect by itself
    tools/effects_survey.py sand Fireball      only those: a blast's name, or an effect's
    tools/effects_survey.py --stage 3_1        somewhere else (at night)
    tools/effects_survey.py --cost [blasts]    what they cost, not how they look

The sheet is build/effects_survey/index.html. Both are drawn at the very same moment
with the same random numbers (game/world/EffectsTour.h), and so is the place without
the blast, so whatever differs is the blast.

Hides: how much of the detail behind it is gone over its life, against the disc's. It
should be within a fifth (GUARD), so that fights aren't easier or harder to see in;
those that aren't on purpose are in APPROVED. For something that hides next to nothing
the share means little, and it isn't checked. Nor is it anywhere but in the field it was
tuned in (STAGE): at night the disc's smoke glows, which is measured as if it were detail.

--cost holds each at its thickest, --distance as near, and times the GPU with ours and
the disc's, one at a time, at --resolution (1440 unless given) with --msaa, the game sped
up to keep the GPU at its full clock. Leave the Mac alone meanwhile. About 7 s a blast.

It exits with 1 if content/levels/effects.json names an effect, or a picture, that isn't
on the disc, if an effect that has a look draws nothing, or if a blast is past the guard.
"""

import argparse
import concurrent.futures
import html
import json
import os
import re
import struct
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import bpd as B  # noqa: E402
from extract_textures import content_hash  # noqa: E402
from grade_survey import to_png  # noqa: E402

EFFECTS_FILE = ROOT / "content/levels/effects.json"
STAGE = "2_1"  # which starts in a field by day
GUARD = 0.2
LEAST = 0.004  # of the picture's detail gone, on average: less isn't checked
FREEZE = 12  # seconds: when to stop the game
AGES = (3, 8, 16, 30, 60, 100, 150)  # frames, for the blasts
AGES_STANDING = (60, 150, 300, 450, 600)  # what goes on and on, once it has got going
AGES_ALONE = (2, 6, 14, 30, 70)  # and for each effect by itself

# As the scripts set them off: the parts, how far off, how high.
BLASTS = {
    "grenade": ("GrenadeExplosion+GrenadeBlast+GrenadeSmoke+GrenadeShrap", 7, 0),
    "small fire": ("ExpSmFire_Fire1+ExpSmFire_Smoke1+ExpSmFire_Shrap1", 7, 0),
    "medium fire": ("ExpMdFire_Fire1+ExpMdFire_Fire2+ExpMdFire_Smoke1+ExpMdFire_Smoke2+ExpMdFire_Shrap1", 12, 0),
    "large fire": ("ExpLgFire_Fire1+ExpLgFire_Fire2+ExpLgFire_Smoke1+ExpLgFire_Smoke2+ExpLgFire_Shrap1", 16, 0),
    "fireball": ("Fireball", 9, 1),
    "small dirt": ("ExpSmDirt_Fire1+ExpSmDirt_Smoke1+ExpSmDirt_Shrap1", 8, 0),
    "medium dirt": ("ExpMdDirt_Fire1+ExpMdDirt_Smoke1+ExpMdDirt_Smoke2+ExpMdDirt_Shrap1+ExpMdDirt_Shrap2", 10, 0),
    "large dirt": ("ExpLgDirt_Fire1+ExpLgDirt_Smoke1+ExpLgDirt_Smoke2+ExpLgDirt_Shrap1+ExpLgDirt_Shrap2", 14, 0),
    "sand": ("ExpMdSand_breakup+ExpMdSand_breakup2+ExpMdSand_cluster+ExpMdSand_pieces", 14, 0),
    "water": ("expMdWater_surge1+expMdWater_surge2+expMdWater_mist1+expMdWater_mist2+expMdWater_breakup+expMdWater_surface", 14, 0),
    "small water": ("Exp_SmWater_Breakup+Exp_SmWater_Surge2+Exp_SmWater_Mist2+Exp_SmWater_Drop2", 10, 0),
    "mine": ("Exp_MineFireB+Exp_MineFireC+Exp_MineSmoke+Exp_MineGrassBrkup+Exp_MineGrassBrkup2+Exp_MineGrassPieces+Exp_MineGrassFine", 12, 0),
    "bangalore": ("Exp_BangerFireB+Exp_BangerFireC+Exp_BangerFireD+Exp_BangerFireE+Exp_BangerFireF+Exp_BangerSmokeG", 14, 0),
    "bunker": ("Exp_BunkerFireE+Exp_BunkerFireF+Exp_BunkerSmokeS", 20, 0),
    "flak": ("Exp_FlakFire_1+Exp_FlakSmoke_1", 16, 5),
    "concrete": ("Exp_lrg_cncrt_blast+Exp_lrg_cncrt_smoke+Exp_lrg_cncrt_shrap", 14, 0),
    "strafing": ("StukaStrafe_Cluster+StukaStrafe_Breakup+StukaStrafe_Fine", 6, 0),
    "strafed water": ("StukaStrafe_Water2_Surge2+StukaStrafe_Water2_Mist1+StukaStrafe_Water2_Mist2", 6, 0),
    "U-boat": ("uboat_water_blast_1_3", 12, 0),
    "sandbag": ("M3_2_sandbag_exp", 9, 0),
    "tank hit": ("tankhit_part_1+tankhit_part_2+tank_smoke", 10, 1),
    "tank fire": ("tank_fire+tank_smoke", 8, 1),
    "burning car": ("CarBurningFire01+CarBurningSmoke01", 7, 0.5),
    "burning vehicle": ("Vehicle_Fire+Vehicle_Smoke", 6, 0.5),
    "burning U-boat": ("uboat_burning_fire_1_3+uboat_burning_smoke_1_3", 9, 0),
    "fire on water": ("water_fire_1_3", 7, 0),
    "refinery": ("refinery_fire_1_3+refinery_smoke_1_3", 14, 0),
    "crashed plane": ("plane_crash_smoke", 14, 1),
}
# Those standing in a level, which are set off only where they are: 2_1's.
PLACED = {"2_1": {"campfire": ("placed:Particle01+placed:Particle03", 7, 0.2),
                  "burning hay": ("placed:hay_fire+placed:hay_fire_smoke", 9, 0.5)}}
ALONE = "alone "  # before the name of an effect by itself: a blast can have the same
STANDING = {"tank fire", "burning car", "burning vehicle", "burning U-boat", "fire on water", "refinery", "campfire", "burning hay"}
# Past the guard on purpose, and why.
APPROVED = {}


def level(stage):
    """A stage's effects by name, and the pictures of those standing in it."""
    b = B.load(B.DEFAULT_DISC, stage)
    at, count = b.header["tweakers1"]
    names = {B.cstr_at(b.d, struct.unpack_from("<I", b.d, at + 8 * i)[0]) for i in range(count)}
    shapes = {struct.unpack_from("<I", b.d, r["offset"] + 0xEC)[0] for r in b.records if r["type"] == 9}
    return names, {content_hash(b.d[s:s + 0x10000]) for s in shapes if s}


def tour(entries, args, folder, ages, **more):
    """Goes through [(label, parts, ahead, up)]. The log, and whether it got to the end."""
    folder.mkdir(parents=True, exist_ok=True)
    listed = ";".join(f"{label}={parts},{ahead},{up}" for label, parts, ahead, up in entries)
    env = dict(os.environ, FRONTLINE_WARP=f"{args.stage}:hard", FRONTLINE_RESOLUTION=str(args.resolution),
               FRONTLINE_WIDESCREEN="16:9", FRONTLINE_FOV="70", FRONTLINE_NO_AUDIO="1", FRONTLINE_EFFECTS="realistic",
               FRONTLINE_MSAA=str(args.msaa), FRONTLINE_RETRACE_RATE="300", FRONTLINE_FREEZE_AT=str(FREEZE),
               FRONTLINE_EFFECTS_TOUR=str(folder), FRONTLINE_EFFECTS_TOUR_LIST=listed,
               FRONTLINE_EFFECTS_TOUR_AGES=",".join(map(str, ages)), **more)
    if args.look_from:
        env["FRONTLINE_LOOK_FROM"] = args.look_from
    path = folder / f"log_{re.sub(r'[^A-Za-z0-9]+', '_', entries[0][0])}.txt"
    command = [str(ROOT / args.build / "apps/headless/frontline_headless"), str(B.DEFAULT_DISC), str(FREEZE + 240)]
    with open(path, "w") as log:
        game = subprocess.Popen(command, env=env, stdout=log, stderr=subprocess.STDOUT)
        try:
            while game.poll() is None and "frontline: effects: done" not in path.read_text(errors="replace"):
                time.sleep(0.25)
        finally:
            if game.poll() is None:
                game.terminate()
                game.wait()
    text = path.read_text(errors="replace")
    return text, "frontline: effects: done" in text


def survey(job):
    entries, args, folder, ages = job
    log, done = tour(entries, args, folder, ages)
    rows = {}
    number = r"(-?[\d.]+(?:e-?\d+)?)"
    for label, age, *values in re.findall(
            rf"frontline: effects: (.+?) (\d+): ours {number} {number} {number}, the disc's {number} {number} {number}", log):
        rows.setdefault(label, []).append((int(age), *map(float, values)))
    return rows, done, [line for line in log.splitlines() if "none, or no room" in line]


def over(rows, column):
    """The mean over its life, by the time between the moments."""
    points = [(r[0], r[column]) for r in rows]
    if points[0][0] < AGES_STANDING[0]:
        points.insert(0, (0, 0.0))
    area = sum((b[0] - a[0]) * (a[1] + b[1]) / 2 for a, b in zip(points, points[1:]))
    return area / (points[-1][0] - points[0][0])


def split(entries, jobs):
    return [part for part in (entries[i::jobs] for i in range(jobs)) if part]


def cost(blasts, args, out):
    print(f"GPU, milliseconds a frame at {args.resolution} lines, MSAA {args.msaa}, {args.distance:g} m off: none, the disc's, ours")
    entries = [(label, parts, args.distance, up) for label, (parts, _, up) in blasts.items()]
    log, done = tour(entries, args, out / "cost", (20,), FRONTLINE_EFFECTS_TOUR_HOLD="700", FRONTLINE_PERF="1")
    times = {}
    for part in re.split(r"(?=frontline: effects: .+ \d+, (?:ours|the disc's|neither)\n)", log)[1:]:
        label, which = re.match(r"frontline: effects: (.+) \d+, (ours|the disc's|neither)\n", part).groups()
        found = re.findall(r"\[perf\] [\d.]+ fps .*? gpu ([\d.]+)", part)[1:]  # (its first second has the last one's in it)
        if found:
            times[label, which] = sum(map(float, found)) / len(found)
    worst = 0.0
    for label in blasts:
        t = [times.get((label, which)) for which in ("neither", "the disc's", "ours")]
        if None in t:
            print(f"{label}: not timed, see its log")
            continue
        worst = max(worst, t[2] - t[1])
        print(f"{label}: {t[0]:.2f}, {t[1]:.2f}, {t[2]:.2f} ({t[2] - t[1]:+.2f})")
    print(f"the most over the disc's: {worst:+.2f}{'' if done else '; it did not get to the end'}")


def sheet(results, alone, problems, out):
    rows = []
    for r in results:
        rows.append(f"<h2>{r['label']}<span class='{'bad' if r['problem'] else 'ok'}'>{html.escape(r['problem'] or r['note'] or 'ok')}</span>"
                    f"<small>hides {r['ours']:.1%} of what's there over its life, the disc's {r['disc']:.1%}</small></h2>"
                    "<div class='row'>" + "".join(
                        f"<figure><img src='{png.relative_to(out)}'><figcaption>{age / 60:.2f} s · hides {ours:.1%}, {disc:.1%}</figcaption></figure>"
                        for png, age, ours, disc in r["pictures"]) + "</div>")
    lines = "".join(f"<tr><td>{name}<td>{look}<td>{ours:.2%}<td>{disc:.2%}<td class='{'bad' if note else 'ok'}'>{note or 'ok'}"
                    for name, look, ours, disc, note in alone)
    (out / "index.html").write_text(
        "<!DOCTYPE html><html><head><meta charset='utf-8'><title>Effects survey</title><style>"
        "body{font:14px -apple-system,sans-serif;background:#1c1c1e;color:#eee;margin:24px}"
        ".row{display:flex;overflow-x:auto;gap:10px}figure{margin:0;flex:0 0 820px}img{width:100%;display:block}"
        "small,figcaption{color:#aaa;font-weight:normal;font-size:12px}h2 span{font-size:14px;margin:0 8px}.ok{color:#7c7}.bad{color:#f88}"
        "td{padding:2px 14px 2px 0}</style></head><body><h1>Effects survey</h1>"
        "<p>In each picture ours is on the left, the disc's on the right, at the same moment.</p>"
        + "".join(f"<p class='bad'>{html.escape(p)}</p>" for p in problems) + "".join(rows) +
        (f"<h2>One by one</h2><table><tr><th>effect<th>look<th>most of the picture ours is in<th>the disc's<th></tr>{lines}</table>" if lines else "") +
        "</body></html>")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("names", nargs="*", help="blasts, or effects as the disc names them (all of them unless given)")
    ap.add_argument("--stage", default=STAGE, help=f"where (default {STAGE}, which starts in a field by day)")
    ap.add_argument("--look-from", help="<x>,<y>,<z>,<degrees>: from there, not where the stage starts")
    ap.add_argument("--jobs", type=int, default=4, help="games at once (default 4)")
    ap.add_argument("--resolution", type=int)
    ap.add_argument("--msaa", type=int, default=4)
    ap.add_argument("--distance", type=float, default=7, help="meters, for --cost (default 7)")
    ap.add_argument("--cost", action="store_true", help="time them")
    ap.add_argument("--build", default="build/release")
    ap.add_argument("--out", default="build/effects_survey")
    args = ap.parse_args()
    args.resolution = args.resolution or (1440 if args.cost else 720)
    out = ROOT / args.out
    out.mkdir(parents=True, exist_ok=True)

    listed = json.loads(EFFECTS_FILE.read_text())["effects"]
    looks = {name: listed[look] if isinstance(look, str) else look for name, look in listed.items()}
    names, _ = level(args.stage)
    problems = [f"effects.json: the disc has no effect called {n}" for n in listed if not n.startswith("picture ") and n not in names]
    blasts = dict(BLASTS, **PLACED.get(args.stage, {}))
    for name in args.names:
        if name not in blasts and name not in names:
            ap.error(f"{name} is neither a blast ({', '.join(blasts)}) nor one of the disc's effects")
    if args.names:
        blasts = {n: blasts.get(n, (n, 8, 0)) for n in args.names}
    if args.cost:
        cost(blasts, args, out)
        return

    if not args.names:
        pictures = set().union(*(level(stage)[1] for stage in B.all_stages(B.DEFAULT_DISC)))
        problems += [f"effects.json: nothing in any level shows {n}" for n in listed
                     if n.startswith("picture ") and n.removeprefix("picture ") not in pictures]
    for old in out.glob("*.p[np][gm]"):
        old.unlink()
    single = [] if args.names else [n for n, look in looks.items() if n in names and look.get("size", 1) > 0]
    jobs = []
    for ages, standing in ((AGES, False), (AGES_STANDING, True)):
        entries = [("*" + label.replace(" ", "_"), *where) for label, where in blasts.items() if (label in STANDING) == standing]
        jobs += [(part, args, out, ages) for part in split(entries, 1 if standing else max(args.jobs - 1 - bool(single), 1))]
    if single:
        jobs.append(([(ALONE + name, name, 6, 0) for name in single], args, out / "alone", AGES_ALONE))
    rows = {}
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        for found, done, missing in pool.map(survey, jobs):
            rows.update(found)
            problems += [m.removeprefix("frontline: ") for m in missing] + ([] if done else ["a game ended before its effects did: see its log"])

    results = []
    for label in blasts:
        found = rows.get(label.replace(" ", "_"))
        if not found:
            problems.append(f"{label}: nothing came of it")
            continue
        ours, disc = over(found, 1), over(found, 4)
        change = ours / disc - 1 if disc > 0 else 0.0
        far = args.stage == STAGE and not args.look_from and max(ours, disc) >= LEAST and abs(change) > GUARD
        why = APPROVED.get(label) if far else None
        results.append({
            "label": label, "ours": ours, "disc": disc, "note": f"{change:+.0%}{': ' + why if why else ''}",
            "problem": f"hides {change:+.0%}, past the guard" if far and not why else "",
            "pictures": [(to_png(out / f"{label.replace(' ', '_')}_{r[0]}.ppm"), r[0], r[1], r[4]) for r in found]})
        print(f"{label}: hides {ours:.2%} over its life, the disc's {disc:.2%} ({change:+.0%})"
              f"{'  PAST THE GUARD' if results[-1]['problem'] else '  ' + why if why else ''}", flush=True)
    for ppm in out.glob("*.ppm"):
        ppm.unlink()
    alone = []
    for name in single:
        found = rows.get(ALONE + name, [])
        ours, disc = (max((r[c] for r in found), default=0.0) for c in (2, 5))
        note = "draws nothing" if ours == 0 and disc > 0 else ""
        alone.append((name, looks[name]["look"], ours, disc, note))
        if note:
            problems.append(f"{name} {note}")
    problems += [f"{r['label']}: {r['problem']}" for r in results if r["problem"]]
    sheet(results, alone, [p for p in problems], out)
    if single:
        print(f"{len(single)} effects by themselves, {sum(1 for a in alone if a[4])} of them drawing nothing")
    for p in problems:
        print(f"problem: {p}")
    print(f"sheet: {out / 'index.html'}")
    sys.exit(1 if problems else 0)


if __name__ == "__main__":
    main()
