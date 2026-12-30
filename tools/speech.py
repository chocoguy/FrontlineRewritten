#!/usr/bin/env python3
"""Speech: the disc's voice lines, and content/speech/lines.json.

    tools/speech.py catalog [STAGE...]    every line each stage's banks can say, written to
                                          build/speech/catalog.json, with a summary
        [--rerun]                         runs the game's catalog mode again even where
                                          build/speech/raw/<stage>.jsonl exists
        [--list]                          prints every subtitled line
    tools/speech.py check                 validates content/speech/lines.json against the
                                          catalog (sources exist, subtitles match, tags known),
                                          and the soldiers' own lines in the stages' overlays
                                          ("speech" in content/levels/<stage>.json: the soldier
                                          and the lines exist, an answer has its partner near);
                                          exit 1 on a problem
        [--lines FILE]
    tools/speech.py addresses             writes content/speech/addresses.json from the catalog:
                                          how the game says each tagged line (the runtime
                                          reads it beside lines.json; check says when it's stale)

How a line is addressed (found in S0/S1; docs/port/speech-plan.md):
- A stage's ScrBnk is AEMS event 7 {7, category, variant, ...}: the category
  picks a player table of the bank's module, the variant an entry of it, and
  the entry names a patch (a sample with its subtitle and lip-sync).
- A Load<n>.abk (bank id 4014) answers event 0xE (the sound tables' "alt"
  entries; a real table in few banks) and event 15 {15, category, variant,
  azimuth, distance, 0}, the soldiers' voice set: each category draws at random
  from a range of patches (1 pain, 2 death, 3 combat shout, 4 moving to cover,
  5 grenade, 6 suspicious, 7 melee, 8 alarm), the same in every Load bank of a
  stage.
Neither follows the patches' order in the file, so the game itself maps them:
the catalog mode (FRONTLINE_SPEECH_CATALOG, game/ai/enhanced/Speech.cpp)
starts every address in its stage and records the patch its player picked.
This tool runs it per stage (build/ninja's headless app), then reads each
patch offline: its subtitle (tag 0x14's SMUL chunk: 5 languages, optional
flag, color), length (tags 0x84 rate, 0x85 samples) and audio (tag 0x88's
offset into the sample data, or into the bank where it has none of its own;
DSP ADPCM, 8 bytes per 14 samples), so identical
audio in several stages becomes one line with several sources.

A line's id: <stage>:<bank>:<patch> of its first source (bank 0 is the ScrBnk,
n is Load<n>.abk). How it is said: "says" [event, category, variant] (one
patch each), or "pool" [15, category] (event 15 draws one of the category's
patches).
"""

import argparse
import collections
import hashlib
import json
import math
import os
import struct
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import bpd as B  # noqa: E402
from bsdis import read_viv  # noqa: E402
from dump_text import LANGUAGES, cstring, latin1  # noqa: E402

ROOT = B.ROOT
DISC = B.DEFAULT_DISC
DATA = DISC / "files/DATA"
BUILD = ROOT / "build/speech"
RAW = BUILD / "raw"
HEADLESS = ROOT / "build/ninja/apps/headless/frontline_headless"
LINES = ROOT / "content/speech/lines.json"
ADDRESSES = ROOT / "content/speech/addresses.json"
LOAD_BANKS = range(1, 11)
VOICE_CATEGORIES = {1: "pain", 2: "death", 3: "shout", 4: "cover", 5: "grenade", 6: "suspicious",
                    7: "melee", 8: "alarm", 9: "fall", 10: "other"}


# --- the disc's banks -------------------------------------------------------------------

def stage_dirs():
    """{stage: folder} of single-player stages with a ScrBnk or Load bank."""
    out = {}
    for d in sorted(DATA.glob("*/*_*")):
        if d.name.startswith("7_") or not d.is_dir():
            continue
        if list(d.glob("*ScrBnk.abk")) or list(d.glob("*Load*.abk")):
            out[d.name] = d
    return out


def bank_path(stage, bank):
    m, s = stage.split("_")
    d = DATA / m / stage
    name = f"{m}{s}ScrBnk.abk" if bank == 0 else f"{m}{s}Load{bank}.abk"
    for p in d.iterdir():
        if p.name.lower() == name.lower():
            return p
    return None


def getb(b, at, n):
    v = 0
    for k in range(n):
        v = (v << 8) | b[at + k]
    return v


def smul(blob):
    """A userdata blob's subtitle: (english, {lang: text}, color, optional) or None."""
    at = blob.find(b"SMUL")
    if at >= 0 and at + 0x28 <= len(blob):
        size, count, optional, color = struct.unpack_from("<4I", blob, at + 4)
        offsets = struct.unpack_from("<5I", blob, at + 0x14)
        end = min(at + size, len(blob))
        if 0 < count <= 5:
            lines = {LANGUAGES[n]: latin1(cstring(blob, at + 0x28 + offsets[n], end)) for n in range(count)}
            return lines.get("en", ""), {k: v for k, v in lines.items() if v and k != "en"}, color, optional
    at = blob.find(b"SUBT")
    if at >= 0 and at + 0x10 <= len(blob):
        size, optional, color = struct.unpack_from("<3I", blob, at + 4)
        return latin1(cstring(blob, at + 0x10, min(at + size, len(blob)))), {}, color, optional
    return None


_patches = {}


def patches(path):
    """{patch: {"subtitle", "seconds", "hash"}} of a bank file (first timbre of each patch)."""
    if path in _patches:
        return _patches[path]
    b = path.read_bytes()
    sfx = struct.unpack_from(">i", b, 0x1C)[0]
    s = b[sfx:]
    n = struct.unpack_from(">H", s, 6)[0]
    header = struct.unpack_from(">i", s, 8)[0]
    # Sample data follows the header, or (sample size 0: Load banks, kept in
    # main memory) sits inside it, the offsets then counting from its start.
    base = header if struct.unpack_from(">i", s, 12)[0] else 0
    out = {}
    for i in range(n):
        o = struct.unpack_from(">i", s, 0x14 + 4 * i)[0]
        if not o:
            continue
        p = 0x14 + 4 * i + o + 4
        tags, users = {}, []
        while p < len(s):
            while s[p] == 0xFC:
                p += 1
            tag = s[p]
            p += 1
            if tag == 0xFF or tag == 0xFE:
                break
            if tag == 0xFD:
                continue
            size = s[p]
            if size == 0xFF:
                size = getb(s, p + 1, 4)
                p += 4
            p += 1
            if tag == 0x14:
                users.append(s[p:p + size])
            elif size <= 4:
                tags[tag] = getb(s, p, size)
            p += size
        rate = tags.get(0x84, 24000) or 24000
        samples = tags.get(0x85, 0)
        start = base + tags.get(0x88, 0)
        audio = s[start:start + (samples + 13) // 14 * 8]
        sub = None
        for u in users:
            sub = sub or smul(u)
        out[i] = {"subtitle": sub, "seconds": round(samples / rate, 2),
                  "hash": hashlib.sha1(audio).hexdigest()[:16]}
    _patches[path] = out
    return out


# --- what the stage's own sound tables reach --------------------------------------------

def emt_sound_ids(stage):
    """The animation sound ids the stage's emt file fires (opcode 0xC80F, then the id
    with 0xE000 set; the only emt file a stage loads is DATA/emt_<stage>.emt)."""
    for p in DATA.iterdir():
        if p.name.lower() == f"emt_{stage}.emt":
            b = p.read_bytes()
            out = set()
            at = b.find(b"\x0f\xc8")
            while at >= 0:
                if at % 2 == 0 and at + 4 <= len(b):
                    v = struct.unpack_from("<H", b, at + 2)[0]
                    if v & 0xE000 == 0xE000:
                        out.add(v & 0x1FFF)
                at = b.find(b"\x0f\xc8", at + 1)
            return out
    return set()


def table_addresses(stage):
    """{(event, category, variant)} the stage's sound tables can play: every
    propsnd.som entry (scripts name them; which ones they call isn't checked)
    and the animsnd.som entries whose id the stage's emt file fires."""
    m = stage.split("_")[0]
    try:
        viv = read_viv(DATA / m / stage / "level.viv")
    except Exception:
        return set()
    out = set()

    def add(b, o):
        vmin, vmax, flags = struct.unpack_from("<bbB", b, o)
        event = 14 if flags & 0x80 else 7
        for v in range(vmin, vmax + 1):
            out.add((event, flags & 15, v))

    for key, b in viv.items():
        k = key.lower()
        if k.endswith("propsnd.som"):
            nk, _ = struct.unpack_from("<ii", b, 0x10)
            ko, po = struct.unpack_from("<II", b, 0x18)
            for i in range(nk):
                add(b, po + struct.unpack_from("<hhhh", b, ko + i * 8)[3] * 0xE)
        elif k.endswith("animsnd.som"):
            fired = emt_sound_ids(stage)
            n, eo = struct.unpack_from("<iI", b, 0x10)
            for i in range(n):
                if struct.unpack_from("<h", b, eo + i * 0x10)[0] in fired:
                    add(b, eo + i * 0x10 + 2)
    return out


# --- the game's catalog mode ------------------------------------------------------------

def run_catalog(stage):
    RAW.mkdir(parents=True, exist_ok=True)
    out = RAW / f"{stage}.jsonl"
    env = dict(os.environ, FRONTLINE_WARP=f"{stage}:hard", FRONTLINE_SPEECH_CATALOG=str(out))
    for k in ("FRONTLINE_SPEECH_TEST", "FRONTLINE_INPUT"):
        env.pop(k, None)
    r = subprocess.run([str(HEADLESS), str(DISC), "8", "-"], env=env, capture_output=True, text=True,
                       timeout=600)
    done = [l for l in r.stderr.splitlines() if "[speech] catalog of" in l]
    if not done or not out.exists():
        # 6_1 (the boat ride) has no AI think in its first seconds, and no subtitled lines.
        print(f"{stage}: the game's catalog didn't finish (exit {r.returncode}); stage skipped:\n  "
              + "\n  ".join(r.stderr.splitlines()[-4:]), file=sys.stderr)
        if out.exists():
            out.unlink()
        return None
    return out


def read_raw(stage):
    path = RAW / f"{stage}.jsonl"
    return [json.loads(l) for l in path.read_text().splitlines() if l.strip()]


# --- the catalog ------------------------------------------------------------------------

def build(stages, rerun):
    lines = {}       # audio hash -> line
    stats = collections.Counter()
    for stage in stages:
        if rerun or not (RAW / f"{stage}.jsonl").exists():
            print(f"{stage}: running the game's catalog...", file=sys.stderr)
            if run_catalog(stage) is None:
                stats["skipped"] += 1
                continue
        plays = read_raw(stage)
        reached = table_addresses(stage)
        found = collections.defaultdict(lambda: {"says": set(), "pool": set()})
        for p in plays:
            if p["result"] < 0:
                continue  # the bank lacks the patch
            key = (p["bank"], p["patch"])
            if p["event"] == 15:
                found[key]["pool"].add((15, p["category"]))
            else:
                found[key]["says"].add((p["event"], p["category"], p["variant"]))
        for (bank, patch), how in sorted(found.items()):
            path = bank_path(stage, bank)
            info = patches(path).get(patch) if path else None
            if info is None:
                continue
            sub = info["subtitle"]
            voice = bool(how["pool"])
            if not (sub and sub[0]) and not voice:
                stats["unsubtitled effects"] += 1
                continue
            line = lines.get(info["hash"])
            if line is None:
                line = lines[info["hash"]] = {
                    "id": f"{stage}:{bank}:{patch}",
                    "text": sub[0] if sub else "",
                    "languages": sub[1] if sub else {},
                    "color": sub[2] if sub else 0,
                    "optional": bool(sub[3]) if sub else True,
                    "seconds": info["seconds"],
                    "hash": info["hash"],
                    "voiceSet": sorted({VOICE_CATEGORIES[c] for _, c in how["pool"]}),
                    "sources": [],
                }
            line["sources"].append({
                "stage": stage, "bank": bank, "patch": patch,
                "says": sorted(how["says"]), "pool": sorted(how["pool"]),
                "scripted": any(a in reached for a in how["says"]),
            })
        stats["stages"] += 1
    return sorted(lines.values(), key=lambda l: l["id"]), stats


def subtitled_on_disc(stages):
    """Every subtitled patch in the stages' banks: {(stage, bank, patch): text}."""
    out = {}
    for stage in stages:
        for bank in [0, *LOAD_BANKS]:
            path = bank_path(stage, bank)
            if path is None:
                continue
            for patch, info in patches(path).items():
                if info["subtitle"] and info["subtitle"][0]:
                    out[(stage, bank, patch)] = info["subtitle"][0]
    return out


def cmd_catalog(args):
    all_stages = stage_dirs()
    stages = args.stages or list(all_stages)
    for s in stages:
        if s not in all_stages:
            raise SystemExit(f"{s}: not a single-player stage with speech banks")
    lines, stats = build(stages, args.rerun)
    BUILD.mkdir(parents=True, exist_ok=True)
    # Written whole, then swapped in: the editor's Speech window may read it any time.
    tmp = BUILD / "catalog.json.tmp"
    tmp.write_text(json.dumps({"format": "frontline-speech-catalog", "version": 1,
                               "lines": lines}, indent=1, ensure_ascii=False) + "\n")
    os.replace(tmp, BUILD / "catalog.json")
    subtitled = [l for l in lines if l["text"]]
    reachable = {(s["stage"], s["bank"], s["patch"]) for l in lines for s in l["sources"]}
    on_disc = subtitled_on_disc(stages)
    missing = {k: v for k, v in on_disc.items() if k not in reachable}
    unique_texts = {(k[0], v) for k, v in on_disc.items()}
    print(f"{len(lines)} lines ({len(subtitled)} subtitled, {len(lines) - len(subtitled)} unsubtitled voice-set "
          f"shouts) from {stats['stages']} stages; {sum(len(l['sources']) for l in lines)} sources")
    print(f"subtitled patches on the disc: {len(on_disc)} ({len(unique_texts)} texts per stage); "
          f"reachable by an address: {len(on_disc) - len(missing)}")
    by = collections.Counter()
    for l in subtitled:
        for s in l["sources"]:
            by["ScrBnk" if s["bank"] == 0 else "Load"] += 1
            by["scripted" if s["scripted"] else "unscripted"] += 1
            by["voice set" if s["pool"] else "addressed"] += 1
    print("subtitled sources: " + ", ".join(f"{k} {v}" for k, v in sorted(by.items())))
    if missing:
        print(f"{len(missing)} subtitled patches no address reaches:")
        for (stage, bank, patch), text in sorted(missing.items()):
            print(f"  {stage} bank {bank} patch {patch}: {text}")
    if args.list:
        for l in lines:
            if l["text"]:
                srcs = "; ".join(f"{s['stage']}:{s['bank']} " + (" ".join(f"{e}/{c}/{v}" for e, c, v in s["says"])
                                 or " ".join(f"pool {c}" for _, c in s["pool"])) + (" *" if s["scripted"] else "")
                                 for s in l["sources"])
                print(f"{l['id']:<12} {l['seconds']:5.1f}s c{l['color']}{' opt' if l['optional'] else '    '} "
                      f"{l['text'][:70]:<70} {srcs}")


# --- lines.json ---------------------------------------------------------------------------

def editor_json(doc):
    """`doc` as the level editor's Speech window writes it (NSJSONSerialization:
    keys sorted ignoring case, 2-space indent, " : ", empty lists and objects opened and closed
    on their own lines), so a save there changes only what was edited."""
    import re

    def ordered(v):  # keys sorted as NSJSONWritingSortedKeys does: ignoring case
        if isinstance(v, dict):
            return {k: ordered(v[k]) for k in sorted(v, key=lambda k: (k.lower(), k))}
        if isinstance(v, list):
            return [ordered(x) for x in v]
        return v

    text = json.dumps(ordered(doc), indent=2, ensure_ascii=False, separators=(",", " : "))
    return re.sub(r"(?m)^( *)(.*)(\[\]|\{\})(,?)$",
                  lambda m: f"{m[1]}{m[2]}{m[3][0]}\n\n{m[1]}{m[3][1]}{m[4]}", text)


RANKS = ("contractor", "grunt", "guard", "nco", "officer")
SPEAKERS = ("enemy", "civilian", "loudspeaker", "scene")
NEVER_REUSED = ("story", "pa", "civilian")
SLOTS = "ABC"
# sdk/frontline/speech.h's NATIVE_DEATH_TAUNT_PHRASES, _LINES and _TEXT.
MAX_TAUNTS, MAX_TAUNT_LINES, MAX_TAUNT_TEXT = 32, 4, 128
# Fit tags that describe the speaker, not the stage: a "chef" line is said only
# by a cook (a soldier on a Cook* script or in a cook's look).
SPEAKER_TAGS = ("chef",)


def mission_tag(t):
    """A fit tag that is a mission's folder number ("2": only in DATA/2's stages,
    Needle in a Haystack), or None."""
    return int(t) if t.isdigit() else None


def addresses_doc(doc, catalog):
    """content/speech/addresses.json: for each line lines.json tags, its length and every
    source with how it is said (stage, bank, event, category, variant, and 1 if a script
    of that stage already says it there), and for a line only voice sets have, where it is
    drawn from ("pool": stage, bank, event 15's category, patch); and per stage the
    Load banks with a full voice set (event 15, variant 1 draws each category's main range)
    and the one with a character's own shouts (variants 11 on: a cook's, Sturmgeist's)."""
    out = {}
    for e in doc.get("lines", []):
        c = catalog.get(e.get("id"))
        if c is None:
            continue
        sources = []
        for s in c["sources"]:
            if s["says"]:
                ev, cat, var = s["says"][0]
                sources.append([s["stage"], s["bank"], ev, cat, var, int(bool(s["scripted"]))])
        out[e["id"]] = {"seconds": c["seconds"], "sources": sources}
        if not sources:
            out[e["id"]]["pool"] = [[s["stage"], s["bank"], s["pool"][0][1], s["patch"]]
                                    for s in c["sources"] if s["pool"]]
    full = set(VOICE_CATEGORIES.values())
    sets = collections.defaultdict(set)
    for v in doc.get("voiceSets", []):
        if full <= set(v.get("shouts", {})):
            stage, bank = v["source"].split(":")
            sets[stage].add(int(bank))
    return {"format": "frontline-speech-addresses", "version": 1,
            "note": "written by tools/speech.py addresses from build/speech/catalog.json; don't edit",
            "lines": out, "voiceSets": {st: sorted(b) for st, b in sorted(sets.items())},
            "characterSets": character_sets()}


CHARACTER_VARIANT = 11  # sdk/frontline/speech.h's NATIVE_SPEECH_CHARACTER_VARIANT


def character_sets():
    """{stage: Load bank} of the stages with a character's own shouts: event 15's variants
    from CHARACTER_VARIANT on, which only his bank has samples for (at most one a stage)."""
    out = {}
    for path in sorted(RAW.glob("*.jsonl")):
        banks = {p["bank"] for p in read_raw(path.stem)
                 if p["event"] == 15 and p["variant"] >= CHARACTER_VARIANT and p["result"] >= 0}
        if len(banks) > 1:
            raise SystemExit(f"{path.stem}: Load banks {sorted(banks)} all have a character's shouts")
        if banks:
            out[path.stem] = banks.pop()
    return out


def read_catalog():
    path = BUILD / "catalog.json"
    if not path.exists():
        raise SystemExit(f"no {path}: run tools/speech.py catalog first")
    return {l["id"]: l for l in json.loads(path.read_text())["lines"]}


def cmd_addresses(args):
    doc = json.loads(LINES.read_text())
    text = json.dumps(addresses_doc(doc, read_catalog()), indent=1, sort_keys=True) + "\n"
    ADDRESSES.write_text(text)
    print(f"wrote {ADDRESSES.relative_to(ROOT)} ({len(text) // 1024} KB)")


# game/ai/enhanced/SpeechDirector.cpp's kAssignedBanks and kChatNear, sdk/frontline/speech.h's
# NATIVE_SPEECH_MAX_ASSIGNED.
OWN_BANKS, CHAT_NEAR, MAX_OWN = 8, 6.0, 16


def check_own_lines(doc, lines, catalog):
    """(problems, notes, soldiers) of the overlays' "speech" blocks."""
    problems, notes, soldiers = [], [], 0
    for path in sorted((ROOT / "content/levels").glob("[1-6]_[1-4].json")):
        entries = json.loads(path.read_text()).get("speech", {}).get("records", [])
        if not entries:
            continue
        stage = path.stem
        records = {r["index"]: r for r in B.load(DISC, stage).records}
        banks, men = set(), []
        for e in entries:
            soldiers += 1
            clone = "clone" in e
            who = f"{stage}: {'clone' if clone else 'record'} {e.get('clone' if clone else 'record')}"
            said = e.get("lines", [])
            if len(said) > MAX_OWN:
                problems.append(f"{who}: {len(said)} lines, and the game reads {MAX_OWN}")
            if not clone:
                r = records.get(e.get("record"))
                if r is None or f"{r['classCRC']:08X}" != e.get("class") or math.dist(r["position"], e["at"]) > 0.1:
                    problems.append(f"{who}: no such soldier there")
            men.append((who, e["at"], said))
            for lid in said:
                c = catalog.get(lid)
                if lid not in lines or c is None:
                    problems.append(f"{who}: {lid} isn't a tagged line")
                    continue
                if any(s["stage"] == stage and s["scripted"] for s in c["sources"]):
                    notes.append(f"{who}: {lid} is said by the stage's own scripts too")
                if not any(s["stage"] == stage for s in c["sources"]):
                    s = next((s for s in c["sources"] if s["says"]), c["sources"][0])
                    banks.add((s["stage"], s["bank"]))
        if len(banks) > OWN_BANKS:
            problems.append(f"{stage}: its soldiers' own lines are in {len(banks)} other banks, and the game loads "
                            f"{OWN_BANKS}")
        for who, at, said in men:
            for lid in said:
                if lines.get(lid, {}).get("category") != "reply":
                    continue
                for conv in doc.get("conversations", []):
                    parts = collections.defaultdict(set)
                    for slot, turn in conv["turns"]:
                        parts[slot].add(turn)
                    mine = [k for k in parts if lid in parts[k] and parts[k] <= set(said)]
                    if mine and all(any(o != who and parts[k] <= set(theirs) and math.dist(at, there) < CHAT_NEAR
                                        for o, there, theirs in men) for k in parts if k != mine[0]):
                        break
                else:
                    notes.append(f"{who}: {lid} answers someone, and nobody within {CHAT_NEAR:.0f} m has the rest of "
                                 "an exchange with it")
    return problems, notes, soldiers


def cmd_check(args):
    problems = []

    def bad(text):
        problems.append(text)

    try:
        doc = json.loads(args.lines.read_text())
    except (OSError, ValueError) as e:
        raise SystemExit(f"{args.lines}: {e}")
    catalog = read_catalog()
    notes = []
    if doc.get("format") != "frontline-speech-lines" or doc.get("version") != 1:
        bad("format: not frontline-speech-lines version 1")
    categories = doc.get("categories", {})
    stages = doc.get("stages", {})
    all_stages = set(stage_dirs())
    for st in stages:
        if st not in all_stages:
            bad(f"stages: {st} is not a single-player stage with speech banks")
    stage_tags = {t for tags in stages.values() for t in tags}
    missions = {int(st.split("_")[0]) for st in all_stages}
    voices = {v.get("id") for v in doc.get("voices", [])}
    for v in doc.get("voices", []):
        if not v.get("id"):
            bad(f"voices: an entry without an id: {v}")
    lines = {}
    for e in doc.get("lines", []):
        lid = e.get("id", "?")
        if lid in lines:
            bad(f"{lid}: listed twice")
        lines[lid] = e
        c = catalog.get(lid)
        if c is None:
            bad(f"{lid}: not in the catalog")
            continue
        if e.get("hash") != c["hash"]:
            bad(f"{lid}: its hash isn't the catalog's audio (the disc or the catalog changed?)")
        if e.get("category") not in categories:
            bad(f"{lid}: category {e.get('category')!r} isn't in \"categories\"")
        for r in e.get("ranks", []):
            if r not in RANKS:
                bad(f"{lid}: rank {r!r}")
        if e.get("category") in NEVER_REUSED and e.get("ranks"):
            bad(f"{lid}: a {e['category']} line is never reused, so it takes no ranks")
        if e.get("category") not in NEVER_REUSED and not e.get("ranks"):
            bad(f"{lid}: no rank may say it")
        if e.get("speaker") not in SPEAKERS:
            bad(f"{lid}: speaker {e.get('speaker')!r}")
        for t in e.get("fit", []):
            m = mission_tag(t)
            if m is not None:
                if m not in missions:
                    bad(f"{lid}: fit tag {t!r}: no mission {m}")
            elif not t.startswith("person:") and t not in stage_tags and t not in SPEAKER_TAGS:
                bad(f"{lid}: fit tag {t!r} isn't any stage's (\"stages\")")
        if e.get("voice") and e["voice"] not in voices:
            bad(f"{lid}: voice {e['voice']!r} isn't in \"voices\"")
        is_pool = all(s["pool"] and not s["says"] for s in c["sources"])
        if bool(e.get("pool")) != is_pool:
            bad(f"{lid}: \"pool\" should be {is_pool} (the catalog's sources)")
    for lid, c in catalog.items():
        if c["text"] and lid not in lines:
            bad(f"{lid}: a subtitled line the file doesn't tag")
    for conv in doc.get("conversations", []):
        cid = conv.get("id", "?")
        turns = conv.get("turns", [])
        if len(turns) < 2:
            bad(f"conversation {cid}: fewer than two turns")
        for slot, lid in turns:
            if slot not in SLOTS:
                bad(f"conversation {cid}: speaker {slot!r} (A, B or C)")
            if lid not in lines:
                bad(f"conversation {cid}: {lid} isn't a tagged line")
            elif lines[lid].get("category") in NEVER_REUSED:
                notes.append(f"conversation {cid}: never said ({lid} is a {lines[lid]['category']} line)")
    for pat in doc.get("patterns", []):
        for k in ("first", "then"):
            if pat.get(k) not in categories:
                bad(f"pattern {pat}: {k} isn't a category")
    taunts = doc.get("deathTaunts", [])
    if len(taunts) > MAX_TAUNTS:
        bad(f"deathTaunts: {len(taunts)} phrases, and the game reads {MAX_TAUNTS}")
    for n, phrase in enumerate(taunts, 1):
        own = isinstance(phrase, dict)
        said = phrase.get("lines", []) if own else phrase
        if not said:
            bad(f"deathTaunts: phrase {n} has no lines")
        if len(said) > MAX_TAUNT_LINES:
            bad(f"deathTaunts: phrase {n} has {len(said)} recordings, and the game reads {MAX_TAUNT_LINES}")
        if own and not 0 < len(phrase.get("text", "").encode()) < MAX_TAUNT_TEXT:
            bad(f"deathTaunts: phrase {n}: its text is empty or over {MAX_TAUNT_TEXT - 1} bytes")
        for lid in said:
            if lid not in lines:
                bad(f"deathTaunts: {lid} isn't a tagged line")
            elif said.count(lid) > 1:
                bad(f"deathTaunts: phrase {n} lists {lid} twice")
            elif lid in catalog and not any(s["says"] or s["pool"] for s in catalog[lid]["sources"]):
                bad(f"deathTaunts: nothing plays {lid}")
            elif lid in catalog and catalog[lid]["seconds"] > 3.0:
                bad(f"deathTaunts: {lid} is longer than the 3 s the player takes to die")
            elif own and lid in catalog and not catalog[lid]["text"]:
                bad(f"deathTaunts: {lid} has no subtitle on the disc for phrase {n}'s text to replace")
    own_problems, own_notes, own_soldiers = check_own_lines(doc, lines, catalog)
    problems += own_problems
    notes += own_notes
    pools = {f"{s['stage']}:{s['bank']}" for c in catalog.values() for s in c["sources"] if s["pool"]}
    for v in doc.get("voiceSets", []):
        if v.get("source") not in pools:
            bad(f"voice set {v.get('source')}: no event-15 voice set in the catalog")
        if v.get("voice") and v["voice"] not in voices:
            bad(f"voice set {v.get('source')}: voice {v['voice']!r} isn't in \"voices\"")
    for v in sorted(pools - {v.get("source") for v in doc.get("voiceSets", [])}):
        bad(f"voice set {v}: in the catalog, not in \"voiceSets\"")
    by = collections.Counter(e.get("category") for e in lines.values())
    usable = sum(n for c, n in by.items() if c not in NEVER_REUSED)
    tagged = sum(1 for e in lines.values() if e.get("voice"))
    print(f"{args.lines.relative_to(ROOT) if args.lines.is_relative_to(ROOT) else args.lines}: {len(lines)} lines "
          f"({usable} usable), {len(doc.get('conversations', []))} conversations, "
          f"{len(doc.get('voiceSets', []))} voice sets, {len(voices)} voices ({tagged} lines voice-tagged), "
          f"{own_soldiers} soldiers with lines of their own")
    try:
        stale = json.loads(ADDRESSES.read_text()) != addresses_doc(doc, catalog)
    except (OSError, ValueError):
        stale = True
    if stale:
        bad(f"{ADDRESSES.relative_to(ROOT)} is missing or out of date: run tools/speech.py addresses")
    for n in sorted(set(notes)):
        print("  note: " + n)
    for p in problems:
        print("  " + p)
    print(f"{len(problems)} problem(s)")
    return 1 if problems else 0


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="cmd", required=True)
    c = sub.add_parser("catalog")
    c.add_argument("stages", nargs="*")
    c.add_argument("--rerun", action="store_true")
    c.add_argument("--list", action="store_true")
    k = sub.add_parser("check")
    k.add_argument("--lines", type=Path, default=LINES)
    sub.add_parser("addresses")
    args = p.parse_args()
    return {"catalog": cmd_catalog, "check": cmd_check, "addresses": cmd_addresses}[args.cmd](args) or 0


if __name__ == "__main__":
    sys.exit(main())
