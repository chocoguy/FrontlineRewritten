#!/usr/bin/env python3
"""Extract the few pieces of the game's executable that the build compiles in.

The game code includes three tables straight from the retail executable
(Moh2RelGC.dol): the built-in font and the memory card icon with its palette.
They're copyrighted bytes, so they're never committed: this script cuts them
from the user's own DOL into C array text (.inc files) that Moh2.cpp and
MemoryCardGC.cpp #include.

    python3 tools/extract_dol.py [<Moh2RelGC.dol> [<output folder>]]

The defaults are orig/GMFE69/Moh2RelGC.dol and build/extracted, the folder the
CMake build reads (FRONTLINE_EXTRACTED_DIR). tools/tvos/port calls extract()
for the installer, from the DOL it converts out of the disc's ELF.
"""

import hashlib
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

# SHA-1 of the USA release's executable (GMFE69, revision 0).
DOL_SHA1 = "0e96c0bea0d7717297f376b7b11229ca99b4b9c6"

# (header, address, size), from the decomp's symbol map. The DOL's SHA-1 is
# checked first, so the bytes at these addresses are always the same.
PIECES = [
    ("game/Moh2_InternalFont.inc", 0x8017B7E0, 0x62B0),     # InternalFont
    ("game/MemoryCardIconClut.inc", 0x80179720, 0x200),     # ICON_CLUT_DATA
    ("game/MemoryCardIcon.inc", 0x80179920, 0x400),         # ICON_TEXTURE_DATA
]


class ExtractError(Exception):
    pass


def sections(dol: bytes):
    """(file offset, address, size) of the DOL's 7 text and 11 data sections."""
    offsets = struct.unpack_from(">18I", dol, 0x00)
    addresses = struct.unpack_from(">18I", dol, 0x48)
    sizes = struct.unpack_from(">18I", dol, 0x90)
    return [(o, a, s) for o, a, s in zip(offsets, addresses, sizes) if s]


def read(dol: bytes, address: int, size: int) -> bytes:
    for offset, start, length in sections(dol):
        if start <= address and address + size <= start + length:
            begin = offset + address - start
            return dol[begin:begin + size]
    raise ExtractError(f"0x{address:08X}+0x{size:X} isn't inside one section of the executable")


def as_inc(data: bytes) -> str:
    """The text dtk's raw headers use: 16 bytes a line, each written `0xAB,`."""
    lines = []
    for i in range(0, len(data), 16):
        lines.append(", ".join(f"0x{b:02X}" for b in data[i:i + 16]) + ",\n")
    return "".join(lines)


def extract(dol_path: Path, out: Path) -> None:
    dol = Path(dol_path).read_bytes()
    got = hashlib.sha1(dol).hexdigest()
    if got != DOL_SHA1:
        raise ExtractError(f"{dol_path} is a different version of the game (SHA-1 {got}); "
                           "the build needs Medal of Honor: Frontline, USA (GMFE69), revision 0")
    for header, address, size in PIECES:
        path = Path(out) / header
        path.parent.mkdir(parents=True, exist_ok=True)
        text = as_inc(read(dol, address, size))
        if not path.is_file() or path.read_text() != text:
            path.write_text(text)


def main() -> None:
    if len(sys.argv) > 3 or "-h" in sys.argv or "--help" in sys.argv:
        sys.exit(__doc__)
    dol = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "orig/GMFE69/Moh2RelGC.dol"
    out = Path(sys.argv[2]) if len(sys.argv) > 2 else ROOT / "build/extracted"
    try:
        extract(dol, out)
    except (OSError, ExtractError) as error:
        sys.exit(f"extract_dol.py: {error}")
    print(f"Extracted {len(PIECES)} pieces into {out}")


if __name__ == "__main__":
    main()
