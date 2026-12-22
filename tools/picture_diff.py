#!/usr/bin/env python3
"""How much two pictures (PPM) differ, for checking one build's renderer against
another's.

Two builds drawing one moment (FRONTLINE_FREEZE_AT with FRONTLINE_DISPLAY_DUMP)
round differently here and there, which flips single pixels along edges, at full
contrast. That's no mistake; a surface that's missing, lit or textured
differently is. So what counts are clusters: pixels off by more than 8 of 255 in
a block of 2 x 2.

    python3 tools/picture_diff.py a.ppm b.ppm
    python3 tools/picture_diff.py --closest old1.ppm old2.ppm -- new1.ppm new2.ppm

--closest compares every picture before the -- with every one after it, and
prints the pair that differs least: two runs rarely reach the very same moment.
"""

import sys

OFF = 8


def read(path):
    with open(path, "rb") as f:
        magic, size, _, pixels = f.read().split(b"\n", 3)
    width, height = map(int, size.split())
    return width, height, pixels


def compare(a, b):
    """(pixels that differ, off by more than OFF, off and in a 2 x 2 block, the most any is off by)"""
    (width, height, p), (width2, height2, q) = a, b
    if (width, height) != (width2, height2):
        sys.exit(f"the sizes differ: {width}x{height} and {width2}x{height2}")
    if p == q:
        return 0, 0, 0, 0
    differ = most = 0
    off = set()
    row = width * 3
    for y in range(height):
        r, s = p[y * row:(y + 1) * row], q[y * row:(y + 1) * row]
        if r == s:
            continue
        for x in range(width):
            i = x * 3
            if r[i:i + 3] != s[i:i + 3]:
                by = max(abs(r[i] - s[i]), abs(r[i + 1] - s[i + 1]), abs(r[i + 2] - s[i + 2]))
                differ += 1
                most = max(most, by)
                if by > OFF:
                    off.add((x, y))
    blocks = set()
    for x, y in off:
        block = {(x, y), (x + 1, y), (x, y + 1), (x + 1, y + 1)}
        if block <= off:
            blocks |= block
    return differ, len(off), len(blocks), most


def main():
    args = sys.argv[1:]
    if args[:1] == ["--closest"] and "--" in args:
        split = args.index("--")
        old, new = args[1:split], args[split + 1:]
    elif len(args) == 2:
        old, new = args[:1], args[1:]
    else:
        sys.exit(__doc__)
    pictures = {path: read(path) for path in old + new}
    best = min((compare(pictures[a], pictures[b])[::-1] for a in old for b in new), key=lambda d: (d[1], d[2], d[3]))
    most, clustered, off, differ = best
    print(f"{differ} pixels differ, {off} by more than {OFF}, {clustered} in clusters, at most {most}")


if __name__ == "__main__":
    main()
