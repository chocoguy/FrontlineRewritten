#!/usr/bin/env python3
"""The game's text, dumped as a reference for content/text's overrides.

    tools/dump_text.py                    write build/text/
    tools/dump_text.py --disc PATH --out PATH

Writes two files, each in its override file's format, so entries can be
copied across and edited (content/text/README.md):

    strings.json     every message in DATA/chars.bum (objectives, HQ hints,
                     prompts), keyed by number in hex, with its decimal
                     number as a note
    subtitles.json   every subtitle in the stages' sound banks, by stage
                     (the disc folder: "4_1" is DATA/4/4_1), keyed by the
                     English line, with the other languages, the color
                     and whether it's optional (shown only with subtitles on)

--disc is the extracted disc (default orig/GMFE69/disc in the main checkout;
the folder that holds files/, or files/ itself). Nothing from it, nor the
output, belongs in git: build/ and orig/ are ignored.

chars.bum's index (binum.bum) is a little-endian count, then a gap and a
length byte per string (game/ui/UserMessages.cpp). Subtitles ride on sounds
in the .abk banks as "SMUL" chunks (one line per language) or "SUBT" chunks
(one line), little-endian on the disc (game/audio/Sound.cpp). The game's
text is Latin-1. Python 3 standard library only.
"""

import argparse
import json
import os
import struct
import sys

LANGUAGES = ["en", "es", "it", "fr", "de"]  # SMUL's order (the 5th is empty on this disc)


def find_files(disc):
    for candidate in (disc, os.path.join(disc, "files")):
        if os.path.isdir(os.path.join(candidate, "DATA")):
            return candidate
    sys.exit(f"no DATA folder in {disc} (give --disc the extracted disc)")


def default_disc():
    here = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    path = os.path.join(here, "orig", "GMFE69", "disc")
    if os.path.isdir(path):
        return path
    # A worktree: the main checkout's orig/.
    git = os.path.join(here, ".git")
    if os.path.isfile(git):
        with open(git) as f:
            gitdir = f.read().split(":", 1)[1].strip()
        main = os.path.dirname(os.path.dirname(os.path.dirname(gitdir)))
        return os.path.join(main, "orig", "GMFE69", "disc")
    return path


def latin1(b):
    return b.decode("latin-1")


def read_strings(data_dir):
    with open(os.path.join(data_dir, "chars.bum"), "rb") as f:
        text = f.read()
    with open(os.path.join(data_dir, "binum.bum"), "rb") as f:
        index = f.read()
    count = index[0] | (index[1] << 8)
    strings = []
    at = 0
    for i in range(count):
        gap, length = index[2 + 2 * i], index[3 + 2 * i]
        strings.append(latin1(text[at:at + length]))
        at += length + gap + 1
    return strings


def cstring(b, at, end):
    stop = b.find(b"\0", at, end)
    return b[at:stop if stop >= 0 else end]


def read_subtitles(path):
    """Each subtitle chunk in a bank: (english, {lang: text}, color, optional)."""
    with open(path, "rb") as f:
        b = f.read()
    out = []
    at = b.find(b"SMUL")
    while at >= 0:
        if at + 0x28 <= len(b):
            size, count, optional, color = struct.unpack_from("<4I", b, at + 4)
            offsets = struct.unpack_from("<5I", b, at + 0x14)
            if 0 < count <= 5 and 0x28 < size < 0x1000 and color < 16 and optional < 2 and at + size <= len(b):
                start, end = at + 0x28, at + size
                if all(start + o < end for o in offsets[:count]):
                    lines = {LANGUAGES[n]: latin1(cstring(b, start + offsets[n], end)) for n in range(count)}
                    if lines.get("en"):
                        out.append((lines["en"], {k: v for k, v in lines.items() if v and k != "en"}, color, optional))
        at = b.find(b"SMUL", at + 4)
    at = b.find(b"SUBT")
    while at >= 0:
        if at + 0x10 <= len(b):
            size, optional, color = struct.unpack_from("<3I", b, at + 4)
            if 0x10 < size < 0x400 and color < 16 and optional < 2 and at + size <= len(b):
                text = latin1(cstring(b, at + 0x10, at + size))
                if text and text.isprintable():
                    out.append((text, {}, color, optional))
        at = b.find(b"SUBT", at + 4)
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--disc", default=default_disc())
    ap.add_argument("--out", default=os.path.join("build", "text"))
    args = ap.parse_args()
    files = find_files(args.disc)
    data_dir = os.path.join(files, "DATA")
    os.makedirs(args.out, exist_ok=True)

    strings = read_strings(data_dir)
    doc = {
        "format": "frontline-text-strings",
        "version": 1,
        "strings": {f"0x{i:03X}": {"text": s, "note": f"#{i}"} for i, s in enumerate(strings)},
    }
    with open(os.path.join(args.out, "strings.json"), "w", encoding="utf-8") as f:
        json.dump(doc, f, ensure_ascii=False, indent=2)
        f.write("\n")

    stages = {}
    total = 0
    for root, _, names in sorted(os.walk(data_dir)):
        for name in sorted(names):
            if not name.lower().endswith(".abk"):
                continue
            rel = os.path.relpath(root, data_dir).split(os.sep)
            stage = rel[-1] if len(rel) == 2 else "/".join(rel)
            for english, others, color, optional in read_subtitles(os.path.join(root, name)):
                lines = stages.setdefault(stage, {})
                if english in lines:
                    continue
                entry = {"text": english, "bank": name, "color": color}
                if optional:
                    entry["optional"] = True
                entry.update(others)
                lines[english] = entry
                total += 1
    doc = {
        "format": "frontline-text-subtitles",
        "version": 1,
        "lines": {},
        "stages": {k: stages[k] for k in sorted(stages)},
    }
    with open(os.path.join(args.out, "subtitles.json"), "w", encoding="utf-8") as f:
        json.dump(doc, f, ensure_ascii=False, indent=2)
        f.write("\n")
    print(f"{len(strings)} strings, {total} subtitles in {len(stages)} stage(s) -> {args.out}/")


if __name__ == "__main__":
    main()
