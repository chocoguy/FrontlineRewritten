#!/usr/bin/env python3
"""Surveys the weapon tables on the disc for Rewritten's weapons (ROADMAP
GPM1-6): each stage's weapbul_<difficulty>.dat, the type numbers Rewritten
keys on, and the message-table strings that name the renamed guns.

    tools/weapon_survey.py                  checks every stage and difficulty
                                            against the values Rewritten assumes
    tools/weapon_survey.py --table 2_3      one stage's table (Hard), every type
    tools/weapon_survey.py --table 2_3 --difficulty easy
    tools/weapon_survey.py --names          message strings naming the silenced
                                            pistol or the shotgun

The file (CWeaponFactory::LoadWeaponParameters, CBulletFactory in the decomp):
three little-endian counts (weapon types, projectile bullets, thrown bullets),
then records of a kind (s16): 1 a weapon type (s16 type + 0x50 bytes of
WeaponProperties_struct), 2 a projectile bullet (s16 type + 0x40 bytes), 3 a
thrown bullet (s16 type + 0x4C bytes).
"""

import argparse
import re
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import bpd as B  # noqa: E402

DIFFICULTIES = ("easy", "medium", "hard")

# The types Rewritten keys on (game/weapons/RewrittenWeapons.cpp), by weapon name CRC,
# with the values it assumes: clip, rate, pellets, spread, bullet type.
EXPECTED = {
    6: ("Colt .45", 0xC186CA3C),
    7: ("Walther P38", 0xBEAA9141),
    8: ("Silenced pistol", 0x36ADF7F0),
    14: ("M1 Garand", 0x8EFB8E12),
    15: ("Springfield", 0x6E584C98),
    16: ("Gewehr 43", 0x27BF8D69),
    18: ("Thompson (allies)", 0xE1F06306),
    19: ("MP40 (enemies)", 0xB975B217),
    20: ("Thompson", 0x392805E6),
    21: ("MP40", 0xC662E91E),
    24: ("StG 44", 0x6B16E90B),
    25: ("BAR", 0x9D0E7C6C),
    26: ("MG42 (MG nests)", 0x2767FDD3),
    27: ("MG42 (player's mounts)", 0x6D940664),
    28: ("Shotgun (enemies)", 0x21136A7D),
    29: ("Shotgun", 0xF45E50D5),
    43: ("Browning .30 (player's MGGun1 mount)", 0x92062BD1),
}


def read_table(data):
    """(weapons, projectile bullets, thrown bullets), each {type: dict}."""
    nw, np_, nt = struct.unpack_from("<3i", data, 0)
    weapons, projectiles, thrown = {}, {}, {}
    at = 0xC
    for _ in range(nw + np_ + nt):
        kind, t = struct.unpack_from("<hh", data, at)
        p = data[at + 4:]
        if kind == 1:
            crc, clip, rate, speed, bullet, projectile, pellets, max_ammo = struct.unpack_from("<Ihhfhhhh", p, 0)
            spread, sound, hand, noise = struct.unpack_from("<fhhf", p, 0x44)
            weapons[t] = dict(crc=crc, clip=clip, rate=rate, speed=speed, bullet=bullet,
                              projectile=projectile, pellets=pellets, max=max_ammo, spread=spread,
                              sound=sound, hand=hand, noise=noise, model=p[0x14:0x28].split(b"\0")[0].decode("latin1"))
            at += 2 + 0x52
        elif kind == 2:
            damage, life = struct.unpack_from("<fh", p, 0x30)
            projectiles[t] = dict(damage=damage, life=life, tracer=struct.unpack_from("<f", p, 0x38)[0],
                                  sprite=p[0x18:0x2C].split(b"\0")[0].decode("latin1"))
            at += 2 + 0x42
        elif kind == 3:
            damage, radius = struct.unpack_from("<ff", p, 0x40)
            thrown[t] = dict(damage=damage, radius=radius)
            at += 2 + 0x4E
        else:
            raise ValueError(f"record kind {kind} at {at:#x}")
    return weapons, projectiles, thrown


def stage_table(stage, difficulty):
    files = B.read_viv(B.stage_viv(B.DEFAULT_DISC, stage))
    name = f"weapbul_{difficulty}.dat"
    if name not in files:
        return None
    return read_table(files[name])


def show(stage, difficulty):
    tables = stage_table(stage, difficulty)
    if tables is None:
        sys.exit(f"{stage}: no weapbul_{difficulty}.dat")
    weapons, projectiles, _ = tables
    for t, w in sorted(weapons.items()):
        b = projectiles.get(w["bullet"]) if w["projectile"] else None
        dmg = f"dmg {b['damage']:4.1f}" if b else "thrown"
        name = EXPECTED.get(t, ("",))[0]
        print(f"{t:3d} {w['crc']:08X} clip {w['clip']:3d} rate {w['rate']:3d} pellets {w['pellets']:2d} "
              f"spread {w['spread']:.4f} bullet {w['bullet']:2d} {dmg} max {w['max']:4d} "
              f"{w['model']:20s} {name}")


def check():
    """Every stage and difficulty: the expected CRC at each keyed type, and
    whether the values Rewritten replaces differ anywhere."""
    seen = {}  # type -> {(clip, rate, pellets, spread, damage): [stage/difficulty]}
    problems = 0
    for stage in B.all_stages(B.DEFAULT_DISC):
        for difficulty in DIFFICULTIES:
            tables = stage_table(stage, difficulty)
            if tables is None:
                continue
            weapons, projectiles, _ = tables
            for t, (name, crc) in EXPECTED.items():
                w = weapons.get(t)
                if w is None:
                    continue
                if w["crc"] != crc:
                    print(f"{stage} {difficulty}: type {t} is {w['crc']:08X}, not {name}")
                    problems += 1
                    continue
                b = projectiles.get(w["bullet"], {})
                key = (w["clip"], w["rate"], w["pellets"], round(w["spread"], 4), b.get("damage"))
                seen.setdefault(t, {}).setdefault(key, []).append(f"{stage}/{difficulty[0]}")
    for t, (name, _) in sorted(EXPECTED.items()):
        for (clip, rate, pellets, spread, damage), where in sorted(seen.get(t, {}).items()):
            print(f"{t:3d} {name:38s} clip {clip:3d} rate {rate:3d} pellets {pellets:2d} spread {spread:.4f} "
                  f"damage {damage} : {len(where)} tables" + ("" if len(seen[t]) == 1 else f" ({' '.join(where)})"))
    print("ok" if problems == 0 else f"{problems} problems")
    return problems


NAME = re.compile(rb"[^\0]*(?:Silenced Pistol|Shotgun)[^\0]*", re.IGNORECASE)


def names():
    """Message strings naming the renamed guns, per file, once each."""
    data = Path(B.DEFAULT_DISC) / "files/DATA"
    found = {}
    for path in [data / "chars.bum", data / "SHELL/shell.viv"] + sorted(data.glob("*/*/level.viv")):
        files = {path.name: path.read_bytes()} if path.suffix == ".bum" else B.read_viv(path)
        for fname, d in files.items():
            if fname.lower().endswith((".cbs", ".sin", ".msh", ".dmf", ".skl", ".lfc", ".dat")):
                continue
            for m in NAME.finditer(d):
                text = m.group().decode("latin1").strip()
                if 0 < len(text) < 64 and text.isprintable():
                    found.setdefault(text, set()).add(f"{path.parent.name}/{fname}")
    for text, where in sorted(found.items()):
        print(f"{text!r:45s} {len(where)} files, e.g. {sorted(where)[0]}")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--table", metavar="STAGE")
    ap.add_argument("--difficulty", default="hard", choices=DIFFICULTIES + ("mp",))
    ap.add_argument("--names", action="store_true")
    args = ap.parse_args()
    if args.table:
        show(args.table, args.difficulty)
    elif args.names:
        names()
    else:
        sys.exit(1 if check() else 0)


if __name__ == "__main__":
    main()
