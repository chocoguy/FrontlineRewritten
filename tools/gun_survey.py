#!/usr/bin/env python3
"""The player's guns, stage by stage (ROADMAP GPM9 and ME6): what the disc hands
out, what enemies carry, and content/levels/guns.json, which says what Rewritten
does with them.

    tools/gun_survey.py survey [STAGE ...]   starting and placed guns, what enemies carry and
                                             leave, tanks, launchers, imports, crates
    tools/gun_survey.py check                validates guns.json against the disc; exit 1 on a
                                             problem
        [--file FILE]                        another guns.json (default: $FRONTLINE_OVERLAYS,
                                             then content/levels)
    tools/gun_survey.py spots STAGE          where ammo lies, and health packs did (GP12 took them
                                             away): spots a crate could stand on
    tools/gun_survey.py suggest [STAGE ...]  crates for guns.json, spread over those spots

Stages are disc folders (6_2 is D-Day's second stage).

How a stage hands out a gun: a powerup record (type 4) whose parent script makes its
child. The child's script says what it is (Colt45Weapon, GewehrSniperAmmo), not the
record's kind, which is only what it looks like: some ammo looks like the gun.
StartPowerUpOnInit makes it as the stage loads; near the player's start, he has it at
once. StartPowerup and its other variants wait for a message, or place it.

The starting guns were checked against the game (2026-12-24): each stage run headless
with FRONTLINE_LEVEL_SAVE=4, and the guns and his place read from the autosave.
"""

import argparse
import json
import math
import os
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import assets as A  # noqa: E402
import bpd as B  # noqa: E402
import ranks as R  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent

# The player's guns, by weapon type (CPlayerObject::GetWeaponInfoByCRC), and ours
# (game/weapons/NewGuns.h).
GUNS = {6: "Colt .45", 7: "Walther P38", 8: "High Standard HDM", 14: "M1 Garand", 15: "Springfield '03",
        16: "Gewehr 43", 20: "Thompson", 21: "MP-40", 24: "StG 44", 25: "B.A.R.", 29: "Winchester 1897",
        30: "Bazooka", 32: "Panzerschreck", 45: "Carrot Rifle", 46: "Kar98k"}
OURS = {45, 46}
ACTS_AS = {45: 15, 46: 15}  # (game/weapons/NewGuns.cpp)
MOST = {}
LAUNCHERS = {30, 32}
GRENADES = {33: "Mark II", 34: "Stielgranate"}
PAPERS = 37

# What the children's scripts give, by the start of their names.
CHILDREN = {
    "Colt45": 6, "WaltherP38": 7, "SilencedPistol": 8, "M1Garand": 14, "Springfield03": 15,
    "GewehrSniper": 16, "Thompson": 20, "MP40": 21, "STG44": 24, "BAR": 25, "Shotgun": 29,
    "Bazooka": 30, "PanzerSchreck": 32, "Grenade": 33, "StickGrenade": 34,
    "FakeIDWeapon": PAPERS,
}
# Powerups that aren't guns: story things, food, and 3_2's with no child.
OTHERS = ("DemoChargePickup", "SmokeGrenadePickup", "MicGuyBazookaOnGround", "Health", "")
SPOT_PARENTS = ("startpowerup", "startpoweruponinit", "startpowerupseperatepu")  # lying in the open
HEALTH = {0x598E4105, 0x72441AA1, 0x10EFEBA2, 0xF7BADDB9}  # RegenHealth.cpp's kHealthDrops
# Where the player is once he can move, in stages that start him away from their marker.
STARTS = {"3_1": [-27.0, -151.3, 7.7], "4_1": [36.2, 47.2, -5.4], "5_4": [-88.1, -13.2, 0.9]}
START_REACH = 6.0  # meters: he's standing on it
CRATE_CLEAR = 20.0  # from the start
TANKS = ("TankVehicle",)


def text(b, r, offset):
    at = r["offset"] + offset
    if at + 4 > len(b.d):
        return None
    ptr = B.unpack(b.d, at, "I")
    return B.cstr_at(b.d, r["offset"] + ptr) if 0 < ptr < r["size"] else None


class Child:
    """A powerup: what it gives, how many, where, and who makes it."""

    def __init__(self, b, r):
        self.record = r["index"]
        self.at = list(r["position"])
        self.parent = r["script"] or ""
        self.script = text(b, r, 0x4C) or ""
        self.health = B.unpack(b.d, r["offset"] + 0x48, "I") in HEALTH
        self.count = B.unpack(b.d, r["offset"] + 0x70, "B")
        lower = self.script.lower()
        self.type = next((t for name, t in sorted(CHILDREN.items(), key=lambda c: -len(c[0]))
                          if lower.startswith(name.lower())), None)
        self.weapon = "weapon" in lower  # (else ammo)

    def on_init(self):
        return self.parent.lower() == "startpoweruponinit"


class Stage:
    def __init__(self, name):
        self.name = name
        self.bpd = B.load(B.DEFAULT_DISC, name)
        self.children, self.tanks, self.start = [], [], None
        for r in self.bpd.records:
            if r["classCRC"] == 0x271BD574 or r.get("kindCRC_p5") == 0x271BD574:
                self.start = list(r["position"])
            if r["type"] == 4 and r["offset"] + 0x74 <= len(self.bpd.d):
                self.children.append(Child(self.bpd, r))
            if any(s and s.startswith(TANKS) and "Destroyed" not in s
                   for s in (r["script"], text(self.bpd, r, 0x4C))):
                self.tanks.append(r["index"])
        self.start = STARTS.get(name, self.start)
        self.guns = {}  # the first-person guns the stage has
        for f in A.stage(name).of_type(0x13):
            t = PLAYER_BY_CRC.get(A.u32s(f[7]))
            if t is not None:
                self.guns[t] = f[6]
        self.unknown = [c for c in self.children if c.type is None
                        and not any(c.script.startswith(o) if o else not c.script for o in OTHERS)]

    def distance(self, at):
        return math.dist(at, self.start)

    def weapons(self):
        return [c for c in self.children if c.weapon and c.type in GUNS]

    def soldiers(self):
        """[(gun types before ranks, after)] of the enemies ranks know."""
        if not hasattr(self, "_soldiers"):
            st = R.Stage(R.load_rules(None), self.name)
            self._soldiers = [(s.old_guns, s.new_guns) for s in st.soldiers]
        return self._soldiers

    def carried(self):
        """{enemy gun type: how many carry it first}, with ranks."""
        out = {}
        for _, guns in self.soldiers():
            if isinstance(guns[0], int):
                out[guns[0]] = out.get(guns[0], 0) + 1
        return out

    def spots(self):
        return [c for c in self.children if c.parent.lower() in SPOT_PARENTS
                and (c.health or c.type is not None and not c.weapon)]


def player_crcs():
    """{CRC: type} of the disc's first-person guns, read from the game's own switch."""
    import re
    source = (ROOT / "game/player/PlayerObject.cpp").read_text()
    body = source[source.index("int CPlayerObject::GetWeaponInfoByCRC"):
                  source.index("CPlayerWeaponObject* CPlayerObject::GetWeapon(")]
    out, waiting = {}, []
    for line in body.splitlines():
        if m := re.search(r"case (0x[0-9A-F]+)", line):
            waiting.append(int(m[1], 16))
        elif m := re.search(r"return (0x[0-9A-F]+|\d+);", line):
            out.update({crc: int(m[1], 0) for crc in waiting})
            waiting = []
    return out


PLAYER_BY_CRC = player_crcs()


def load(path=None):
    if path is None:
        folders = [os.environ["FRONTLINE_OVERLAYS"]] if os.environ.get("FRONTLINE_OVERLAYS") else []
        path = next(Path(f) / "guns.json" for f in folders + [ROOT / "content/levels"]
                    if (Path(f) / "guns.json").exists())
    return json.loads(Path(path).read_text())


def name_of(t):
    return GUNS.get(t) or GRENADES.get(t) or ("ID papers" if t == PAPERS else str(t))


def left_by(data, enemy):
    return data["enemyGuns"].get(str(enemy))


def imports(data, st):
    """{player gun: donor} the stage borrows for its enemies' guns."""
    wanted = {left_by(data, t) for t in st.carried()} - {None}
    wanted -= OURS  # (they bring what they need themselves: game/weapons/NewGuns.cpp)
    return {t: data["donors"][str(t)] for t in sorted(wanted) if t not in st.guns}


def undressed(name):
    """{player gun: textures} its model draws with and the stage's pack hasn't got. The
    game draws such a part with the texture before it: the arm's."""
    st, out = A.stage(name), {}
    for f in st.of_type(0x13):
        t = PLAYER_BY_CRC.get(A.u32s(f[7]))
        if t in GUNS and f[1].lower() in st.files:
            missing = [n for n in A.dmf_drawn(st.files[f[1].lower()]) if n.lower() not in st.pack]
            if missing:
                out[t] = missing
    return out


def most_of(t):
    """The most rounds the player's gun holds in reserve, in every stage and difficulty
    (game/weapons/WeaponFactory.cpp reads the files so)."""
    if not MOST:
        for name in stage_names():
            files = A.stage(name).files
            for level in ("easy", "medium", "hard"):
                d = files[f"weapbul_{level}.dat"]
                at, left = 0xC, B.unpack(d, 0, "I")
                while left:
                    kind = B.unpack(d, at, "H")
                    if kind == 1:
                        MOST.setdefault(B.unpack(d, at + 2, "H"), []).append(B.unpack(d, at + 4 + 0x12, "H"))
                        left -= 1
                    at += 2 + {1: 0x52, 2: 0x42}.get(kind, 0x4E)
    return MOST.get(t, [])


def suggest(st, enemies):
    """Spots as far from each other and the start as can be, more where more enemies are."""
    count = max(2, min(4, round(enemies / 25)))
    left = [c for c in st.spots() if st.distance(c.at) >= CRATE_CLEAR]
    chosen = []
    while left and len(chosen) < count:
        others = [st.start] + [c.at for c in chosen]
        best = max(left, key=lambda c: min(math.dist(c.at, o) for o in others))
        chosen.append(best)
        left.remove(best)
    chosen.sort(key=lambda c: st.distance(c.at))
    return [{"at": [round(v, 2) for v in c.at], "yaw": 0} for c in chosen]


def cmd_survey(args):
    data = load(args.file)
    for name in args.stages or stage_names():
        st, ours = Stage(name), data["stages"].get(name, {})
        print(f"== {name}  has {', '.join(name_of(t) for t in sorted(st.guns))}")
        near = [c for c in st.children if c.type and c.on_init() and st.distance(c.at) <= START_REACH]
        print("   starts with", ", ".join(f"{name_of(c.type)} {c.count}" for c in near) or "nothing",
              "->", "its own start" if ours.get("story") else " + ".join(map(name_of, ours.get("start", []))))
        for c in st.weapons():
            if c not in near:
                print(f"   placed: {name_of(c.type)} {c.count}, {st.distance(c.at):.0f} m off (r{c.record}, {c.parent})")
        carried = st.carried()
        print("   enemies carry", ", ".join(f"{R.gun_name(t)} x{n} -> {name_of(left_by(data, t)) if left_by(data, t) else 'nothing'}"
                                            for t, n in sorted(carried.items(), key=lambda c: -c[1])))
        borrowed = imports(data, st)
        if borrowed:
            print("   borrows", ", ".join(f"{name_of(t)} from {d}" for t, d in borrowed.items()))
        launchers = [c for c in st.weapons() if c.type in LAUNCHERS]
        if st.tanks or launchers:
            print(f"   tanks {len(st.tanks)}; launchers lying {len([c for c in launchers if c not in near])}, "
                  f"at the start {len([c for c in launchers if c in near])}, "
                  f"carried by enemies {sum(n for t, n in carried.items() if left_by(data, t) in LAUNCHERS)}")
        print(f"   crates {len(ours.get('crates', []))}, of {len(st.spots())} spots")
        for c in st.unknown:
            print(f"   unknown powerup r{c.record}: {c.script or '(no child)'} by {c.parent}")


def cmd_check(args):
    data, problems = load(args.file), []
    if data.get("format") != "frontline-guns" or data.get("version") != 1:
        sys.exit("guns.json: not a frontline-guns file, version 1")
    for enemy, gun in data["enemyGuns"].items():
        if gun is not None and gun not in GUNS:
            problems.append(f"enemyGuns {enemy}: {gun} isn't one of the player's guns")
    for gun, rounds in data["rounds"].items():
        if int(gun) not in GUNS or not 0 < rounds < 100:
            problems.append(f"rounds {gun}: {rounds}")
    for t in GUNS:
        if set(most_of(ACTS_AS.get(t, t))) != {data["most"].get(str(t))}:
            problems.append(f"most {t}: {data['most'].get(str(t))}, but the disc's {name_of(t)} has {sorted(set(most_of(ACTS_AS.get(t, t))))}")
    for gun, donor in data["donors"].items():
        if donor not in A.stages() or int(gun) not in guns_of(donor):
            problems.append(f"donors {gun}: {donor} doesn't have {name_of(int(gun))}")
        elif missing := undressed(donor).get(int(gun)):
            problems.append(f"donors {gun}: {donor}'s {name_of(int(gun))} lacks its textures {', '.join(missing)}")
    for t in set(GUNS) - OURS:
        if str(t) not in data["donors"]:
            problems.append(f"donors: nobody to borrow {name_of(t)} from")
    for t in set(GUNS) - {45}:  # (the carrot rifle has a setting)
        if not any(t in s["unlocks"] for s in data["stages"].values()):
            problems.append(f"no stage unlocks {name_of(t)}")
    names = stage_names()
    for name in sorted(set(names) ^ set(data["stages"])):
        problems.append(f"{name}: {'missing' if name in names else 'not a single-player stage'}")
    for name in names:
        ours = data["stages"].get(name)
        if ours is None:
            continue
        st = Stage(name)
        problems += [f"{name}: {p}" for p in check_stage(data, st, ours)]
    for p in problems:
        print(p)
    print(f"{len(problems)} problems" if problems else f"guns.json is fine: {len(names)} stages")
    return 1 if problems else 0


def check_stage(data, st, ours):
    out = [f"powerup r{c.record}: don't know what {c.script or '(no child)'} gives" for c in st.unknown]
    start, story = ours.get("start", []), ours.get("story", False)
    if story and start:
        out.append("a story start has no pair")
    if not story and not 1 <= len(start) <= 2 or len(set(start)) != len(start):
        out.append(f"start {start}")
    given = {c.type for c in st.weapons() if c.on_init() and st.distance(c.at) <= START_REACH}
    for t in start:
        if t not in given:
            out.append(f"start: the stage doesn't hand out {name_of(t)}")
    if not story and len(start) < min(2, len(given)):
        out.append(f"start: room for one more of {sorted(given)}")
    skip = [c.record for c in st.children if c.type in GUNS and c.on_init() and st.distance(c.at) <= START_REACH]
    if not story and ours.get("skip", []) != skip:
        out.append(f"skip {ours.get('skip')}, but the start records are {skip}")
    for t in ours.get("least", {}):
        if int(t) not in {c.type for c in st.weapons()}:
            out.append(f"least: the stage has no {name_of(int(t))}")
    if set(ours["unlocks"]) - OURS != set(st.guns) & set(GUNS):
        out.append(f"unlocks {ours['unlocks']}, but the stage has {sorted(set(st.guns) & set(GUNS))}")
    for t in st.carried():
        if str(t) not in data["enemyGuns"]:
            out.append(f"enemies carry {R.gun_name(t)} ({t}), which enemyGuns doesn't have")
        elif left_by(data, t) is not None and str(left_by(data, t)) not in data["rounds"]:
            out.append(f"rounds: none for {name_of(left_by(data, t))}")
    if ours.get("borrow", []) != list(imports(data, st)):
        out.append(f"borrow {ours.get('borrow')}, but its enemies' guns need {list(imports(data, st))}")
    if ours.get("looks", []) != sorted(undressed(st.name)):
        out.append(f"looks {ours.get('looks', [])}, but its pack lacks textures for {undressed(st.name)}")
    points = [r["position"] for r in st.bpd.records if any(r["position"])]
    for i, crate in enumerate(ours["crates"]):
        if min(math.dist(crate["at"], p) for p in points) > 60:
            out.append(f"crate {i} is far from everything placed")
        if any(math.dist(crate["at"], o["at"]) < 2 for o in ours["crates"][:i]):
            out.append(f"crate {i} stands in another")
    # Something there may need a rocket, so one has to be sure: dropped ones aren't.
    rockets = [c for c in st.children if c.type in LAUNCHERS]
    sure = set(start) | {c.type for c in st.weapons() if not (c.on_init() and st.distance(c.at) <= START_REACH)}
    if rockets and not story and not sure & LAUNCHERS:
        out.append("has rockets, but no launcher at the start or lying about")
    return out


def guns_of(name):
    return {PLAYER_BY_CRC.get(A.u32s(f[7])) for f in A.stage(name).of_type(0x13)}


def cmd_spots(args):
    st = Stage(args.stage)
    for c in sorted(st.spots(), key=lambda c: st.distance(c.at)):
        print(f"r{c.record:<4} {st.distance(c.at):6.0f} m  [{', '.join(f'{v:.2f}' for v in c.at)}]")


def cmd_suggest(args):
    out = {}
    for name in args.stages or stage_names():
        st = Stage(name)
        out[name] = suggest(st, len(st.soldiers()))
    print(json.dumps(out))


def stage_names():
    return [n for n in sorted(A.stages()) if A.single_player(n)]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)
    for command, handler in (("survey", cmd_survey), ("check", cmd_check), ("spots", cmd_spots), ("suggest", cmd_suggest)):
        p = sub.add_parser(command)
        p.set_defaults(handler=handler)
        if command in ("survey", "check"):
            p.add_argument("--file")
        if command in ("survey", "suggest"):
            p.add_argument("stages", nargs="*")
        if command == "spots":
            p.add_argument("stage")
    args = parser.parse_args()
    return args.handler(args) or 0


if __name__ == "__main__":
    sys.exit(main())
