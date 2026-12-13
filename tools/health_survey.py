#!/usr/bin/env python3
"""Lists each stage's health pickups, from its .bpd (via tools/bpd.py).

    tools/health_survey.py             every stage: placed packs and health drops
    tools/health_survey.py 2_2 5_1     only those stages (disc folder names)

Placed packs are powerup records whose child script (record word 0x4C, the
script CreateChild gives the object it makes) is a Health class: their own
script (StartPowerup and its variants) creates the pack. Drops are soldiers
(word 0x90) and mechanics (word 0x74) whose dump ID is a health pack's CRC,
the ones CPlayerObject::OnCollision heals for. For Rewritten's regenerating
health (GP12, docs/port/regen-health-plan.md).
"""

import collections
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import bpd as B  # noqa: E402

HEALTH_DROPS = {0x598E4105: "H10", 0x72441AA1: "H10", 0x10EFEBA2: "H25", 0xF7BADDB9: "H50"}
DROP_WORD = {3: 0x90, 2: 0x74, 8: 0x74}  # soldier, mechanic, mechenvmod


def survey(stage):
    b = B.load(B.DEFAULT_DISC, stage)
    packs = collections.Counter()
    drops = collections.Counter()
    for r in b.records:
        child = B.cstr_at(b.d, r["offset"] + r["ptr4C"]) if r["ptr4C"] else None
        if child and child.lower().startswith(("health", "mphealth")):
            packs[(r["script"], child)] += 1
        word = DROP_WORD.get(r["type"])
        if word is not None and r["size"] >= word + 4:
            crc = struct.unpack_from("<I", b.d, r["offset"] + word)[0]
            if crc in HEALTH_DROPS:
                drops[(r["typeName"], HEALTH_DROPS[crc])] += 1
    return packs, drops


def main():
    stages = sys.argv[1:] or [f"{m}_{s}" for m in range(1, 8) for s in range(1, 5)]
    for stage in stages:
        try:
            packs, drops = survey(stage)
        except (SystemExit, FileNotFoundError):
            if sys.argv[1:]:
                raise
            continue
        print(f"{stage}: {sum(packs.values())} placed, {sum(drops.values())} drops")
        for (parent, child), n in sorted(packs.items()):
            print(f"    placed {n:3} {child} (by {parent})")
        for (kind, size), n in sorted(drops.items()):
            print(f"    drops  {n:3} {size} from a {kind}")


if __name__ == "__main__":
    main()
