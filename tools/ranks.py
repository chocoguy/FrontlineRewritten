#!/usr/bin/env python3
"""Enemy ranks: what content/levels/ranks.json gives each stage's soldiers.

    tools/ranks.py survey                 every stage: ranks, look and gun changes,
                                          what would need importing
    tools/ranks.py survey 2_2             one stage, with every soldier
        [--soldiers]                      every soldier on a whole-disc survey too
        [--json]                          the assignment as JSON (for checking the game's)
        [--uniformed-workers soldier|contractor]
                                          override assign.uniformedWorkers (to compare)
    tools/ranks.py compare LOG            checks a game log made with FRONTLINE_RANK_TRACE=1
                                          against this tool's choices, soldier by soldier;
                                          exit 1 on a difference
    tools/ranks.py borrow [STAGE] [-v]    the looks each stage borrows from other stages
        [--write]                         (re)writes ranks.json's "borrow" block from the rules
    tools/ranks.py check                  validates ranks.json (its "borrow" block current) and
                                          the overlays' "ranks" blocks against the disc; exit 1
                                          on a problem
        [--rules FILE]                    another ranks.json (default: $FRONTLINE_OVERLAYS,
                                          then content/levels)

Stages are disc folders (6_2 is D-Day's second stage). The five ranks:
contractor, grunt (lower enlisted), guard, nco, officer. The rules, in order:

1. Only enemies (team 2) whose kind is a character record of the stage. Tank
   and car crews (no character look) are left out.
2. Story and scene characters (assign.keepScripts, matched anywhere in the
   behaviour script's name), and dress "special" or "offduty", keep their look
   and guns. They still get a rank (officer by assign.officerScripts or an
   officer look, contractor by worker or civilian dress, else guard).
3. Worker and civilian dress: contractor.
4. Groups are the designers' category-1 group ids (bpd groups); areas are
   groups whose middles are within assign.areaJoin of a seed group's middle,
   seeds taken largest first. An area of assign.officerMin or more gets one
   officer: a soldier with an officer cap first, else a Roamer of its
   largest group, else anyone in it.
5. An area with assign.ncoMin or more other fighters (guards included) gets
   round(n / assign.ncoPer) NCOs (at least one), spread over its groups
   (groups without one first, larger first): Roamers before guards, looks
   that fit an NCO first.
6. Other Roamers (the AI's test: the script starts with "Soldier" and
   contains "_Roamer") are grunts; everyone else is a guard.

assign.uniformedWorkers "soldier" (the user's choice, 2026-12-20) makes
overalls under a service cap (Luftwaffe ground crew, Kriegsmarine mechanics)
lower enlisted: grunts (guards if their script holds a spot), never NCOs or
officers, keeping their overalls and exactly the disc's guns (no grenade
added). They still count towards their area's leaders. "contractor" makes
every worker a contractor.

Looks are only those on assign.skeleton (Soldier.skl: another skeleton lacks
the soldiers' animation states, and crashes their scripts). A soldier keeps
his disc look if it fits his rank (the rank's "looks" list of dress:headgear,
and the stage's branches); otherwise he gets a look for the rank's first
dress:headgear the stage has one for, from its own character records and
those it borrows for the rank, preferring his own uniform in his own branch,
then his branch, then his uniform. A rank's "civvies" makes its share
(percent) of soldiers whose disc look fits and is one of its "from" looks
wear one of its civilian "looks" (on one of its "bodies") instead, or keep
the disc's if there's none. With none for the rank at all, he keeps the disc
look.

On a stage in "helmets" (the front line: D-Day) a field uniform with a helmet
fits every rank but contractor, and is the only new look handed out: NCOs and
officers keep their helmets, and only those the disc dresses in a cap that
fits their rank wear one.

Borrowing ("borrow" block, written by `borrow --write`; the game imports
exactly what it lists): a soldier needing a new look whose stage has none of
the rank's "borrow" dress:headgear (its whole "looks" list without one) in his
branch, or a civvies soldier whose stage has no civilian look, is a need.
Donor stages are picked greedily, up to assign.donorBudget, by soldiers
helped, then needs met, then the same mission, then disc order; each need
gets up to assign.borrowPerNeed (and no more than its soldiers) of the best
looks they have, as whole soldier records (each donor's .tpk loads, about
0.6 MB). A need no donor meets falls back to the rank's whole list, then any
branch, and is dropped where the stage has such a lesser look itself.
Borrowed soldiers keep the stage's own voice. Looks on an assign.neverHandOut
body (BM14, an apron) are never handed out or borrowed; a rank's "avoid"
bodies never fit it, so a leader the disc dresses in one gets a new look. Guns, by the rank's "guns":
"handgun" (a handgun only: the disc's, else "primary"), "only" (just
"primary"), "long" (the disc's long gun, else one drawn from
guns.longWeights among the models the stage has; the disc's if it has none),
"keep". "grenade": the first of guns.grenade the stage has goes in the first
free gun slot (0x9C, then 0xA0); none if it has none; a rank without one
loses any. The game imports a rank's "primary" where the stage lacks it. A gun
in a guns.animationChecks entry is only handed out where the stage's
animation file (DATA/emt_<stage>.emt) has the entry's state: without it the
holder's script crashes. A handgun rank that can't have one keeps the disc's
guns (less any grenade).

Every choice is seeded by crc32("<stage>:<soldier>:<what>"), where the
soldier is "r<record index>" or "c<n>" for the overlay's clone n (counting
every clone edit, as NativeOverlayCloneOrdinal does), so the game
makes the same choices. An overlay's own set of a soldier's kind (0x48) or
guns (0x98, 0x9C, 0xA0) wins over the rank's. An overlay's "ranks" block,
{"records": [{"record" | "clone": n, "class": "...", "at": [...],
"rank": "officer"}], "branches": ["ss"]}, sets ranks by hand and replaces
the stage's branches.
"""

import argparse
import collections
import json
import math
import os
import sys
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import bpd as B  # noqa: E402
import assets as A  # noqa: E402

RANKS = ("contractor", "grunt", "guard", "nco", "officer")
DRESSES = ("field", "officer", "worker", "civilian", "offduty", "special", "allied")
HEADGEAR = ("helmet", "sidecap", "fieldcap", "officercap", "worker", "civhat", "bare", "allied")
BRANCHES = ("army", "ss", "air", "navy", "special")
GUN_RULES = ("handgun", "only", "long", "keep")
KIND_WORD = 0x48
GUN_WORDS = (0x98, 0x9C, 0xA0)
TEAM_WORD = 0x35
NO_WEAPON = 0xFB9630C9
HELMET_LOOK = ("field", "helmet")
AT_TOLERANCE = 0.01
FORMAT = "frontline-ranks"


# --- the rules ---------------------------------------------------------------------------

def content_folders():
    return [f for f in (os.environ.get("FRONTLINE_OVERLAYS"), str(A.CONTENT_LEVELS)) if f]


def find_content(name, explicit=None):
    if explicit:
        return Path(explicit)
    for folder in content_folders():
        p = Path(folder) / name
        if p.exists():
            return p
    return None


class Rules:
    def __init__(self, path):
        self.path = path
        self.root = json.loads(Path(path).read_text())
        r = self.root
        self.stages = r.get("stages", {})
        self.helmets = r.get("helmets", [])  # stages where a new look always has a helmet
        self.dress_table = r.get("dress", {})
        self.headgear_rules = r.get("headgear", [])
        self.branch_rules = r.get("branches", [])
        self.uniform_branches = {k.lower(): v for k, v in r.get("uniformBranches", {}).items()}
        self.ranks = r.get("ranks", {})
        self.guns = r.get("guns", {})
        a = r.get("assign", {})
        self.area_join = float(a.get("areaJoin", 40))
        self.officer_min = int(a.get("officerMin", 6))
        self.nco_min = int(a.get("ncoMin", 3))
        self.nco_per = float(a.get("ncoPer", 4.5))
        self.keep_scripts = a.get("keepScripts", [])
        self.officer_scripts = a.get("officerScripts", [])
        self.uniformed_workers = a.get("uniformedWorkers", "contractor")
        self.skeleton = a.get("skeleton", "Soldier.skl")
        self.donor_budget = int(a.get("donorBudget", 2))
        self.borrow_per_need = int(a.get("borrowPerNeed", 4))
        self.borrow = r.get("borrow", {})
        self.never_hand_out = {b.lower() for b in a.get("neverHandOut", [])}
        self.handguns = set(self.guns.get("handgun", []))
        self.long_guns = set(self.guns.get("long", []))
        self.grenades = list(self.guns.get("grenade", []))
        self.long_weights = {int(k): float(v) for k, v in self.guns.get("longWeights", {}).items()}
        self.animation_checks = [(int(c["state"]), set(c.get("guns", []))) for c in self.guns.get("animationChecks", [])]
        self._dress = {k.lower(): v for k, v in self.dress_table.items()}

    def dress(self, body, uniform):
        """The dress of a body (.dmf) and uniform texture: "BM16/BT10" over "BM16"."""
        b = Path(body).stem.lower() if body else ""
        u = (uniform or "").lower()
        return self._dress.get(f"{b}/{u}") or self._dress.get(b)

    def headgear_class(self, msh):
        name = A.headgear_name(msh) if msh else ""
        for pattern, cls in self.headgear_rules:
            if pattern.lower() in name.lower():
                return cls
        return "bare"

    def branch(self, uniform, msh):
        name = A.headgear_name(msh) if msh else ""
        for pattern, b in self.branch_rules:
            if pattern.lower() in name.lower():
                return b
        return self.uniform_branches.get((uniform or "").lower(), "any")

    def looks_of(self, rank):
        return [tuple(t.split(":")) for t in self.ranks.get(rank, {}).get("looks", [])]

    def avoids(self, rank, look):
        """Whether the rank's "avoid" bodies include the look's (it never fits the rank)."""
        stem = Path(look.body or "").stem.lower()
        return stem in {b.lower() for b in self.ranks.get(rank, {}).get("avoid", [])}

    def handed_out(self, look):
        """Whether the look may be given as a new look (its body isn't in assign.neverHandOut)."""
        return Path(look.body or "").stem.lower() not in self.never_hand_out

    def borrow_tiers(self, rank):
        """The rank's dress:headgear worth borrowing from another stage ("borrow"), or its
        whole "looks" list."""
        tiers = self.ranks.get(rank, {}).get("borrow")
        return [tuple(t.split(":")) for t in tiers] if tiers else self.looks_of(rank)

    def civvies(self, rank):
        """(share in percent, [dress:headgear], {body stems, lower case}, [dress:headgear
        worn before]) of the rank's "civvies", or None."""
        c = self.ranks.get(rank, {}).get("civvies")
        if not c:
            return None
        return (float(c.get("share", 0)), [tuple(t.split(":")) for t in c.get("looks", [])],
                {b.lower() for b in c.get("bodies", [])}, [tuple(t.split(":")) for t in c.get("from", [])])

    def keep_script(self, beh):
        return any(k.lower() in (beh or "").lower() for k in self.keep_scripts)

    def officer_script(self, beh):
        return any(k.lower() in (beh or "").lower() for k in self.officer_scripts)


def load_rules(explicit=None):
    path = find_content("ranks.json", explicit)
    if path is None:
        sys.exit("no ranks.json (content/levels/ranks.json, or $FRONTLINE_OVERLAYS)")
    return Rules(path)


# --- the disc and the overlay --------------------------------------------------------------

def seed(stage, key, what):
    return zlib.crc32(f"{stage}:{key}:{what}".encode("latin1"))


class Look:
    def __init__(self, rules, f):
        self.crc = A.u32s(f[14])
        self.skel = f[0] if isinstance(f[0], str) else ""
        self.body = f[1] if isinstance(f[1], str) else None
        self.uniform = f[2] if isinstance(f[2], str) else None
        self.face = f[4] if isinstance(f[4], str) else None
        self.headgear = f[7] if isinstance(f[7], str) else None
        self.dress = rules.dress(self.body, self.uniform)
        self.hg = rules.headgear_class(self.headgear)
        self.branch = rules.branch(self.uniform, self.headgear)

    @property
    def outfit(self):
        return (Path(self.body).stem if self.body else "?", self.uniform or "-")

    def describe(self):
        b, u = self.outfit
        return f"{b}/{u} {A.headgear_name(self.headgear)}"


_weapons = None


def weapons():
    global _weapons
    if _weapons is None:
        _weapons = A.Weapons()
        _weapons.by_crc = {A.u32s(e["crc"]): t for t, e in _weapons.table.items()}
    return _weapons


def gun_type(crc):
    if not crc or A.u32s(crc) == NO_WEAPON:
        return None
    return weapons().by_crc.get(A.u32s(crc), "?")


def gun_name(t):
    if t is None:
        return "-"
    if t == "?":
        return "?"
    return weapons().names[t]


def model_of(t):
    m = weapons().table[t]["model"]
    return m if m and m.upper() not in ("NOTUSED", "NOTNUSED") else None


class Soldier:
    def __init__(self, key, index, r, beh, ordinal=None):
        self.key = key            # "r12", or "c0" for the first overlay clone
        self.index = index        # the record index (a clone's source)
        self.ordinal = ordinal
        self.cls = r["classCRC"]
        self.at = list(r["position"])
        self.position = list(r["position"])
        self.team = r["team_p4"]
        self.script = r["script"]
        self.beh = beh or ""
        self.kind = A.u32s(r["kindCRC_p5"])
        self.guns = [A.u32s(r.get(k) or 0) for k in ("p27", "p28", "p29")]
        self.groups = list(r["groups"])
        self.keep_look = False    # the overlay sets its kind
        self.keep_guns = False    # the overlay sets a gun
        self.hand_rank = None     # the overlay's "ranks" block
        self.notes = []

    @property
    def group1(self):
        g = [x & 0xFFFF for x in self.groups if x >> 16 == 1]
        return g[0] if g else None

    @property
    def roamer(self):
        return self.beh.startswith("Soldier") and "_Roamer" in self.beh


def read_overlay(stage):
    path = find_content(f"{stage}.json")
    if path is None:
        return None, None
    try:
        return path, json.loads(path.read_text())
    except (OSError, ValueError) as e:
        return path, {"_error": str(e)}


def parse_class(v):
    if isinstance(v, str):
        try:
            return int(v, 16)
        except ValueError:
            return None
    return v if isinstance(v, int) else None


def edit_matches(e, r, problems, where):
    cls = parse_class(e.get("class"))
    at = e.get("at")
    if cls != r["classCRC"]:
        problems.append(f"{where}: class {e.get('class')} isn't record {r['index']}'s ({r['classCRC']:08X})")
        return False
    if not isinstance(at, list) or len(at) != 3 or any(abs(a - b) > AT_TOLERANCE for a, b in zip(at, r["position"])):
        problems.append(f"{where}: \"at\" isn't record {r['index']}'s position")
        return False
    return True


def apply_sets(s, sets):
    for st in sets or []:
        try:
            off = int(st["offset"], 0) if isinstance(st["offset"], str) else int(st["offset"])
            val = A.u32s(int(st["value"]))
        except (KeyError, ValueError, TypeError):
            continue
        if off == KIND_WORD:
            s.kind = val
            s.keep_look = True
        elif off in GUN_WORDS:
            s.guns[GUN_WORDS.index(off)] = val
            s.keep_guns = True
        elif off == TEAM_WORD:
            s.team = val & 0xFF


def stage_soldiers(stage, problems):
    """(soldiers after the overlay's edits and clones, the overlay's branches or None)."""
    bp = B.load(B.DEFAULT_DISC, stage)
    records = bp.records
    by_index = {r["index"]: r for r in records}

    def beh_of(r):
        return B.cstr_at(bp.d, r["offset"] + r["ptr4C"]) if r.get("ptr4C") else ""

    soldiers = {}
    for r in records:
        if r["typeName"] == "soldier":
            soldiers[r["index"]] = Soldier(f"r{r['index']}", r["index"], r, beh_of(r))
    clones = []
    ordinal = 0  # every clone edit counts, skipped and deleted ones too (NativeOverlayCloneOrdinal)
    path, overlay = read_overlay(stage)
    branches = None
    if overlay is not None:
        if "_error" in overlay:
            problems.append(f"{path}: {overlay['_error']}")
            overlay = {}
        for n, e in enumerate(overlay.get("edits", []), 1):
            where = f"{path.name} edit {n}"
            if "clone" in e:
                this = ordinal
                ordinal += 1
                r = by_index.get(e["clone"])
                if e.get("delete") or r is None or not edit_matches(e, r, problems, where):
                    continue
                if r["typeName"] != "soldier":
                    continue
                c = Soldier(f"c{this}", r["index"], r, beh_of(r), ordinal=this)
                if isinstance(e.get("position"), list):
                    c.position = list(e["position"])
                apply_sets(c, e.get("set"))
                clones.append(c)
                continue
            r = by_index.get(e.get("record"))
            if r is None or r["typeName"] != "soldier":
                continue
            if not edit_matches(e, r, problems, where):
                continue
            s = soldiers[r["index"]]
            if e.get("delete"):
                del soldiers[r["index"]]
                continue
            if isinstance(e.get("position"), list):
                s.position = list(e["position"])
            apply_sets(s, e.get("set"))
        block = overlay.get("ranks")
        if isinstance(block, dict):
            if block.get("branches") is not None:
                branches = block["branches"]
            for n, e in enumerate(block.get("records", []), 1):
                where = f"{path.name} ranks record {n}"
                rank = e.get("rank")
                if rank not in RANKS:
                    problems.append(f"{where}: no rank \"{rank}\" ({', '.join(RANKS)})")
                    continue
                if "clone" in e:
                    match = [c for c in clones if c.ordinal == e["clone"]]
                    if not match:
                        problems.append(f"{where}: no clone {e['clone']}")
                        continue
                    match[0].hand_rank = rank
                    continue
                r = by_index.get(e.get("record"))
                if r is None or r["typeName"] != "soldier":
                    problems.append(f"{where}: record {e.get('record')} isn't a soldier")
                    continue
                if not edit_matches(e, r, problems, where):
                    continue
                if r["index"] in soldiers:
                    soldiers[r["index"]].hand_rank = rank
    return list(soldiers.values()) + clones, branches


# --- assignment ----------------------------------------------------------------------------

class Stage:
    """One stage's assignment."""

    def __init__(self, rules, name):
        self.rules = rules
        self.name = name
        self.problems = []
        self.disc = A.stage(name)
        self.looks = {}
        for f in self.disc.of_type(A.RES_SOLDIER):
            look = Look(rules, f)
            self.looks.setdefault(look.crc, look)
        everyone, overlay_branches = stage_soldiers(name, self.problems)
        self.branches = overlay_branches or rules.stages.get(name) or []
        self.helmets = name in rules.helmets
        self.skipped = collections.Counter()
        self.soldiers = []
        for s in everyone:
            if s.team != 2:
                continue
            look = self.looks.get(s.kind)
            if look is None:
                self.skipped["no character look (a vehicle)"] += 1
                continue
            if look.dress is None:
                self.problems.append(f"{s.key}: no dress for {look.describe()} (add its body to \"dress\")")
                self.skipped["no dress"] += 1
                continue
            if look.dress == "allied":
                self.skipped["allied dress"] += 1
                continue
            s.look = look
            self.soldiers.append(s)
        self.areas = []
        self.groups = {}
        self.assign_ranks()
        self.mark_civvies()
        self.borrowed = self.read_borrowed(rules.borrow.get(name, []))
        for s in self.soldiers:
            self.choose_look(s)
            self.choose_guns(s)

    # borrowed looks (the "borrow" block: tools/ranks.py borrow writes it)

    def read_borrowed(self, entries):
        """{crc: [look, {ranks}, donor]} for the stage's "borrow" entries."""
        out = {}
        for e in entries:
            where = f"borrow {self.name}: {e.get('from')}:{e.get('crc')}"
            if e.get("rank") not in RANKS:
                self.problems.append(f"{where}: no rank \"{e.get('rank')}\"")
                continue
            try:
                donor = A.stage(e["from"])
                crc = int(e["crc"], 16)
            except (KeyError, SystemExit, ValueError, TypeError):
                self.problems.append(f"{where}: needs a stage \"from\" and a record \"crc\"")
                continue
            found = donor.find(crc)
            if found is None or found[0] != A.RES_SOLDIER:
                self.problems.append(f"{where}: no soldier record")
                continue
            if crc in self.looks:
                self.problems.append(f"{where}: the stage has that record itself")
                continue
            look = Look(self.rules, found[1])
            look.donor = e["from"]
            out.setdefault(crc, [look, set(), e["from"]])[1].add(e["rank"])
        return out

    def pool(self, rank):
        """The looks a rank may be given: the stage's own, then those borrowed for it."""
        return list(self.looks.values()) + [lk for lk, ranks, _ in self.borrowed.values() if rank in ranks]

    def mark_civvies(self):
        """Soldiers of a rank with "civvies" whose disc look fits it and is one of its
        "from" looks wear civilian clothes instead share percent of the time."""
        for s in self.soldiers:
            s.civvies = False
            c = self.rules.civvies(s.rank)
            if (c is None or s.keep or s.keep_look or not self.soldier_skeleton(s.look)
                    or (s.look.dress, s.look.hg) not in c[3] or not self.fits(s.rank, s.look)):
                continue
            s.civvies = seed(self.name, s.key, "civvies") % 100 < c[0]

    def look_matches(self, lk, tier, branch=None, bodies=None):
        """Whether `lk` is dress:headgear `tier`, may be worn here, and, when given, is of
        `branch` and one of `bodies`."""
        return ((lk.dress, lk.hg) == tier and self.branch_ok(lk) and self.soldier_skeleton(lk)
                and self.rules.handed_out(lk)
                and (branch is None or lk.branch == branch)
                and (bodies is None or Path(lk.body or "").stem.lower() in bodies))

    def needs(self):
        """{(rank, branch, tiers, bodies): soldiers}: what soldiers needing a new look want
        and the stage itself lacks (branch None: any of the stage's)."""
        out = collections.Counter()
        for s in self.soldiers:
            if s.keep or s.keep_look or not self.soldier_skeleton(s.look):
                continue
            if s.civvies:
                _, tiers, bodies, _ = self.rules.civvies(s.rank)
                branch = None
            elif self.fits(s.rank, s.look):
                continue
            else:
                tiers, bodies = self.tiers(s.rank, self.rules.borrow_tiers(s.rank)), None
                branch = s.look.branch if s.look.branch in self.branches else None
            fz = frozenset(bodies) if bodies else None
            if not any(self.look_matches(lk, t, branch, bodies) for lk in self.looks.values() for t in tiers):
                out[(s.rank, branch, tuple(tiers), fz)] += 1
        return out

    def plan_borrow(self):
        """The "borrow" entries the rules give this stage: donors picked greedily (the most
        soldiers helped, then needs, then the same mission, then disc order) up to
        assign.donorBudget, and for each need up to assign.borrowPerNeed looks of its best
        tier from them."""
        needs = self.needs()
        if not needs:
            return [], []
        names = [n for n in stage_names(None) if n != self.name]
        donor_looks = {}
        for d in names:
            seen = {}
            for f in A.stage(d).of_type(A.RES_SOLDIER):
                lk = Look(self.rules, f)
                if lk.crc not in self.looks:
                    seen.setdefault(lk.crc, lk)
            donor_looks[d] = list(seen.values())

        def covers(d, need):
            rank, branch, tiers, bodies = need
            return any(self.look_matches(lk, t, branch, bodies) for lk in donor_looks[d] for t in tiers)

        # A need no donor meets falls back to the rank's whole list, then to any branch;
        # it goes once the stage itself meets the fallback.
        wanted = {}
        for need, n in needs.items():
            rank, branch, tiers, bodies = need
            full = tuple(self.tiers(rank, self.rules.looks_of(rank))) if bodies is None else tiers
            for b, t in ((branch, tiers), (branch, full), (None, tiers), (None, full)):
                if (b, t) != (branch, tiers) and any(self.look_matches(lk, x, b, bodies)
                                                     for lk in self.looks.values() for x in t):
                    need = None  # the stage has a lesser look: keep to it
                    break
                if any(covers(d, (rank, b, t, bodies)) for d in names):
                    need = (rank, b, t, bodies)
                    break
            if need is not None:
                wanted[need] = wanted.get(need, 0) + n
        cover = {d: {need for need in wanted if covers(d, need)} for d in names}
        chosen, left = [], set(wanted)
        while len(chosen) < self.rules.donor_budget and left:
            best = max((d for d in names if d not in chosen),
                       key=lambda d: (sum(wanted[x] for x in cover[d] & left), len(cover[d] & left),
                                      d.split("_")[0] == self.name.split("_")[0], -names.index(d)))
            if not cover[best] & left:
                break
            chosen.append(best)
            left -= cover[best]
        entries = {}
        for need in sorted(wanted, key=lambda x: (RANKS.index(x[0]), x[1] or "", x[2], sorted(x[3] or ()))):
            rank, branch, tiers, bodies = need
            for t in tiers:
                looks = {}
                for i, d in enumerate(chosen):
                    for lk in donor_looks[d]:
                        if self.look_matches(lk, t, branch, bodies) and lk.crc not in looks:
                            looks[lk.crc] = (i, lk.crc, d)
                if looks:
                    for _, crc, d in sorted(looks.values())[:min(self.rules.borrow_per_need, wanted[need])]:
                        entries.setdefault((rank, crc), d)
                    break
        out = [{"rank": rank, "from": d, "crc": f"{crc:08X}"}
               for (rank, crc), d in sorted(entries.items(), key=lambda x: (RANKS.index(x[0][0]), x[1], x[0][1]))]
        return out, sorted(left, key=str)

    # ranks

    def branch_ok(self, look):
        return look.branch in ("any", "special") or look.branch in self.branches

    def soldier_skeleton(self, look):
        """Looks on another skeleton (BM37_20L's Human.skl) lack the soldiers' animation
        states: never handed out, and a soldier wearing one keeps it."""
        return look.skel.lower() == self.rules.skeleton.lower()

    def uniformed_worker(self, look):
        """Overalls under a service cap (ground crew, U-boat mechanics): lower enlisted
        when assign.uniformedWorkers is "soldier"."""
        return (self.rules.uniformed_workers == "soldier" and look.dress == "worker"
                and look.hg in ("sidecap", "fieldcap"))

    def tiers(self, rank, tiers):
        """The dress:headgear a new look for the rank may be: `tiers`, or a helmet only on
        a stage in "helmets"."""
        return [HELMET_LOOK] if self.helmets and rank != "contractor" else tiers

    def fits(self, rank, look):
        if self.rules.avoids(rank, look):
            return False
        if self.helmets and rank != "contractor" and (look.dress, look.hg) == HELMET_LOOK:
            return self.branch_ok(look)
        if self.uniformed_worker(look) and rank in ("grunt", "guard", "nco"):
            return self.branch_ok(look)
        return (look.dress, look.hg) in self.rules.looks_of(rank) and self.branch_ok(look)

    def assign_ranks(self):
        rules = self.rules
        free = []
        for s in self.soldiers:
            s.keep = rules.keep_script(s.beh) or s.look.dress in ("special", "offduty")
            s.fixed = False  # a rank leaders aren't picked from (uniformed workers)
            if s.keep:
                if rules.officer_script(s.beh) or s.look.dress in ("officer", "special") or s.look.hg == "officercap":
                    s.rank = "officer"
                elif s.look.dress in ("worker", "civilian"):
                    s.rank = "contractor"
                else:
                    s.rank = "guard"
                s.why = "kept (story or scene character)"
            elif s.look.dress in ("worker", "civilian") and not self.uniformed_worker(s.look):
                s.rank = "contractor"
                s.why = f"{s.look.dress} dress"
            elif self.uniformed_worker(s.look):
                s.rank = "grunt" if s.roamer else "guard"
                s.why = "uniformed worker (lower enlisted, the disc's guns)"
                s.fixed = True
                free.append(s)
            else:
                s.rank = None
                free.append(s)
            if s.hand_rank:
                s.rank = s.hand_rank
                s.why = "set in the overlay"
        # Groups: the designers' category-1 groups (a soldier without one is his own).
        # A group's number: its category-1 id, or 65536 + the soldier's place in the list.
        groups = collections.defaultdict(list)
        place = {id(s): i for i, s in enumerate(self.soldiers)}
        for s in free:
            groups[s.group1 if s.group1 is not None else 65536 + place[id(s)]].append(s)
        self.groups = groups

        def middle(members):
            n = len(members)
            return [sum(m.position[i] for m in members) / n for i in range(3)]

        order = sorted(groups, key=lambda k: (-len(groups[k]), k))
        mids = {k: middle(groups[k]) for k in order}
        placed = set()
        for k in order:
            if k in placed:
                continue
            area = [k]
            placed.add(k)
            for o in order:
                if o not in placed and math.dist(mids[k], mids[o]) <= rules.area_join:
                    area.append(o)
                    placed.add(o)
            self.areas.append(area)
        for n, area in enumerate(self.areas):
            members = [s for k in area for s in groups[k]]
            for s in members:
                s.area = n
            if any(s.hand_rank == "officer" for s in members):
                continue
            if len(members) < rules.officer_min:
                continue
            open_ = [s for s in members if not s.hand_rank and not s.fixed]
            largest = groups[area[0]]
            pick = ([s for s in open_ if s.look.hg == "officercap"]
                    or [s for s in largest if s.roamer and s in open_]
                    or open_)
            if not pick:
                continue
            boss = min(pick, key=lambda s: (-len(groups[self.group_key(s)]), seed(self.name, s.key, "officer")))
            boss.rank = "officer"
            boss.why = f"area {n}'s officer ({len(members)} soldiers)"
        # NCOs: one per assign.ncoPer of an area's other fighters, spread over its groups
        # (groups without one first, larger first), Roamers before guards, NCO looks first.
        for n, area in enumerate(self.areas):
            members = [s for k in area for s in groups[k]]
            open_ = [s for s in members if s.rank is None]
            have = sum(1 for s in members if s.rank == "nco")
            fighters = len(open_) + have + sum(1 for s in members if s.fixed and not s.hand_rank)
            if fighters < rules.nco_min:
                continue
            want = max(1, round(fighters / rules.nco_per)) - have
            per_group = collections.Counter(self.group_key(s) for s in members if s.rank == "nco")
            for _ in range(max(0, want)):
                if not open_:
                    break
                s = min(open_, key=lambda s: (per_group[self.group_key(s)], -len(groups[self.group_key(s)]),
                                              not s.roamer, not self.fits("nco", s.look),
                                              seed(self.name, s.key, "nco")))
                s.rank = "nco"
                s.why = f"NCO in area {n} ({len(members)} soldiers)"
                per_group[self.group_key(s)] += 1
                open_.remove(s)
        for s in free:
            if s.rank is None:
                s.rank = "grunt" if s.roamer else "guard"
                s.why = "Roamer" if s.roamer else f"holds ({s.beh or 'no script'})"

    def group_key(self, s):
        for k, members in self.groups.items():
            if s in members:
                return k
        return None

    # looks

    def choose_look(self, s):
        s.new_look = s.look
        s.look_why = "kept"
        if s.keep:
            return
        if s.keep_look:
            s.look_why = "set in the overlay"
            return
        if not self.soldier_skeleton(s.look):
            s.look_why = "kept (another skeleton)"
            return
        if self.fits(s.rank, s.look) and not s.civvies:
            s.look_why = "fits"
            return
        tiers = [(t, None) for t in self.tiers(s.rank, self.rules.looks_of(s.rank))]
        if s.civvies:  # civilian clothes, else the disc's (which fit)
            _, civ, bodies, _ = self.rules.civvies(s.rank)
            tiers = [(t, bodies) for t in civ]
        pool = self.pool(s.rank)
        for tier, bodies in tiers:
            cands = [lk for lk in pool if self.look_matches(lk, tier, None, bodies)]
            if not cands:
                continue
            # His own uniform in his own branch, then his branch, then his uniform.
            mine = s.look.branch in self.branches
            for pick, why in (
                    ([lk for lk in cands if mine and lk.branch == s.look.branch and lk.outfit == s.look.outfit],
                     " (same uniform)"),
                    ([lk for lk in cands if mine and lk.branch == s.look.branch], " (same branch)"),
                    ([lk for lk in cands if lk.outfit == s.look.outfit], " (same uniform)"),
                    (cands, "")):
                if pick:
                    cands = pick
                    break
            cands = sorted(cands, key=lambda lk: lk.crc)
            s.new_look = cands[seed(self.name, s.key, "look") % len(cands)]
            donor = getattr(s.new_look, "donor", None)
            s.look_why = f"{tier[0]}:{tier[1]}{why}" + (f" from {donor}" if donor else "")
            return
        if s.civvies:
            s.look_why = "fits (no civvies here)"
            return
        s.look_why = "MISSING: no look for the rank here"

    # guns

    def has_model(self, t):
        m = model_of(t) if isinstance(t, int) else None
        return m is not None and self.disc.has(m)

    def animated(self, t):
        """Whether the stage's animation file has the states a holder of gun `t` plays
        (guns.animationChecks): a gun without them crashes its holder's script."""
        if not hasattr(self, "_anim_states"):
            self._anim_states = A.emt_states(self.name)[2]
        return all(state in self._anim_states for state, guns in self.rules.animation_checks if t in guns)

    def grenade_type(self):
        """The first of guns.grenade the stage has a model for, or None (no grenade)."""
        for t in self.rules.grenades:
            if self.has_model(t):
                return t
        return None

    def choose_guns(self, s):
        rules = self.rules
        before = [gun_type(c) for c in s.guns]
        s.old_guns = before
        s.new_guns = list(before)
        if s.keep or s.keep_guns or (s.fixed and not s.hand_rank):
            return
        rule = rules.ranks.get(s.rank, {})
        how = rule.get("guns", "keep")
        primary = rule.get("primary")
        grenade_types = set(rules.grenades)
        guns = list(before)
        if how == "handgun":
            hand = next((t for t in guns if t in rules.handguns and self.animated(t)), None)
            if hand is None and self.animated(primary):
                hand = primary
            if hand is not None:
                guns = [hand, None, None]
        elif how == "only":
            if self.animated(primary):
                guns = [primary, None, None]
        elif how == "long":
            if guns[0] not in rules.long_guns:
                second = next((i for i in (1, 2) if guns[i] in rules.long_guns), None)
                if second is not None:
                    guns[0], guns[second] = guns[second], None
                else:
                    drawn = self.draw_long(s)
                    if drawn is not None:
                        guns[0] = drawn
        if rule.get("grenade"):
            if not any(t in grenade_types for t in guns):
                g = self.grenade_type()
                slot = next((i for i in (1, 2) if guns[i] is None), None)
                if g is not None and slot is not None:
                    guns[slot] = g
        else:
            guns = [None if t in grenade_types else t for t in guns]
            if guns[0] is None:
                guns[0] = primary if self.animated(primary) else before[0]
        s.new_guns = guns

    def draw_long(self, s):
        """A long gun from guns.longWeights among the models the stage has, or None (keep)."""
        weights = {t: w for t, w in sorted(self.rules.long_weights.items())
                   if self.has_model(t) and self.animated(t)}
        if not weights:
            return None
        total = sum(weights.values())
        x = (seed(self.name, s.key, "gun") % 10000) / 10000.0 * total
        for t, w in weights.items():
            x -= w
            if x < 0:
                return t
        return next(reversed(weights))

    # what it adds up to

    def imports(self):
        """{weapon type: donor stage} for chosen guns whose model the stage lacks."""
        out = {}
        for s in self.soldiers:
            for t, was in zip(s.new_guns, s.old_guns):
                if t == was:
                    continue  # the disc's or the overlay's (an overlay imports its own)
                if isinstance(t, int) and t not in out and not self.has_model(t) and model_of(t):
                    donors = [n for n, st in A.stages().items()
                              if A.single_player(n) and st.has(model_of(t))]
                    out[t] = donors[0] if donors else None
        return out


# --- commands --------------------------------------------------------------------------------

def guns_text(guns):
    return "+".join(gun_name(t) for t in guns if t is not None) or "-"


def stage_names(only):
    names = [n for n in A.stages() if A.single_player(n)]
    if only:
        if only not in names:
            sys.exit(f"{only}: no such single-player stage (stages are disc folders such as 2_2)")
        return [only]
    return names


def soldier_json(s):
    return {
        "soldier": s.key, "record": s.index, "rank": s.rank, "why": s.why, "keep": s.keep,
        "roamer": s.roamer, "script": s.beh, "area": getattr(s, "area", None),
        "kind": f"{s.look.crc:08X}", "newKind": f"{s.new_look.crc:08X}", "look": s.look_why,
        "guns": [t if isinstance(t, int) else None for t in s.old_guns],
        "newGuns": [t if isinstance(t, int) else None for t in s.new_guns],
    }


def cmd_survey(args):
    rules = load_rules(args.rules)
    if args.uniformed_workers:
        rules.uniformed_workers = args.uniformed_workers
    totals = collections.Counter()
    out = {}
    problems = []
    for name in stage_names(args.stage):
        st = Stage(rules, name)
        problems += [f"{name}: {p}" for p in st.problems]
        counts = collections.Counter(s.rank for s in st.soldiers)
        kept = sum(1 for s in st.soldiers if s.keep)
        changed_looks = sum(1 for s in st.soldiers if s.new_look is not s.look)
        missing = collections.Counter(s.rank for s in st.soldiers if s.look_why.startswith("MISSING"))
        changed_guns = sum(1 for s in st.soldiers if s.new_guns != s.old_guns)
        imports = st.imports()
        totals.update(counts)
        totals["kept"] += kept
        totals["looks changed"] += changed_looks
        totals["looks missing"] += sum(missing.values())
        totals["guns changed"] += changed_guns
        totals["gun imports"] += len(imports)
        if args.json:
            out[name] = {"branches": st.branches, "soldiers": [soldier_json(s) for s in st.soldiers],
                         "imports": {str(t): d for t, d in imports.items()}}
            continue
        officer_areas = sum(1 for a in st.areas if any(s.rank == "officer" and not s.keep
                                                        for k in a for s in st.groups[k]))
        nco_groups = sum(1 for m in st.groups.values() if any(s.rank == "nco" for s in m))
        print(f"{name} ({', '.join(st.branches) or 'no branch'}): {len(st.soldiers)} enemies: "
              + ", ".join(f"{r} {counts[r]}" for r in RANKS) + f"; {kept} kept as they are")
        worn = collections.Counter(s.new_look.donor for s in st.soldiers if getattr(s.new_look, "donor", None))
        print(f"    looks: {changed_looks} changed"
              + (f"; {sum(worn.values())} borrowed (" + ", ".join(f"{n} from {d}" for d, n in sorted(worn.items()))
                 + f"; {len(st.borrowed)} records)" if worn else "")
              + (f"; no look here for: " + ", ".join(f"{r} ({n})" for r, n in missing.items()) if missing else ""))
        print(f"    guns: {changed_guns} changed"
              + (f"; imports: " + ", ".join(f"{gun_name(t)} (type {t}) from {d or 'NOWHERE'}"
                                          for t, d in sorted(imports.items())) if imports else ""))
        print(f"    groups {len(st.groups)} ({nco_groups} with an NCO), areas {len(st.areas)} "
              f"({officer_areas} with an officer)"
              + (f"; left out: " + ", ".join(f"{n} {why}" for why, n in st.skipped.items()) if st.skipped else ""))
        if args.soldiers or args.stage:
            for s in sorted(st.soldiers, key=lambda s: (getattr(s, "area", 99), str(st.group_key(s)), s.key)):
                look = (s.look.describe() if s.new_look is s.look
                        else f"{s.look.describe()} -> {s.new_look.describe()}")
                guns = (guns_text(s.old_guns) if s.new_guns == s.old_guns
                        else f"{guns_text(s.old_guns)} -> {guns_text(s.new_guns)}")
                area = getattr(s, "area", None)
                print(f"      {s.key:>5} area {'-' if area is None else area:>2} {s.rank:10s} {s.beh[:28]:28s} "
                      f"{look}  [{s.look_why}]  {guns}")
    if args.json:
        json.dump(out, sys.stdout, indent=1)
        print()
    else:
        if not args.stage:
            print("all: " + ", ".join(f"{r} {totals[r]}" for r in RANKS)
                  + f"; kept {totals['kept']}; looks changed {totals['looks changed']}, missing "
                  f"{totals['looks missing']}; guns changed {totals['guns changed']}; gun imports {totals['gun imports']}")
        for p in problems:
            print(f"problem: {p}")


def cmd_compare(args):
    """The game's [rank] lines (game/ai/enhanced/Ranks.cpp) against the survey."""
    rules = load_rules(args.rules)
    game = collections.defaultdict(dict)
    for line in Path(args.log).read_text(errors="replace").splitlines():
        parts = line.split()
        if len(parts) < 10 or parts[0] != "[rank]":
            continue
        _, stage, key, rank, _, kind, new_kind, _, guns, new_guns = parts[:10]

        def types(text):
            return [t if t >= 0 else None for t in (int(x) for x in text.split(","))]

        game[stage][key] = (rank, int(new_kind, 16), types(new_guns), int(kind, 16), types(guns))
    spawned = collections.defaultdict(dict)
    for line in Path(args.log).read_text(errors="replace").splitlines():
        parts = line.split()
        if len(parts) >= 6 and parts[0] == "[rank-spawn]":
            spawned[parts[1]][parts[2]] = (int(parts[4], 16), [t if t >= 0 else None for t in map(int, parts[6].split(","))])
    if not game:
        sys.exit(f"{args.log}: no [rank] lines (run the game with FRONTLINE_RANK_TRACE=1)")
    bad = 0
    for stage, soldiers in sorted(game.items()):
        st = Stage(rules, stage)
        mine = {s.key: s for s in st.soldiers}
        diffs = []
        for key in sorted(set(mine) | set(soldiers), key=lambda k: (k[0], int(k[1:]))):
            if key not in soldiers:
                diffs.append(f"{key}: only the tool has it ({mine[key].rank})")
                continue
            if key not in mine:
                diffs.append(f"{key}: only the game has it ({soldiers[key][0]})")
                continue
            s = mine[key]
            rank, new_kind, new_guns, kind, guns = soldiers[key]
            tool_guns = [t if isinstance(t, int) else None for t in s.new_guns]
            if (rank, new_kind, new_guns) != (s.rank, s.new_look.crc, tool_guns):
                diffs.append(f"{key}: game {rank} {new_kind:08X} {new_guns}, tool {s.rank} {s.new_look.crc:08X} "
                             f"{tool_guns} ({s.why})")
        # Spawned soldiers: made with the record's kind, holding its guns (a slot
        # the script or the original's own arming filled is left out: the grenade
        # GP13's NativeArmEnemyGrenade adds when it's on, a caught grenade in 3).
        spawn_bad = 0
        for key, (kind, held) in spawned.get(stage, {}).items():
            s = mine.get(key)
            if s is None:
                continue
            want = [t if isinstance(t, int) else None for t in s.new_guns]
            if kind != s.new_look.crc or any(w is not None and h != w for w, h in zip(want, held)):
                spawn_bad += 1
                diffs.append(f"{key} spawned as {kind:08X} holding {held}, tool {s.new_look.crc:08X} {want}")
        bad += len(diffs)
        print(f"{stage}: {len(soldiers)} soldiers in the game's log, {len(mine)} in the tool's survey, "
              f"{len(spawned.get(stage, {}))} spawned, {len(diffs)} difference(s)")
        for d in diffs:
            print(f"    {d}")
    return 1 if bad else 0


def cmd_borrow(args):
    """What each stage borrows from other stages; --write puts it in ranks.json."""
    rules = load_rules(args.rules)
    plan = {}
    for name in stage_names(args.stage):
        st = Stage(rules, name)
        entries, left = st.plan_borrow()
        if entries:
            plan[name] = entries
        donors = sorted({e["from"] for e in entries})
        counts = collections.Counter(e["rank"] for e in entries)
        print(f"{name}: " + (", ".join(f"{r} {n}" for r, n in counts.items()) + f" from {', '.join(donors)}"
                             if entries else "nothing")
              + (f"; no donor for: " + ", ".join(f"{r} {b or 'any branch'}" for r, b, _, _ in left) if left else ""))
        if args.verbose:
            for e in entries:
                lk = Look(rules, A.stage(e["from"]).find(int(e["crc"], 16))[1])
                print(f"    {e['rank']:10s} {e['from']}:{e['crc']} {lk.describe()} ({lk.branch})")
    if args.write:
        if args.stage:
            sys.exit("--write rewrites every stage's list: leave the stage out")
        write_borrow(rules.path, plan)
        print(f"wrote the borrow lists of {len(plan)} stages to {rules.path}")
    elif plan != {k: v for k, v in rules.borrow.items() if not args.stage or k == args.stage}:
        print("ranks.json's \"borrow\" block differs: tools/ranks.py borrow --write updates it")


def write_borrow(path, plan):
    """Replaces the "borrow" block (the file's last) with `plan`, one entry a line."""
    text = Path(path).read_text()
    at = text.find('\n  "borrow":')  # the top-level block (a rank has a "borrow" list too)
    at = at + 3 if at >= 0 else at
    if at < 0:
        sys.exit(f"{path}: no \"borrow\" block to replace")
    lines = []
    for name, entries in plan.items():
        rows = ",\n".join(f'      {{ "rank": "{e["rank"]}", "from": "{e["from"]}", "crc": "{e["crc"]}" }}'
                          for e in entries)
        lines.append(f'    "{name}": [\n{rows}\n    ]')
    block = '"borrow": {\n' + ",\n".join(lines) + "\n  }" if lines else '"borrow": {}'
    end = text.rfind("}")
    Path(path).write_text(text[:at] + block + "\n" + text[end:])
    json.loads(Path(path).read_text())


def cmd_check(args):
    rules = load_rules(args.rules)
    problems = []
    r = rules.root
    if r.get("format") != FORMAT or r.get("version") != 1:
        problems.append(f"\"format\" must be \"{FORMAT}\" and \"version\" 1")
    names = stage_names(None)
    for name, branches in rules.stages.items():
        if name not in names:
            problems.append(f"stages: no single-player stage {name}")
        for b in branches:
            if b not in BRANCHES:
                problems.append(f"stages {name}: no branch \"{b}\" ({', '.join(BRANCHES)})")
    for name in names:
        if name not in rules.stages:
            problems.append(f"stages: {name} has no branches")
    for name in rules.helmets:
        if name not in rules.stages:
            problems.append(f"helmets: {name} isn't in \"stages\"")
    for key, dress in rules.dress_table.items():
        if dress not in DRESSES:
            problems.append(f"dress {key}: no dress \"{dress}\" ({', '.join(DRESSES)})")
    for pattern, cls in rules.headgear_rules:
        if cls not in HEADGEAR:
            problems.append(f"headgear {pattern}: no class \"{cls}\"")
    for pattern, b in rules.branch_rules:
        if b not in BRANCHES:
            problems.append(f"branches {pattern}: no branch \"{b}\"")
    for u, b in rules.uniform_branches.items():
        if b not in BRANCHES:
            problems.append(f"uniformBranches {u}: no branch \"{b}\"")
    table = weapons().table
    for rank in RANKS:
        rule = rules.ranks.get(rank)
        if rule is None:
            problems.append(f"ranks: no \"{rank}\"")
            continue
        for t in rule.get("looks", []):
            parts = t.split(":")
            if len(parts) != 2 or parts[0] not in DRESSES or parts[1] not in HEADGEAR:
                problems.append(f"ranks {rank}: look \"{t}\" isn't dress:headgear")
        if rule.get("guns") not in GUN_RULES:
            problems.append(f"ranks {rank}: \"guns\" must be one of {', '.join(GUN_RULES)}")
        if rule.get("guns") in ("handgun", "only") and rule.get("primary") not in table:
            problems.append(f"ranks {rank}: \"primary\" must be a weapon type")
    for key in ("handgun", "long", "grenade"):
        for t in rules.guns.get(key, []):
            if t not in table:
                problems.append(f"guns {key}: no weapon type {t}")
    for t in rules.long_weights:
        if t not in rules.long_guns:
            problems.append(f"guns longWeights: type {t} isn't in \"long\"")
    for rank in RANKS:
        rule = rules.ranks.get(rank, {})
        for t in rule.get("borrow", []):
            if tuple(t.split(":")) not in rules.looks_of(rank):
                problems.append(f"ranks {rank}: borrow \"{t}\" isn't one of its looks")
        for key, v in rule.get("ai", {}).items():
            if key in ("move", "flank", "charge", "first", "boundLast", "behind"):
                ok = isinstance(v, bool)
            elif key in ("post", "aimScale", "reactScale"):
                ok = isinstance(v, (int, float)) and v >= 0
            else:
                ok = False
            if not ok:
                problems.append(f"ranks {rank}: ai \"{key}\" isn't one of the flags or numbers (see \"aiNote\")")
        c = rules.civvies(rank)
        if c is not None and not 0 <= c[0] <= 100:
            problems.append(f"ranks {rank}: civvies share must be 0-100")
    for name in rules.borrow:
        if name not in names:
            problems.append(f"borrow: no single-player stage {name}")
    # Every character look an enemy wears has a dress; the borrow lists are current.
    seen = set()
    for name in names:
        st = Stage(rules, name)
        problems += [f"{name}: {p}" for p in st.problems]
        for s in st.soldiers:
            seen.add(s.look.outfit)
        donors = {e.get("from") for e in rules.borrow.get(name, [])}
        if len(donors) > rules.donor_budget:
            problems.append(f"borrow {name}: {len(donors)} donor stages (assign.donorBudget is {rules.donor_budget})")
        if st.plan_borrow()[0] != rules.borrow.get(name, []):
            problems.append(f"borrow {name}: not what the rules give (tools/ranks.py borrow --write)")
    for p in problems:
        print(f"problem: {p}")
    print(f"ranks.json ({rules.path}): {len(problems)} problem(s); {len(seen)} enemy outfits classified")
    return 1 if problems else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("survey")
    p.add_argument("stage", nargs="?")
    p.add_argument("--soldiers", action="store_true")
    p.add_argument("--json", action="store_true")
    p.add_argument("--uniformed-workers", choices=("soldier", "contractor"))
    p.add_argument("--rules")
    p = sub.add_parser("compare")
    p.add_argument("log")
    p.add_argument("--rules")
    p = sub.add_parser("borrow")
    p.add_argument("stage", nargs="?")
    p.add_argument("--write", action="store_true")
    p.add_argument("--verbose", "-v", action="store_true")
    p.add_argument("--rules")
    p = sub.add_parser("check")
    p.add_argument("--rules")
    args = ap.parse_args()
    if args.cmd == "survey":
        cmd_survey(args)
    elif args.cmd == "borrow":
        cmd_borrow(args)
    elif args.cmd == "compare":
        sys.exit(cmd_compare(args))
    else:
        sys.exit(cmd_check(args))


if __name__ == "__main__":
    main()
