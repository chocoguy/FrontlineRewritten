#!/usr/bin/env python3
"""Check that a change left the game's compiled code alone, function by function.

For changes meant to do nothing to the program: removing dead code (the
GameCube side of FRONTLINE_NATIVE), moving and renaming files, rewriting
includes. It reads the game's object files (not the linked image, where
link order moves every address), disassembles each function with its
relocations, which name what it refers to by symbol, and keeps a hash per
function. Two snapshots compare by symbol.

    python3 tools/codecheck.py snapshot build/release build/codecheck/before.json
    ... make the change, rebuild ...
    python3 tools/codecheck.py snapshot build/release build/codecheck/after.json
    python3 tools/codecheck.py compare build/codecheck/before.json build/codecheck/after.json

Expected differences: a function whose source line moved and that uses
__LINE__ (an assert), and string labels renumbered when a file's literals
change order. Anything else that differs is a real change to look at
(`compare --show N` prints the first N side by side).
"""

import hashlib
import json
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

FUNC = re.compile(r"^<(.+)>:$")
ADDR = re.compile(r"\b0x[0-9a-f]+ (?=<)")  # a branch target's raw address, kept as <symbol+offset>


def disassemble(obj: Path) -> dict:
    """symbol -> normalized lines, for every function in `obj`."""
    out = subprocess.run(["xcrun", "llvm-objdump", "-d", "-r", "--no-show-raw-insn", "--no-leading-addr",
                          str(obj)], capture_output=True, text=True).stdout
    funcs, name, lines = {}, None, []
    for line in out.splitlines():
        m = FUNC.match(line.strip())
        if m:
            if name is not None:
                funcs[name] = lines
            name, lines = m.group(1), []
        elif name is not None and line.strip():
            # A relocation line's leading offset depends on where the function sits.
            text = re.sub(r"^\s*[0-9a-f]+:\s+", "", line.strip()) if "ARM64_RELOC" in line else line.strip()
            lines.append(ADDR.sub("", text))
    if name is not None:
        funcs[name] = lines
    return funcs


def game_objects(build: Path) -> list:
    """The game image's objects, as the build lists them (stale ones from
    files since moved stay on disk)."""
    rule = re.compile(r"^build (game/CMakeFiles/frontline_game\.dir/\S+\.o):", re.MULTILINE)
    return sorted(build / m.group(1) for m in rule.finditer((build / "build.ninja").read_text()))


def snapshot(build: str, out: str) -> None:
    objects = game_objects(ROOT / build)
    missing = [o for o in objects if not o.exists()]
    if not objects or missing:
        sys.exit(f"codecheck.py: build {build} first ({len(missing)} of {len(objects)} objects missing)")
    snap = {}
    with ThreadPoolExecutor() as pool:
        for obj, funcs in zip(objects, pool.map(disassemble, objects)):
            unit = str(obj.relative_to(ROOT / build))
            for name, lines in funcs.items():
                # A function's references to itself use its name, which for a
                # file's static initializer (__GLOBAL__sub_I_<file>) follows the file's.
                body = "\n".join(lines).replace(f"<{name}+", "<self+").replace(f"<{name}>", "<self>")
                digest = hashlib.sha1(body.encode()).hexdigest()
                # The first function of a section goes by the section's label: named by its file.
                if name.startswith("ltmp"):
                    name = f"{unit}:{name}"
                # Inline functions come in many units, the same each time; static
                # functions of one name in several units are told apart by code.
                entry = snap.setdefault(name, {"hashes": [], "unit": unit, "lines": lines})
                if digest not in entry["hashes"]:
                    entry["hashes"].append(digest)
    Path(out).parent.mkdir(parents=True, exist_ok=True)
    Path(out).write_text(json.dumps(snap))
    print(f"{len(snap)} functions from {len(objects)} objects -> {out}")


def compare(a: str, b: str, show: int) -> int:
    before, after = json.loads(Path(a).read_text()), json.loads(Path(b).read_text())
    gone = sorted(set(before) - set(after))
    new = sorted(set(after) - set(before))
    changed = sorted(n for n in set(before) & set(after)
                     if sorted(before[n]["hashes"]) != sorted(after[n]["hashes"]))
    # Renamed with the same code (static initializers follow their file's name).
    renamed = []
    for g in list(gone):
        match = next((n for n in new if sorted(after[n]["hashes"]) == sorted(before[g]["hashes"])), None)
        if match:
            gone.remove(g)
            new.remove(match)
            renamed.append((g, match))
    for g, n in renamed:
        print(f"  renamed, same code: {g} -> {n}")
    same = len(set(before) & set(after)) - len(changed)
    print(f"{same} functions the same, {len(changed)} changed, {len(gone)} gone, {len(new)} new")
    for title, names in (("changed", changed), ("gone", gone), ("new", new)):
        for n in names[:40]:
            unit = (after.get(n) or before.get(n))["unit"]
            print(f"  {title}: {n}  ({unit})")
        if len(names) > 40:
            print(f"  ... {len(names) - 40} more {title}")
    for n in changed[:show]:
        print(f"\n=== {n}")
        x, y = before[n]["lines"], after[n]["lines"]
        for i in range(max(len(x), len(y))):
            l, r = x[i] if i < len(x) else "", y[i] if i < len(y) else ""
            if l != r:
                print(f"  - {l}\n  + {r}")
    return 1 if changed or gone or new else 0


def main() -> int:
    args = sys.argv[1:]
    if len(args) == 3 and args[0] == "snapshot":
        snapshot(args[1], args[2])
        return 0
    if len(args) >= 3 and args[0] == "compare":
        show = int(args[4]) if len(args) == 5 and args[3] == "--show" else 0
        return compare(args[1], args[2], show)
    sys.exit(__doc__)


if __name__ == "__main__":
    sys.exit(main())
