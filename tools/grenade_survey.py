#!/usr/bin/env python3
"""Lists each stage's placed soldiers and their grenades, from its .bpd (via
tools/bpd.py), for Rewritten's enemy grenades (GP13,
docs/port/enemy-grenades-plan.md).

    tools/grenade_survey.py             every stage
    tools/grenade_survey.py 2_3 3_2     only those stages (disc folder names)

A soldier record's weapon slots 0-2 are words 0x98, 0x9C and 0xA0
(CreateGerman); 0 and 0xFB9630C9 leave a slot empty. Its team is byte 0x35
(2 enemy). A grenade is the stick (0x83674487) or egg (0xA55DDA2D) grenade.
For enemies without one, the slot Rewritten arms (the first empty one of 2,
1, then 4) is counted. Whether the stage's weapon table has the stick
grenade is only known at run time: FRONTLINE_GRENADE_TRACE=1 prints it.
"""

import collections
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import bpd as B  # noqa: E402

GRENADES = {0x83674487: "stick", 0xA55DDA2D: "egg"}
EMPTY = {0, 0xFB9630C9}
SLOT_WORDS = (0x98, 0x9C, 0xA0)
TEAMS = {0: "neutral", 1: "allied", 2: "enemy"}


def survey(stage):
    b = B.load(B.DEFAULT_DISC, stage)
    teams = collections.Counter()
    had = collections.Counter()
    armed = collections.Counter()
    for r in b.records:
        if r["type"] != 3 or r["size"] < 0xA4:
            continue
        team = b.d[r["offset"] + 0x35]
        teams[TEAMS.get(team, str(team))] += 1
        if team != 2:
            continue
        slots = [struct.unpack_from("<I", b.d, r["offset"] + w)[0] for w in SLOT_WORDS]
        held = [(i, GRENADES[c]) for i, c in enumerate(slots) if c in GRENADES]
        if held:
            had[held[0]] += 1
            continue
        empty = [i for i in (2, 1) if slots[i] in EMPTY]
        armed[empty[0] if empty else 4] += 1
    return teams, had, armed


def main():
    stages = sys.argv[1:] or list(B.all_stages(B.DEFAULT_DISC))
    total = collections.Counter()
    for stage in stages:
        teams, had, armed = survey(stage)
        if not teams:
            continue
        enemies = teams["enemy"]
        n_had = sum(had.values())
        total.update({"soldiers": sum(teams.values()), "enemies": enemies, "had": n_had, "armed": sum(armed.values())})
        had_text = ", ".join(f"slot {s} {k} {n}" for (s, k), n in sorted(had.items())) or "none"
        armed_text = ", ".join(f"slot {s} {n}" for s, n in sorted(armed.items())) or "none"
        print(f"{stage}: {sum(teams.values())} soldiers ({', '.join(f'{n} {t}' for t, n in sorted(teams.items()))})")
        print(f"    enemies with a grenade already: {n_had} ({had_text})")
        print(f"    enemies Rewritten arms: {sum(armed.values())} ({armed_text})")
    print(f"total: {total['soldiers']} soldiers, {total['enemies']} enemies, {total['had']} had a grenade, "
          f"{total['armed']} armed by Rewritten")


if __name__ == "__main__":
    main()
