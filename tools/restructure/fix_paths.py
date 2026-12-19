#!/usr/bin/env python3
"""Rewrites mentions of the restructure's old paths (map.tsv) in text: code
comments, tools, docs. Phase R4/R5 of the restructure plan.

    python3 tools/restructure/fix_paths.py [--dry-run] <file or folder>...

Each old file is recognized in the forms text names it by:
- its repo path (game/native/weapons.cpp, game/decomp/include/game/dmesh.h,
  FrontlineDecompiled/src/game/dmesh.cpp), which becomes its new repo path;
- the include-style path it was found by (game/dmesh.h, native/hooks.h, ea/snd/sst.h),
  which becomes the new include path (render/DynamicMesh.h, frontline/hooks.h).
A form must stand alone (not part of a longer path or name).
"""

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
MAP = ROOT / "tools/restructure/map.tsv"
NEW_ROOTS = ["game/msl/include", "sdk", "game"]
TEXT = {".c", ".cpp", ".h", ".mm", ".m", ".py", ".txt", ".cmake", ".md", ".sh", ".swift", ".json", ""}


def include_string(path: str) -> str:
    for r in NEW_ROOTS:
        if path.startswith(r + "/"):
            return path[len(r) + 1:]
    return path


def forms() -> list:
    """(old text, new text), longest first so a full path wins over its tail."""
    pairs = {}
    for line in MAP.read_text().splitlines():
        if not line or line.startswith("#"):
            continue
        old, new, _ = line.split("\t")
        pairs[old] = new
        pairs[old.replace("game/decomp/", "FrontlineDecompiled/", 1)] = new
        for prefix in ("game/decomp/include/", "game/decomp/src/"):
            if old.startswith(prefix):
                short = old[len(prefix):]
                # include/game/dmesh.h was included as game/dmesh.h; src/game/dmesh.cpp
                # is named game/dmesh.cpp in comments. Both become the new include-style path.
                if short not in pairs and (short.startswith(("game/", "native/", "ea/", "movie/", "dolphin/", "dwi/"))
                                           or "/" not in short):
                    if "/" in short:
                        pairs[short] = include_string(new)
        if old.startswith("game/native/"):
            pairs[old[len("game/"):]] = new  # native/weapons.cpp
    # Drop forms that don't change.
    return sorted(((o, n) for o, n in pairs.items() if o != n), key=lambda p: -len(p[0]))


def main() -> int:
    args = sys.argv[1:]
    dry = "--dry-run" in args
    targets = [Path(a) for a in args if not a.startswith("--")]
    if not targets:
        sys.exit(__doc__)
    table = forms()
    # Standing alone, or after "../" (a relative link in a doc).
    pattern = re.compile(r"(?:(?<=\.\./)|(?<![\w/.-]))(" + "|".join(re.escape(o) for o, _ in table) + r")(?![\w])")
    lookup = dict(table)
    files = []
    for t in targets:
        t = t if t.is_absolute() else ROOT / t
        files += [t] if t.is_file() else [f for f in t.rglob("*") if f.is_file()]
    total = 0
    for f in files:
        if f.suffix not in TEXT or "/build/" in str(f) or "restructure" in f.parts:
            continue
        try:
            text = f.read_text()
        except (UnicodeDecodeError, OSError):
            continue
        new, n = pattern.subn(lambda m: lookup[m.group(1)], text)
        if n:
            total += n
            print(f"{f.relative_to(ROOT)}: {n}")
            if not dry:
                f.write_text(new)
    print(f"{total} mentions {'would be ' if dry else ''}rewritten")
    return 0


if __name__ == "__main__":
    sys.exit(main())
