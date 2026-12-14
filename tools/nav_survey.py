#!/usr/bin/env python3
"""Surveys each stage's AI navigation data, for GP9's squad AI
(docs/port/squad-ai-plan.md): the A* path nodes and their pockets (pieces
with no links between them), the cover points, and the soldiers.

    tools/nav_survey.py              one line per stage
    tools/nav_survey.py 2_3          one stage, with every pocket
    tools/nav_survey.py --json       every stage as JSON (for tools)

Read-only. The .bpd is little-endian on the disc. Path nodes are
BPDPathFindingNode records of 0x18 bytes at the header's path node offset
(FrontlineDecompiled/include/game/PathNode.h): position at 0x0, link count at
0x10, and at 0x14 the file offset of the linked nodes' s16 indices
(CPathNodeList fixes it up at load). Cover points are waypoint records (type
5) whose kind (word 0x48) is COVERPOINT_CRC (AIFilter.cpp); their peek
flags (CPF_*, CoverPoint.h) are at 0x70 + 0x70.

"Pairs within 60" counts node pairs no further apart than the squad AI's
visibility range: what a node-to-node visibility cache would hold.
"""

import argparse
import json
import math
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import bpd  # noqa: E402

COVERPOINT_CRC = 0x9101C906
VIS_RANGE = 60.0
CELL = VIS_RANGE


def nodes_of(b):
    off, count = b.header["pathNodes"]
    d = b.d
    pos, links = [], []
    for i in range(count):
        o = off + i * 0x18
        pos.append(struct.unpack_from("<3f", d, o))
        n = d[o + 0x10]
        at = struct.unpack_from("<I", d, o + 0x14)[0]
        links.append([x for x in struct.unpack_from(f"<{n}h", d, at) if 0 <= x < count] if n else [])
    return pos, links


def pockets_of(links):
    n = len(links)
    pocket = [-1] * n
    sizes = []
    # Links can be one-way: treat them as both ways for pockets.
    both = [set(l) for l in links]
    for i, l in enumerate(links):
        for j in l:
            both[j].add(i)
    for i in range(n):
        if pocket[i] >= 0:
            continue
        stack, pocket[i], size = [i], len(sizes), 0
        while stack:
            x = stack.pop()
            size += 1
            for y in both[x]:
                if pocket[y] < 0:
                    pocket[y] = len(sizes)
                    stack.append(y)
        sizes.append(size)
    return pocket, sizes


def pairs_within(pos, r):
    grid = {}
    for i, p in enumerate(pos):
        grid.setdefault((int(p[0] // CELL), int(p[1] // CELL)), []).append(i)
    r2 = r * r
    count = 0
    for (cx, cy), members in grid.items():
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                other = grid.get((cx + dx, cy + dy))
                if not other:
                    continue
                for i in members:
                    pi = pos[i]
                    for j in other:
                        if j <= i:
                            continue
                        pj = pos[j]
                        if (pi[0] - pj[0]) ** 2 + (pi[1] - pj[1]) ** 2 + (pi[2] - pj[2]) ** 2 <= r2:
                            count += 1
    return count


def survey(disc, stage):
    b = bpd.load(disc, stage)
    pos, links = nodes_of(b)
    pocket, sizes = pockets_of(links)
    one_way = sum(1 for i, l in enumerate(links) for j in l if i not in links[j])
    cover = [r for r in b.records if r["typeName"] == "waypoint" and r["kindCRC_p5"] == COVERPOINT_CRC]
    cover_pockets = {}
    far_cover = 0
    for c in cover:
        cp = c["position"]
        best, bi = 1e30, -1
        for i, p in enumerate(pos):
            dd = (p[0] - cp[0]) ** 2 + (p[1] - cp[1]) ** 2 + (p[2] - cp[2]) ** 2
            if dd < best:
                best, bi = dd, i
        if bi < 0:
            continue
        if best > 5.0 ** 2:
            far_cover += 1
        cover_pockets[pocket[bi]] = cover_pockets.get(pocket[bi], 0) + 1
    soldiers = [r for r in b.records if r["typeName"] == "soldier"]
    teams = {1: 0, 2: 0}
    for s in soldiers:
        teams[s["team_p4"]] = teams.get(s["team_p4"], 0) + 1
    order = sorted(range(len(sizes)), key=lambda k: -sizes[k])
    return {
        "stage": stage,
        "nodes": len(pos),
        "links": sum(len(l) for l in links),
        "oneWayLinks": one_way,
        "pockets": [{"nodes": sizes[k], "cover": cover_pockets.get(k, 0)} for k in order],
        "coverPoints": len(cover),
        "coverFarFromNodes": far_cover,
        "pairsWithin60": pairs_within(pos, VIS_RANGE),
        "enemies": teams.get(2, 0),
        "allies": teams.get(1, 0),
    }


def line(s):
    p = s["pockets"]
    big = ",".join(str(x["nodes"]) for x in p[:4])
    deg = s["links"] / s["nodes"] if s["nodes"] else 0
    return (f"{s['stage']:5} nodes {s['nodes']:5} deg {deg:4.1f} pockets {len(p):3} (biggest {big:22}) "
            f"cover {s['coverPoints']:4} (far {s['coverFarFromNodes']:3}) pairs<60 {s['pairsWithin60']:8} "
            f"enemies {s['enemies']:3} allies {s['allies']:2}")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("stage", nargs="?")
    ap.add_argument("--disc", default=str(bpd.DEFAULT_DISC))
    ap.add_argument("--json", action="store_true")
    a = ap.parse_args()
    stages = [a.stage] if a.stage else list(bpd.all_stages(a.disc))
    results = [survey(a.disc, st) for st in stages]
    if a.json:
        json.dump(results, sys.stdout, indent=1)
        print()
        return
    for s in results:
        print(line(s))
        if a.stage:
            for k, p in enumerate(s["pockets"]):
                print(f"  pocket {k:3}: {p['nodes']:5} nodes, {p['cover']:4} cover points")
    if not a.stage:
        pairs = max(s["pairsWithin60"] for s in results)
        print(f"largest visibility cache: {pairs} pairs, {pairs * 2 / 8 / 1024:.0f} KB at 2 bits a pair")


if __name__ == "__main__":
    main()
