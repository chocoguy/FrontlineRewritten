#!/usr/bin/env python3
"""Plays the disguise's rules headless (ROADMAP GP17, docs/port/disguise-plan.md; the
rules are game/ai/enhanced/Disguise.cpp).

    tools/disguise_survey.py              every scenario, about a minute and a half; exit 1 if one goes wrong
    tools/disguise_survey.py desk mic     only those
    tools/disguise_survey.py check        content/levels/disguise.json only, against the disc
    tools/disguise_survey.py leaders      NCOs and officers who stand where the player can't get round them
    tools/disguise_survey.py --list       what each scenario does

Each runs on your disc at twice the speed. The player is put from place to place along
his way (FRONTLINE_PLACE, on the game's clock), since the triggers he'd walk through make
the men. FRONTLINE_DISGUISE_TRACE says who learns what, and each scenario names what must
and mustn't be said. The logs are in build/disguise_survey.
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
sys.path.insert(0, str(ROOT / "tools"))
FILE = ROOT / "content/levels/disguise.json"
RATE = 2       # times the game's speed (4_1's opening scene waits for its lines in real time)
START = 4.5    # s of a run before the level's clock starts
DATA = ROOT / "orig/GMFE69/disc/files/DATA"

# On Track: window, uniform, papers, stairs, street, square, doors.
HOTEL = [(26, 36.5, 46.8, -5.0, 0), (29, 39.5, 54.5, -5.0, 0), (32, 37.7, 55.5, -5.0, 0), (36, 43.2, 47.9, -4.6, 0),
         (40, 52.8, 38.7, -8.4, 1.57), (42, 38.2, 49.7, -8.6, 1.57), (45, 17.5, 27.7, -8.0, 3.14)]
TAKE = [(35, "@NEXT_WEAPON")]    # the papers, after the uniform's pistol
SHOW = [(50, "@FIRE")]
# From the hotel straight to the station's control room: its men and the panels.
CONTROLS = HOTEL[:4] + [(40, 20.8, -26.6, -3.0, 3.14)]
PANELS = [(44, 21.3, -36.9, -0.9, 3.14, 0.35), (52, 19.4, -36.9, -0.9, 3.14, 0.35)]
SHOOT = [(48.5 + i, "@FIRE") for i in range(4)] + [(54 + i, "@FIRE") for i in range(6)]
# Repunzel: truck, side door, the desk, the rooms after it, the kitchen, the dining hall.
MANOR = [(8, 15.6, -10.4, 2.4, -1.57), (14, 26, -10, 2.4, -1.57), (18, 42.5, 14, 2.9, 3.14), (22, 43.5, 5.5, 2.9, -2.6)]

BLOWN, AGAIN = r" blown$", r"works again"
SCENES = {
    "station": dict(
        stage="4_1", what="papers at the doors, then through the station to the controls, papers in hand",
        place=HOTEL + [(66, 17.4, 10, -5.0, 3.14), (70, 22.6, -4, -5.0, 3.14), (76, 17.2, -12, -5.0, 3.14),
                       (80, 20.8, -26.6, -3.0, 3.14), (84, 17.5, -34.5, -0.9, 3.14)],
        keys=TAKE + SHOW, seconds=100, never=[r"knows", BLOWN, r"alarm sounds"], need=[r"alive [1-9]"], most=0),
    "doors": dict(
        stage="4_1", what="papers shown as fast as can be, then on foot through the doors",
        place=HOTEL, keys=TAKE + [(49, "@FIRE"), (68, "SUP+6")], seconds=84, never=[r"knows", BLOWN],
        need=[r"at 1\d\.\d (1\d|20)\.\d$"], most=0),
    "square": dict(
        stage="4_1", what="a gun out before the guards at the doors: blown, and the four men come",
        place=HOTEL, keys=TAKE + [(50, "@NEXT_WEAPON")], seconds=66,
        need=[r"sees him armed", BLOWN, r"was called"], never=[]),
    "away": dict(
        stage="4_1", what="the same, then out of their sight, and the papers again: they work on the men in the station",
        place=HOTEL + [(52.5, 39.5, 54.5, -5.0, 0), (92, 1.4, -33.4, -0.9, 0), (94, -15.6, -25.8, -0.9, 0), (96, -21.7, -17.9, -4.6, 0.09)],
        keys=TAKE + [(50, "@NEXT_WEAPON"), (57, "@NEXT_WEAPON")], seconds=110,
        need=[r"sees him armed", BLOWN, AGAIN], never=[], last=AGAIN),
    "controls": dict(
        stage="4_1", what="both controls shot with nobody left to see it: no alarm",
        place=CONTROLS + PANELS, keys=TAKE + [(47, "@NEXT_WEAPON")] + SHOOT, seconds=68,
        env={"FRONTLINE_KILL_ENEMIES": "42,43,44.3,45,46,47"}, need=[r"holds 0"],
        never=[r"alarm sounds", BLOWN]),
    "alarm": dict(
        stage="4_1", what="the same with the men in the room looking on: the alarm",
        place=CONTROLS + PANELS, keys=TAKE + [(47, "@NEXT_WEAPON")] + SHOOT, seconds=66,
        need=[BLOWN, r"alarm sounds \([12]\)"], never=[]),
    "manor": dict(
        stage="2_3", what="papers in hand past the desk, the workers, the cook and the dining hall",
        place=MANOR + [(30, 48, -2.6, 3.2, -1.57), (36, 62, 24, 3.4, -1.57), (42, 72.6, 23.7, 3.4, -1.57),
                       (46, 86, 24, 4.1, -1.57), (56, 96, 16.3, 4.1, -1.57), (62, 104.6, 41.4, 5.6, 0)],
        keys=[(12, "@FIRE")], seconds=82, never=[r"knows", BLOWN], need=[r"left alone"], most=0),
    "cook": dict(
        stage="2_3", what="a gun out in the kitchen: the cook wakes",
        place=MANOR[:3] + [(22, 72.6, 23.7, 3.4, -1.57), (26, 86, 24, 4.1, -0.8)], keys=[(32, "@NEXT_WEAPON")],
        seconds=56, need=[r"left alone", r"sees him armed", BLOWN], never=[]),
    "mic": dict(
        stage="2_3", what="papers in hand past the man at the microphone: no ambush",
        place=MANOR[:2] + [(18, 139.8, 61.1, 9.2, 0), (24, 166.4, 52.1, 9.5, -1.57), (34, 174, 57, 6.4, -1.57)],
        keys=[], seconds=56, need=[r"MicroPhoneGuy is left alone"], never=[r"knows", BLOWN], most=0),
    "gerritt": dict(
        stage="2_3", what="Gerritt's cell: the disguise is over",
        place=MANOR[:2] + [(18, 261.2, 38.7, 18.5, 3.14), (22, 261.2, 34.2, 18.5, 3.14)], keys=[], seconds=44,
        need=[r" over$"], never=[]),
}

# Being asked. On Track: a guard in the station. Repunzel: the first to come along the
# manor's front, who walks towards the player. The scripts wait for the level's loading, so
# he comes 8 to 20 s in, and knows 20 s after he asks: what happens to him happens at 22.
STATION = HOTEL[:4] + [(40, 1.4, -33.4, -0.9, 0), (42.5, -15.6, -25.8, -0.9, 0), (45.3, -21.7, -17.9, -4.6, 0.09)]
FRONT = [(2.5, 35.5, 15.6, 2.6, -1.4)]
SEEN, ON = r"has seen his papers", r"let go: he goes on"
SCENES.update({
    "asked": dict(
        stage="2_3", what="a man on patrol asks, sees the papers, and walks on",
        place=FRONT, keys=[], show=18, seconds=52, ask="all", trace=2,
        need=[r"69 asks", rf"69 {SEEN}", rf"69 is {ON}", r"  69 .* move 1 .* at 2\d\.\d 1[23]\."], never=[r"knows:", BLOWN]),
    "unshown": dict(
        stage="2_3", what="the same without showing them: he insists, then knows; the other guard doesn't",
        place=FRONT, keys=[], seconds=46, ask="all",
        need=[r"69 asks", r"69 insists", r"69 \S+ knows: isn't shown", BLOWN], never=[r"68 \S+ knows: (?!is told)"]),
    "slips": dict(
        stage="2_3", what="the player gets out of his sight: he asks again when they meet again",
        place=FRONT + [(22, 26, 20, 2.6, 0), (36, 21, 15.6, 2.6, -1.4)], keys=[], show=46, seconds=66, ask="all",
        need=[r"lost sight of him", rf"69 {SEEN}"], twice=r"69 asks", never=[r"knows:", BLOWN]),
    "draws": dict(
        stage="2_3", what="a gun out while he asks",
        place=FRONT, keys=[(22, "@NEXT_WEAPON")], seconds=32, ask="all",
        need=[r"69 asks", r"69 \S+ knows: sees him armed", r"let go: he knows", BLOWN], never=[SEEN]),
    "dies": dict(
        stage="2_3", what="he's killed while he asks",
        place=FRONT, keys=[], seconds=32, ask="all", env={"FRONTLINE_KILL_ENEMIES": "22"},
        need=[r"69 asks", r"69 is gone, or dying|script takes him back|69 is let go", r"alive 0"], never=[SEEN, BLOWN]),
    "asked-4_1": dict(
        stage="4_1", what="a guard in the station asks and sees the papers",
        place=STATION[:-1] + [(45.3, -24.2, -17.6, -4.6, -0.72)], keys=TAKE + [(51, "@FIRE")], seconds=66, ask="all", trace=2,
        need=[r"207 asks", rf"207 {SEEN}", rf"207 is {ON}"], last_of=r"  207 .*facing -?3\.[01]", never=[r"207 \S+ knows", BLOWN]),
    "nco": dict(
        stage="4_1", what="an NCO in the station studies him and knows him, papers or not",
        place=STATION[:-1] + [(45.3, -22.7, -9.6, -4.6, 0.12)], keys=TAKE + [(49, "@FIRE")], seconds=62, ask="leaders",
        need=[r"206 wonders", r"206 \S+ knows: recognizes", r"206 is let go: he knows", BLOWN], never=[SEEN]),
    "nco-left": dict(
        stage="4_1", what="the same, but he's out of the NCO's sight in time",
        place=STATION[:-1] + [(45.3, -22.7, -9.6, -4.6, 0.12), (48, -15.6, -25.8, -0.9, 0)], keys=TAKE, seconds=62,
        ask="leaders", need=[r"206 wonders", r"206 is let go: he has lost sight"], never=[r"knows", BLOWN], most=0),
    "nco-dies": dict(
        stage="4_1", what="the same, but the NCO is killed first",
        place=STATION[:-1] + [(45.3, -22.7, -9.6, -4.6, 0.12)], keys=TAKE, seconds=62, ask="leaders",
        env={"FRONTLINE_KILL_ENEMIES": "48"}, need=[r"206 wonders"], never=[r"knows:", BLOWN]),
    "officer": dict(
        stage="2_3", what="an officer in the manor knows him",
        place=MANOR[:2] + [(18, 100, 40, 4.9, 0), (22, 90.7, 48.5, 4.9, 2.36)], keys=[], seconds=44, ask="leaders",
        need=[r"86 wonders", r"86 \S+ knows: recognizes", BLOWN], never=[]),
    "hall": dict(
        stage="4_1", what="the NCO on patrol in the station hall is met head-on",
        place=HOTEL + [(48, 19.8, 4.2, -6, 1.8)], keys=TAKE, seconds=74, ask="leaders",
        need=[r"699 wonders", r"699 \S+ knows: recognizes", BLOWN], never=[]),
    "corridor": dict(
        stage="2_3", what="the man on patrol behind the kitchen asks and walks on",
        place=MANOR[:2] + [(16, 72.6, 23.7, 3.4, -1.57), (20, 88.9, 18.5, 3.6, 0)], keys=[], show=23, seconds=56, ask="all", trace=2,
        need=[r"753 asks", rf"753 {SEEN}", rf"753 is {ON}", r"  753 .* move 1 "], never=[r"knows:", BLOWN]),
    "early": dict(
        stage="4_1", what="the papers held up before he asks: he doesn't",
        place=STATION, keys=TAKE + [(44.8 + 0.8 * i, "@FIRE") for i in range(3)], seconds=56, ask="all",
        need=[r"207 sees his papers|207 has seen"], never=[r"207 insists", r"207 \S+ knows", BLOWN]),
})

# Every place in the stage where a trigger makes someone or wakes him, but the last ones
# (the train, Gerritt), in two halves. Everyone asks whom he meets, and the papers are
# held up every 2.5 s.
WHAT = "papers held up at every trigger that makes or wakes someone"
for half in (0, 1):
    SCENES[f"all-4_1{'ab'[half]}"] = dict(stage="4_1", what=WHAT, visit=(HOTEL, 47, half), without={576, 592, 646}, ask="all",
                                          keys=TAKE, show=43, never=[r"knows", BLOWN], need=[], most=0)
    SCENES[f"all-2_3{'ab'[half]}"] = dict(stage="2_3", what=WHAT, visit=(MANOR[:2], 16, half), ask="all", show=5,
                                          without={317, 320, 321, 335, 336, 337}, keys=[], never=[r"knows", BLOWN], need=[], most=0)
VISIT = 2.5  # s at each


def records(stage):
    run = subprocess.run([sys.executable, ROOT / "tools/bpd.py", stage, "--json"], capture_output=True, text=True)
    listed = json.loads(run.stdout)
    return {r["index"]: r for r in (listed["records"] if isinstance(listed, dict) else listed)}


def visits(scene):
    """The scene's places and how long it lasts, with `visit` filled in from the stage's triggers."""
    if "visit" not in scene:
        return scene["place"], scene["seconds"]
    start, t, half = scene["visit"]
    there = [r["position"] for i, r in sorted(records(scene["stage"]).items())
             if r["typeName"] == "core" and set(r.get("playerEnter_list", [])) & {4, 73, 190, 496} and not r.get("script")
             and i not in scene["without"]]
    there = there[len(there) // 2:] if half else there[:len(there) // 2]
    place = start + [(t + VISIT * i, *(round(v, 2) for v in at), 0) for i, at in enumerate(there)]
    return place, t + VISIT * len(there) + 5


GESTURES = [6299, 6300, 6301, 6302, 6303, 6304, 6305, 6306, 6307, 6308, 6322,
            6318, 6312, 6313, 6314, 6315, 6316, 6317]  # Questions.cpp's


def check():
    import assets
    rules = json.loads(FILE.read_text())
    problems = []
    said = json.loads((ROOT / "content/speech/addresses.json").read_text())["lines"]
    for what, ids in [*rules["questions"]["lines"].items(), *rules["leaders"]["lines"].items()]:
        for i in ids:
            if i not in said or said[i]["sources"][0][2] != 7:
                problems.append(f"questions: \"{what}\" has no line {i} it can say")
    def numbers(where, value):
        for key, v in value.items():
            if isinstance(v, dict):
                numbers(f"{where}{key}: ", v)
            elif isinstance(v, list) and all(isinstance(x, (int, float)) for x in v):
                if len(v) != 4 or (v != sorted(v) and v != sorted(v, reverse=True)):
                    problems.append(f"{where}{key} isn't a number for each of four difficulties, one way")
    numbers("", {k: v for k, v in rules.items() if k not in ("stages", "about", "sleepers")})
    for name, stage in rules["stages"].items():
        disc = DATA / name[0] / name / "level.viv"
        classes = {c.lower() for c in subprocess.run(
            [sys.executable, ROOT / "tools/bsdis.py", disc, "--classes"], capture_output=True, text=True).stdout.split()}
        placed = records(name)
        if not any(c.startswith(s.lower()) for s in rules["sleepers"] for c in classes):
            problems.append(f"{name}: none of the sleepers is there")
        own, borrow = assets.emt_states(name)[2], stage.get("gestures")
        there = own
        if borrow:
            other = assets.emt_states(borrow["from"])[2]
            for state in borrow["states"]:
                if state not in other or state in own:
                    problems.append(f"{name}: animation {state} is {'its own' if state in own else 'not in ' + borrow['from']}")
            there = own | set(borrow["states"])
        for state in GESTURES:
            if state not in there:
                problems.append(f"{name}: animation {state} is missing, so nobody asks for the papers")
        overlay = json.loads((ROOT / f"content/levels/{name}.json").read_text())
        clones = [e for e in overlay["edits"] if "clone" in e]
        for p in stage.get("patrols", []):
            if p["clone"] >= len(clones):
                problems.append(f"{name}: the overlay has no clone {p['clone']} to patrol")
            elif sum(abs(a - b) for a, b in zip(p["points"][0], clones[p["clone"]]["position"])) > 1:
                problems.append(f"{name}: clone {p['clone']} doesn't start on his path")
            if not any(r["typeName"] == "core" and 0x10000 | p["group"] in r["groups"] and 4 in r.get("playerEnter_list", [])
                       for r in placed.values()):
                problems.append(f"{name}: no trigger makes group {p['group']}")
        if len(clones) != len(stage.get("patrols", [])):
            problems.append(f"{name}: {len(clones)} clones, {len(stage.get('patrols', []))} patrols")
        alarm = stage.get("alarm")
        if alarm and not any(c.startswith(alarm["scripts"].lower()) for c in classes):
            problems.append(f"{name}: no script starts with {alarm['scripts']}")
        call = stage.get("reinforcements")
        if call:
            groups = {g for g in placed[call["trigger"]]["groups"] if g >> 16 == 1}
            if len(groups) != 1:
                problems.append(f"{name}: trigger {call['trigger']} is in {len(groups)} spawn groups, not one")
            made = {i for i, r in placed.items() if groups & set(r["groups"]) and r["typeName"] == "soldier"}
            for man in call["men"]:
                if man not in made:
                    problems.append(f"{name}: {man} isn't a man of trigger {call['trigger']}'s group")
            overlay = ROOT / f"content/levels/{name}.json"
            gone = {e.get("record") for e in json.loads(overlay.read_text())["edits"] if e.get("delete")}
            for i in made - set(call["men"]) - gone:
                problems.append(f"{name}: {i} would come too")
            (x0, y0), (x1, y1) = call["area"]
            if x0 >= x1 or y0 >= y1:
                problems.append(f"{name}: the reinforcements' area is empty")
        ends = stage.get("endsAt")
        if ends is not None and not any(ends in r.get("playerEnter_list", []) for r in placed.values()):
            problems.append(f"{name}: no trigger sends {ends}")
    for p in problems:
        print("  FAIL", p)
    print(f"disguise.json: {len(rules['stages'])} stages, {len(rules['sleepers'])} sleepers, {len(problems)} problems")
    return not problems


PLAIN = ("SoldierA_Roamer", "SoldierB_Roamer", "SoldierC_Roamer", "SoldierA_Defender", "SoldierA_Guard",
         "SoldierB_Platform", "SoldierC_Guard")  # the scripts of men who can stop him


def leaders(args):
    """For each NCO and officer, the path nodes at which he'd notice the player (the game
    traces them), and whether the rest falls apart without those: then there's no way
    round him. One who walks a path can be waited for."""
    import bpd
    import nav_survey
    args.trace = 3
    args.out = args.out / "leaders"
    names = [n for n in SCENES if n.startswith("all-")]
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        list(pool.map(lambda n: play(n, args), names))
    for stage in ("4_1", "2_3"):
        pos, links = nav_survey.nodes_of(bpd.load(ROOT / "orig/GMFE69/disc", stage))
        near = [set(l) for l in links]
        for i, l in enumerate(links):
            for j in l:
                near[j].add(i)
        men = {}
        for name in (n for n in names if SCENES[n]["stage"] == stage):
            for x in (args.out / name / "log.txt").read_text(errors="replace").splitlines():
                if m := re.match(r"\[disguise\] \S+   (\d+) (\S+) rank ([34]) logic \d+ anim (\d+) move (\d+) .* at (.*) facing", x):
                    man = men.setdefault(int(m[1]), dict(script=m[2], rank=m[3], walks=False, sees=set(), at=m[6]))
                    man["walks"] |= m[5] != "0"
                elif m := re.match(r"\[disguise\] \S+   (\d+) overlooks(.*)", x):
                    men[int(m[1])]["sees"] |= set(map(int, m[2].split()))

        def pieces(among, without):
            left, out = set(among) - without, []
            while left:
                stack, size = [left.pop()], 1
                while stack:
                    for j in near[stack.pop()] & left:
                        left.discard(j)
                        stack.append(j)
                        size += 1
                out.append(size)
            return sorted(out, reverse=True)

        # All who stand, together: the pockets they leave in pieces of 20 nodes or more.
        everyone = set().union(*(m["sees"] for m in men.values() if not m["walks"] and m["script"] in PLAIN))
        whole = [n for n in pieces(range(len(pos)), set()) if n >= 20]
        parts = [n for n in pieces(range(len(pos)), everyone) if n >= 20]
        print(f"  {stage} those who stand, together: {len(whole)} areas become {len(parts)}: "
              f"{'NOT PASSABLE' if len(parts) > len(whole) else 'passable'}")
        for i, man in sorted(men.items()):
            cut = ""
            if man["script"] not in PLAIN:
                continue  # in a scene of his own: he doesn't look out for the player
            if man["sees"] and not man["walks"]:
                pocket, stack = {next(iter(man["sees"]))}, [next(iter(man["sees"]))]
                while stack:
                    for j in near[stack.pop()] - pocket:
                        pocket.add(j)
                        stack.append(j)
                parts = pieces(pocket, man["sees"])
                cut = f"cuts {len(pocket)} nodes into {parts[:5]}" if len(parts) > 1 and parts[1] >= 4 else "can be passed"
            print(f"  {stage} {i:4} {'officer' if man['rank'] == '4' else 'nco    '} {man['script']:24} "
                  f"{'walks ' if man['walks'] else 'stands'} at {man['at']:20} overlooks {len(man['sees']):3} {cut}")


def play(name, args):
    scene = SCENES[name]
    out = args.out / name
    out.mkdir(parents=True, exist_ok=True)
    place, seconds = visits(scene)
    first = scene.get("show")
    shows = [(first + VISIT * i, "@FIRE") for i in range(int((seconds - first) / VISIT))] if first else []
    # Held for half a second: a shorter press can fall between two frames of a busy machine.
    keys = ",".join(f"{t:.2f}:{key}" + ("" if "+" in key else "+0.5") for t, key in scene["keys"] + shows)
    env = dict(os.environ, FRONTLINE_NO_AUDIO="1", FRONTLINE_WARP=f"{scene['stage']}:{'hard' if args.level == 'unfair' else args.level}",
               FRONTLINE_UNFAIR_AI=str(int(args.level == "unfair")),
               FRONTLINE_RETRACE_RATE=str(60 * RATE), FRONTLINE_DISGUISE_TRACE=str(scene.get("trace", args.trace)),
               FRONTLINE_INPUT=keys, FRONTLINE_INPUT_CLOCK="level",
               FRONTLINE_DISGUISE_ASK=scene.get("ask", "none"),
               FRONTLINE_PLACE=";".join(f"{p[0]}:" + ",".join(map(str, p[1:])) for p in place),
               **scene.get("env", {}))
    if args.pictures:
        for old in out.glob("frame*"):
            old.unlink()
        env["FRONTLINE_DISPLAY_RATE"] = "30"
    with open(out / "log.txt", "w") as f:
        code = subprocess.run([ROOT / f"build/{args.build}/apps/headless/frontline_headless", ROOT / "orig/GMFE69/disc",
                               str(int(seconds / RATE + START)), str(out) if args.pictures else "-"], env=env,
                              stdout=f, stderr=subprocess.STDOUT, timeout=200).returncode
    log = (out / "log.txt").read_text(errors="replace").splitlines()
    said = [line for line in log if line.startswith("[disguise]")]
    wrong = [] if code == 0 else [f"exit {code}"]
    wrong += [f"never said: {p}" for p in scene["need"] if not any(re.search(p, x) for x in said)]
    wrong += [f"said: {x[11:]}" for p in scene["never"] for x in said if re.search(p, x)][:4]
    if "last_of" in scene:  # his last line in the trace of every man
        there = [x for x in said if x.split()[2:3] == scene["last_of"].split()[:1]]
        if not there or not re.search(scene["last_of"], there[-1]):
            wrong.append(f"at the end: {there[-1][11:] if there else 'nothing'}")
    if "twice" in scene and sum(bool(re.search(scene["twice"], x)) for x in said) < 2:
        wrong.append(f"not said twice: {scene['twice']}")
    ends = [x for x in said if re.search(f"{BLOWN}|{AGAIN}", x)]
    if "last" in scene and not (ends and re.search(scene["last"], ends[-1])):
        wrong.append(f"the last word was: {ends[-1][11:] if ends else 'nothing'}")
    know = max([int(m[1]) for x in said if (m := re.search(r"know (\d+) after", x))], default=0)
    if know > scene.get("most", 1000):
        wrong.append(f"{know} know him, over {scene['most']}")
    return name, wrong, know, said


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("what", nargs="*", help="check, or scenarios")
    parser.add_argument("--list", action="store_true")
    parser.add_argument("--level", default="medium", help="easy, medium, hard or unfair")
    parser.add_argument("--build", default="release")
    parser.add_argument("--jobs", type=int, default=9)
    parser.add_argument("--pictures", action="store_true", help="also a picture each second, beside the log")
    parser.add_argument("--trace", type=int, default=1, help="2: the logs also list every man, every 2 s")
    parser.add_argument("--out", type=Path, default=ROOT / "build/disguise_survey")
    args = parser.parse_args()
    if args.list:
        for name, scene in SCENES.items():
            print(f"{name:10} {scene['stage']}: {scene['what']}")
        return 0
    if args.what == ["leaders"]:
        return leaders(args)
    good = check()
    names = [n for n in args.what if n != "check"] or ([] if "check" in args.what else list(SCENES))
    names.sort(key=lambda n: -visits(SCENES[n])[1])  # the longest first
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        results = list(pool.map(lambda n: play(n, args), names))
    if len(names) > 1:  # On a busy machine 4_1's opening scene lags behind the places and keys: once more, alone.
        for k, (name, wrong, _, _) in enumerate(results):
            if wrong:
                results[k] = play(name, args)
                print(f"  {name} failed among the others ({wrong[0]}); alone:")
    if results:
        for name, wrong, know, said in results:
            print(f"  {'FAIL' if wrong else 'ok  '} {name:10} {know} know him; {SCENES[name]['what']}")
            for w in wrong:
                print("         ", w)
            good = good and not wrong
    return 0 if good else 1


if __name__ == "__main__":
    sys.exit(main())
