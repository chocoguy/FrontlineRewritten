#!/usr/bin/env python3
"""Applies part of the restructure's file map (map.tsv): moves the files whose
new folder is one of the given folders, and rewrites every #include and build
file path that pointed at them. Phase R4 of the restructure plan.

    python3 tools/restructure/apply.py game/core game/math           # move these folders' files
    python3 tools/restructure/apply.py --dry-run game/core game/math # say what would change

How includes are rewritten: each #include in the game, platform, apps and
tests is resolved as the compiler would (the including file's folder, then the
include roots below, in order). One that reaches a moved file becomes that
file's path relative to its new root: game/ for the game's code, sdk/ for the
shared headers, game/msl/include/ for the C library's (so <string.h> stays
<string.h>). A moved file's own includes that relied on its old folder are
made root-relative too, since that folder no longer holds it.

Build files: game/Sources.cmake and game/CMakeLists.txt list sources relative
to game/; those paths are rewritten. Other places that name moved files
(tools, tests' build files) are reported for a hand edit.
"""

import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
MAP = ROOT / "tools/restructure/map.tsv"

# Where the compiler looks, after the including file's folder (the game's,
# the platform's and the tests' roots together; their names don't clash).
ROOTS = ["platform/include", "platform/src", "game", "sdk", "game/decomp/include", "game/msl/include",
         "build/extracted", "platform/src/gx"]
# The root a file's include string is relative to, most specific first.
NEW_ROOTS = ["game/msl/include", "sdk", "game/decomp/include", "game"]
SCAN = ["game", "platform", "apps", "tests"]
CODE = {".c", ".cpp", ".h", ".hpp", ".mm", ".m", ".inc"}
BUILD_FILES = ["game/Sources.cmake", "game/CMakeLists.txt"]
INCLUDE = re.compile(r'^(\s*#\s*(?:include|import)\s*)([<"])([^">]+)([">])', re.MULTILINE)


def read_map() -> list:
    rows = []
    for line in MAP.read_text().splitlines():
        if line and not line.startswith("#"):
            old, new, kind = line.split("\t")
            rows.append((old, new, kind))
    return rows


_listings = {}


def true_case(path: Path) -> Path:
    """`path` spelled as on disk: macOS finds files whatever their case, so an
    include can name one differently ("game/mathfun.h" for MathFun.h)."""
    out = Path("/")
    for part in path.resolve().parts[1:]:
        if out not in _listings:
            _listings[out] = {x.name.lower(): x.name for x in out.iterdir()} if out.is_dir() else {}
        out = out / _listings[out].get(part.lower(), part)
    return out


def resolve(including: Path, name: str, quoted: bool):
    """The repo-relative path an include reaches, or None (a system header)."""
    candidates = [including.parent / name] if quoted else []
    candidates += [ROOT / r / name for r in ROOTS]
    for c in candidates:
        if c.is_file():
            return str(true_case(c).relative_to(ROOT))
    return None


def include_string(path: str) -> str:
    for r in NEW_ROOTS:
        if path.startswith(r + "/"):
            return path[len(r) + 1:]
    raise ValueError(f"{path} is under no include root")


def code_files() -> list:
    out = []
    for top in SCAN:
        for f in (ROOT / top).rglob("*"):
            if f.suffix in CODE and f.is_file() and "/build/" not in str(f):
                out.append(f)
    return out


def main() -> int:
    args = sys.argv[1:]
    dry = "--dry-run" in args
    folders = [a.rstrip("/") for a in args if not a.startswith("--")]
    if not folders:
        sys.exit(__doc__)
    rows = [r for r in read_map() if str(Path(r[1]).parent) in folders]
    moving = {old: new for old, new, _ in rows if (ROOT / old).exists()}
    if not moving:
        sys.exit("apply.py: nothing left to move for " + ", ".join(folders))
    print(f"moving {len(moving)} files into {', '.join(folders)}")

    # Rewrite includes (before moving, while every file is where its includes expect).
    changed = {}
    rewrites = 0
    for f in code_files():
        rel = str(f.relative_to(ROOT))
        text = f.read_text(errors="surrogateescape")
        self_moves = rel in moving

        def fix(m):
            nonlocal rewrites
            prefix, open_, name, close = m.groups()
            target = resolve(f, name, open_ == '"')
            if target is None:
                return m.group(0)
            if target in moving:
                new = include_string(moving[target])
            elif self_moves and open_ == '"' and (f.parent / name).is_file():
                # Found beside the moving file: name it from a root instead.
                new = include_string(target)
            else:
                return m.group(0)
            if new == name:
                return m.group(0)
            rewrites += 1
            return f"{prefix}{open_}{new}{close}"

        new_text = INCLUDE.sub(fix, text)
        if new_text != text:
            changed[f] = new_text
    print(f"{rewrites} includes rewritten in {len(changed)} files")

    # Build files: paths relative to game/.
    build_changes = {}
    for b in BUILD_FILES:
        p = ROOT / b
        text = p.read_text()
        for old, new in moving.items():
            if old.startswith("game/") and new.startswith("game/"):
                o, n = old[len("game/"):], new[len("game/"):]
                text = re.sub(r"(?<![\w/.])" + re.escape(o) + r"(?![\w.])", n, text)
        if text != p.read_text():
            build_changes[p] = text
    print(f"build files updated: {', '.join(str(p.relative_to(ROOT)) for p in build_changes) or 'none'}")

    # Other mentions of the moved files' paths in build files and tools.
    others = []
    for top in ["tools", "tests", "apps", "platform", "CMakeLists.txt"]:
        base = ROOT / top
        files = [base] if base.is_file() else [x for x in base.rglob("*") if x.is_file()]
        for x in files:
            if x.suffix not in {".py", ".txt", ".cmake", ".sh", ""} or "restructure" in str(x):
                continue
            try:
                t = x.read_text()
            except (UnicodeDecodeError, OSError):
                continue
            for old in moving:
                short = old.replace("game/decomp/", "")
                if old in t or ("${FRONTLINE_DECOMP_DIR}/" + short) in t:
                    others.append(f"{x.relative_to(ROOT)}: {old}")
    if others:
        print("also named here (edit by hand):")
        for o in others:
            print("  " + o)

    if dry:
        for old, new in sorted(moving.items()):
            print(f"  {old} -> {new}")
        return 0
    for f, text in changed.items():
        f.write_text(text, errors="surrogateescape")
    for p, text in build_changes.items():
        p.write_text(text)
    for old, new in sorted(moving.items()):
        (ROOT / new).parent.mkdir(parents=True, exist_ok=True)
        subprocess.run(["git", "-C", str(ROOT), "mv", old, new], check=True)
    # Folders the moves emptied.
    for d in sorted({(ROOT / o).parent for o in moving}, key=lambda p: -len(p.parts)):
        while d != ROOT and d.is_dir() and not any(d.iterdir()):
            d.rmdir()
            d = d.parent
    print("done")
    return 0


if __name__ == "__main__":
    sys.exit(main())
