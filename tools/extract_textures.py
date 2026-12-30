#!/usr/bin/env python3
"""Every texture on the disc as a PNG, to upscale or repaint.

    tools/extract_textures.py                 decode every texture into
                                              build/textures/
    tools/extract_textures.py --list          only count them: copies,
                                              distinct textures, formats, sizes
    tools/extract_textures.py --filter 1_1    only files whose disc path
                                              contains "1_1"
    tools/extract_textures.py --disc PATH --out PATH --jobs N

--disc is the extracted disc (default orig/GMFE69/disc in the main checkout;
the folder that holds files/, or files/ itself). Nothing from it, nor the
output, belongs in git: build/ and orig/ are ignored.

Textures are EA "SHPG" shape files. They sit loose (DATA/LOADING/*.gsh), as
.viv entries (*.gsh), in .tpk texture packs (named, through the pack's names
table) and inside meshes, compartments, props and level files (.msh, .cpt,
.mpk, .bpd), found by scanning for "SHPG". Each distinct texture (by a hash
of its format, size, texels and palette) is written once, named after its
best-named copy (a pack or file name over an unnamed one, else the first):

    <disc path>/<pack or entry>/<texture name>.png    in a .tpk
    <disc path>/<entry name>.png                      a .gsh in a .viv
    <disc path>.png                                   a loose .gsh
    <disc path>/<entry>/<n>_<offset>.png              embedded, unnamed (n-th
                                                      texture in the entry, at
                                                      that byte offset)

where <disc path> is relative to files/, e.g. DATA/1/1_1/level.viv. Every PNG
is 8-bit RGBA at the texture's own size. index.json lists each distinct
texture with its PNG, size, format and hash, and every place it occurs.

Decoding follows the console (as Dolphin does): CMPR's two in-between colors
are 3/8 and 5/8 blends of the ends, not DXT1's thirds, and 3-, 4-, 5- and 6-bit
channels widen to 8 by repeating their bits. Only the top mip level is
written (no texture on this disc has mipmaps). Python 3 standard library only.
"""

import argparse
import collections
import concurrent.futures
import hashlib
import json
import os
import re
import struct
import sys
import zlib

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

FORMATS = {0x14: "RGB565", 0x16: "RGBA8", 0x18: "C4", 0x19: "C8", 0x1E: "CMPR"}
PALETTES = {0x30: "IA8", 0x31: "RGB565", 0x32: "RGB5A3"}
# Tile width, height and bits per texel of each format.
TILES = {0x14: (4, 4, 16), 0x16: (4, 4, 32), 0x18: (8, 8, 4), 0x19: (8, 4, 8), 0x1E: (8, 8, 4)}


def default_disc():
    """orig/GMFE69/disc here, else in the main checkout of a worktree."""
    here = os.path.join(REPO, "orig", "GMFE69", "disc")
    if os.path.isdir(here):
        return here
    m = re.match(r"(.*)/\.claude/worktrees/[^/]+$", REPO)
    if m:
        main = os.path.join(m.group(1), "orig", "GMFE69", "disc")
        if os.path.isdir(main):
            return main
    return here


# --- Containers -------------------------------------------------------------


def be(d, p, n):
    return int.from_bytes(d[p:p + n], "big")


def read_viv(d):
    """[(name, bytes)] of a .viv (0xC0FB or BIG), or None if it isn't one."""
    if d[:2] == b"\xc0\xfb":
        count, p, w = be(d, 4, 2), 6, 3
    elif d[:3] == b"BIG":
        count, p, w = be(d, 8, 4), 16, 4
    else:
        return None
    out = []
    for _ in range(count):
        off, size = be(d, p, w), be(d, p + w, w)
        p += 2 * w
        end = d.index(b"\0", p)
        out.append((d[p:end].decode("latin-1"), d[off:off + size]))
        p = end + 1
    return out


def shpg_at(d, p):
    """The shape file at d[p:], as bytes, or None if there isn't a valid one.

    Header: "SHPG", total size (little-endian, unlike the rest), shape count
    (1 on this disc), "G343", then a directory of 4-byte name and offset; the
    game reads the first entry's offset (0x14).
    """
    if d[p:p + 4] != b"SHPG" or len(d) < p + 0x28:
        return None
    size = struct.unpack_from("<I", d, p + 4)[0]
    first = be(d, p + 0x14, 4)
    if size < 0x40 or p + size > len(d) or not 0x18 <= first <= size - 0x10:
        return None
    blob = d[p:p + size]
    if blob[first] not in FORMATS:
        return None
    return blob


def scan_shpg(d):
    """[(offset, blob)] of every valid shape file in d, in order."""
    out = []
    p = d.find(b"SHPG")
    while p >= 0:
        blob = shpg_at(d, p)
        if blob is not None:
            out.append((p, blob))
            p += len(blob)
        else:
            p += 4
        p = d.find(b"SHPG", p)
    return out


def read_tpk(d):
    """[(name, offset, blob)] of a "TPAC" texture pack.

    Count at 4, the 16-byte names table at the offset at 8, the CTexture
    record offsets at the offset at 12; a record's first word is its shape
    file's offset in the pack.
    """
    count, names, recs = be(d, 4, 4), be(d, 8, 4), be(d, 12, 4)
    out = []
    for i in range(count):
        name = d[names + i * 16:names + i * 16 + 16].split(b"\0")[0].decode("latin-1")
        off = be(d, be(d, recs + i * 4, 4), 4)
        blob = shpg_at(d, off)
        if blob is not None:
            out.append((name, off, blob))
    return out


def find_textures(files_dir, path_filter=None):
    """Yields (copy, blob) for every shape file on the disc. A copy is a dict:
    file (disc path), entry, pack, texture (name, or None), offset, kind."""
    for root, dirs, names in os.walk(files_dir):
        dirs.sort()
        for fname in sorted(names):
            path = os.path.join(root, fname)
            rel = os.path.relpath(path, files_dir).replace(os.sep, "/")
            if path_filter and path_filter not in rel:
                continue
            with open(path, "rb") as f:
                d = f.read()
            if b"SHPG" not in d:
                continue
            entries = read_viv(d) if fname.lower().endswith(".viv") else None
            if entries is None:
                for i, (off, blob) in enumerate(scan_shpg(d)):
                    named = off == 0 and len(blob) == len(d)
                    yield dict(file=rel, entry=None, pack=None,
                               texture=os.path.splitext(fname)[0] if named else None,
                               offset=off, index=i, kind="loose" if named else "embedded"), blob
                continue
            for ename, ed in entries:
                if b"SHPG" not in ed:
                    continue
                ext = os.path.splitext(ename)[1].lower()
                if ext == ".tpk" and ed[:4] == b"TPAC":
                    for i, (tname, off, blob) in enumerate(read_tpk(ed)):
                        yield dict(file=rel, entry=ename, pack=ename, texture=tname,
                                   offset=off, index=i, kind="tpk"), blob
                    continue
                for i, (off, blob) in enumerate(scan_shpg(ed)):
                    named = ext == ".gsh" and off == 0 and len(blob) == len(ed)
                    yield dict(file=rel, entry=ename, pack=None,
                               texture=os.path.splitext(ename)[0] if named else None,
                               offset=off, index=i, kind="gsh" if named else "embedded"), blob


def shape_info(blob):
    """(format, width, height, mip count, palette type or None) of a shape file."""
    s = be(blob, 0x14, 4)
    fmt, pal = blob[s], be(blob, s + 1, 3)
    width, height = be(blob, s + 4, 2), be(blob, s + 6, 2)
    mips = (blob[s + 0xE] >> 4) + 1
    paltype = None
    if fmt in (0x18, 0x19) and pal and s + pal + 0x10 <= len(blob):
        paltype = blob[s + pal]
    return fmt, width, height, mips, paltype


def content_hash(blob):
    """Hash of what the texture is: format, size, texels and palette. Leaves
    out the file header and the trailing name record, which differ between
    copies of one image (a .gsh's directory name, say)."""
    s = be(blob, 0x14, 4)
    fmt, pal = blob[s], be(blob, s + 1, 3)
    w, h = be(blob, s + 4, 2), be(blob, s + 6, 2)
    tw, th, bpp = TILES[fmt]
    n = ((w + tw - 1) // tw) * ((h + th - 1) // th) * tw * th * bpp // 8
    key = blob[s:s + 1] + blob[s + 4:s + 8] + blob[s + 0x10:s + 0x10 + n]
    if fmt in (0x18, 0x19) and pal:
        # as many entries as it has, in whole blocks of 8 (render/content_key.h)
        size = min((be(blob, s + pal + 4, 2) + 7) // 8 * 16, 32 if fmt == 0x18 else 512)
        key += blob[s + pal:s + pal + 1] + blob[s + pal + 0x10:s + pal + 0x10 + size]
    return hashlib.sha1(key).hexdigest()[:16]


# --- Decoding ---------------------------------------------------------------


def x5(v):
    return (v << 3 | v >> 2) & 255


def x6(v):
    return (v << 2 | v >> 4) & 255


def x3(v):
    return (v << 5 | v << 2 | v >> 1) & 255


def rgb565(v):
    return (x5(v >> 11 & 31), x6(v >> 5 & 63), x5(v & 31))


def rgb5a3(v):
    if v & 0x8000:
        return bytes((x5(v >> 10 & 31), x5(v >> 5 & 31), x5(v & 31), 255))
    return bytes(((v >> 8 & 15) * 17, (v >> 4 & 15) * 17, (v & 15) * 17, x3(v >> 12 & 7)))


def palette_colors(paltype, data, n):
    """n RGBA colors (4-byte bytes) from big-endian palette entries."""
    out = []
    for i in range(n):
        v = be(data, i * 2, 2) if i * 2 + 2 <= len(data) else 0
        if paltype == 0x30:  # IA8: alpha in the high byte, intensity low
            out.append(bytes((v & 255, v & 255, v & 255, v >> 8)))
        elif paltype == 0x31:
            out.append(bytes(rgb565(v) + (255,)))
        else:
            out.append(rgb5a3(v))
    return out


# 2-bit CMPR indices of one byte (one row of a 4x4 block), leftmost first.
_IDX = [((b >> 6) & 3, (b >> 4) & 3, (b >> 2) & 3, b & 3) for b in range(256)]


def cmpr_block(blk):
    """One 4x4 CMPR sub-block (8 bytes) as four 16-byte RGBA rows."""
    c0, c1 = be(blk, 0, 2), be(blk, 2, 2)
    r0, g0, b0 = rgb565(c0)
    r1, g1, b1 = rgb565(c1)
    if c0 > c1:
        cols = (bytes((r0, g0, b0, 255)), bytes((r1, g1, b1, 255)),
                bytes(((5 * r0 + 3 * r1) >> 3, (5 * g0 + 3 * g1) >> 3, (5 * b0 + 3 * b1) >> 3, 255)),
                bytes(((3 * r0 + 5 * r1) >> 3, (3 * g0 + 5 * g1) >> 3, (3 * b0 + 5 * b1) >> 3, 255)))
    else:
        mid = ((r0 + r1) >> 1, (g0 + g1) >> 1, (b0 + b1) >> 1)
        cols = (bytes((r0, g0, b0, 255)), bytes((r1, g1, b1, 255)),
                bytes(mid + (255,)), bytes(mid + (0,)))
    return tuple(b"".join(cols[i] for i in _IDX[blk[4 + y]]) for y in range(4))


def decode(blob):
    """(width, height, RGBA bytes) of a shape file's top level."""
    s = be(blob, 0x14, 4)
    fmt, pal = blob[s], be(blob, s + 1, 3)
    w, h = be(blob, s + 4, 2), be(blob, s + 6, 2)
    tw, th, bpp = TILES[fmt]
    bx, by = (w + tw - 1) // tw, (h + th - 1) // th
    pw, ph = bx * tw, by * th  # padded to whole tiles
    stride = pw * 4
    out = bytearray(stride * ph)
    data = blob[s + 0x10:]
    need = bx * by * tw * th * bpp // 8
    if len(data) < need:
        data = data + bytes(need - len(data))
    p = 0
    if fmt == 0x1E:
        cache = {}
        for ty in range(by):
            for tx in range(bx):
                for sub in range(4):
                    blk = data[p:p + 8]
                    p += 8
                    rows = cache.get(blk)
                    if rows is None:
                        rows = cache[blk] = cmpr_block(blk)
                    o = (ty * 8 + (sub >> 1) * 4) * stride + (tx * 8 + (sub & 1) * 4) * 4
                    for row in rows:
                        out[o:o + 16] = row
                        o += stride
            if len(cache) > 100000:
                cache.clear()
    elif fmt in (0x18, 0x19):
        n = 16 if fmt == 0x18 else 256
        paltype = blob[s + pal] if pal and s + pal + 0x10 <= len(blob) else 0x32
        cols = palette_colors(paltype, blob[s + pal + 0x10:] if pal else b"", n)
        for ty in range(by):
            for tx in range(bx):
                if fmt == 0x18:
                    tile = data[p:p + 32]
                    idx = [v for b in tile for v in (b >> 4, b & 15)]
                    p += 32
                else:
                    idx = data[p:p + 32]
                    p += 32
                o = ty * th * stride + tx * tw * 4
                for y in range(th):
                    out[o:o + tw * 4] = b"".join(cols[i] for i in idx[y * tw:(y + 1) * tw])
                    o += stride
    elif fmt == 0x14:
        for ty in range(by):
            for tx in range(bx):
                o = ty * 4 * stride + tx * 16
                for y in range(4):
                    out[o:o + 16] = bytes(c for x in range(4)
                                          for c in rgb565(be(data, p + (y * 4 + x) * 2, 2)) + (255,))
                    o += stride
                p += 32
    elif fmt == 0x16:
        for ty in range(by):
            for tx in range(bx):
                ar, gb = data[p:p + 32], data[p + 32:p + 64]
                p += 64
                o = ty * 4 * stride + tx * 16
                for y in range(4):
                    row = bytearray(16)
                    for x in range(4):
                        i = (y * 4 + x) * 2
                        row[x * 4:x * 4 + 4] = (ar[i + 1], gb[i], gb[i + 1], ar[i])
                    out[o:o + 16] = row
                    o += stride
    if pw != w or ph != h:
        out = b"".join(out[y * stride:y * stride + w * 4] for y in range(h))
    return w, h, bytes(out)


def png(w, h, rgba):
    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))
    rowlen = w * 4
    raw = b"".join(b"\0" + rgba[y * rowlen:(y + 1) * rowlen] for y in range(h))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))


def write_png(job):
    path, blob = job
    w, h, rgba = decode(blob)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(png(w, h, rgba))
    return path


# --- Naming -----------------------------------------------------------------


def safe(name):
    return re.sub(r"[^A-Za-z0-9._ -]", "_", name).strip() or "_"


def png_name(c):
    """Path of a copy's PNG under the output folder (without collision fixes)."""
    if c["kind"] == "loose":
        return os.path.splitext(c["file"])[0] + ".png"
    if c["kind"] == "tpk":
        return "%s/%s/%s.png" % (c["file"], safe(c["entry"]), safe(c["texture"]))
    if c["kind"] == "gsh":
        return "%s/%s.png" % (c["file"], safe(os.path.splitext(c["entry"])[0]))
    where = c["file"] + ("/" + safe(c["entry"]) if c["entry"] else "")
    return "%s/%03d_%06x.png" % (where, c["index"], c["offset"])


NAMED_FIRST = {"tpk": 0, "gsh": 0, "loose": 0, "embedded": 1}


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--disc", default=default_disc(), help="extracted disc (default %(default)s)")
    ap.add_argument("--out", default=os.path.join(REPO, "build", "textures"),
                    help="output folder (default %(default)s)")
    ap.add_argument("--list", action="store_true", help="only print the survey")
    ap.add_argument("--filter", help="only disc paths containing this")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 1, help="decoding processes")
    args = ap.parse_args()

    files_dir = args.disc
    if os.path.isdir(os.path.join(files_dir, "files")):
        files_dir = os.path.join(files_dir, "files")
    if not os.path.isdir(files_dir):
        sys.exit("no disc at %s (pass --disc)" % args.disc)

    copies = collections.defaultdict(list)  # hash -> [copy]
    blobs = {}
    order = []
    scanned = 0
    for root, _, names in os.walk(files_dir):
        scanned += sum(1 for n in names if not args.filter
                       or args.filter in os.path.relpath(os.path.join(root, n), files_dir))
    for c, blob in find_textures(files_dir, args.filter):
        h = content_hash(blob)
        if h not in blobs:
            blobs[h] = blob
            order.append(h)
        copies[h].append(c)

    info = {h: shape_info(blobs[h]) for h in order}
    ncopies = sum(len(v) for v in copies.values())
    holders = {c["file"] for v in copies.values() for c in v}
    print("%d files scanned, %d hold textures" % (scanned, len(holders)))
    print("%d texture copies, %d distinct" % (ncopies, len(order)))
    kinds = collections.Counter(c["kind"] for v in copies.values() for c in v)
    print("copies by kind: " + ", ".join("%s %d" % kv for kv in kinds.most_common()))
    fmts = collections.Counter(FORMATS[info[h][0]] for h in order)
    print("distinct by format: " + ", ".join(
        "%s %d (%d%%)" % (k, n, round(100 * n / len(order))) for k, n in fmts.most_common()))
    pals = collections.Counter(PALETTES.get(info[h][4], "none")
                               for h in order if info[h][0] in (0x18, 0x19))
    if pals:
        print("palettes (C4/C8): " + ", ".join("%s %d" % kv for kv in pals.most_common()))
    sizes = collections.Counter("%dx%d" % info[h][1:3] for h in order)
    print("distinct by size: " + ", ".join("%s %d" % kv for kv in sizes.most_common(12))
          + (", ..." if len(sizes) > 12 else ""))
    print("largest: " + ", ".join(sorted({"%dx%d" % info[h][1:3] for h in order},
                                         key=lambda s: -int(s.split("x")[0]) * int(s.split("x")[1]))[:6]))
    print("with mipmaps: %d" % sum(1 for h in order if info[h][3] > 1))
    if args.list:
        return

    used = set()
    entries = []
    jobs = []
    for h in order:
        best = min(copies[h], key=lambda c: NAMED_FIRST[c["kind"]])
        name = png_name(best)
        stem, n = name[:-4], 2
        while name.lower() in used:
            name = "%s~%d.png" % (stem, n)
            n += 1
        used.add(name.lower())
        fmt, w, hgt, mips, paltype = info[h]
        entries.append(dict(
            hash=h, png=name, width=w, height=hgt, format=FORMATS[fmt],
            palette=PALETTES.get(paltype) if fmt in (0x18, 0x19) else None, mips=mips,
            copies=[dict(archive=c["file"], entry=c["entry"], pack=c["pack"],
                         texture=c["texture"], offset=c["offset"], kind=c["kind"])
                    for c in copies[h]]))
        jobs.append((os.path.join(args.out, name), blobs[h]))

    os.makedirs(args.out, exist_ok=True)
    done = 0
    with concurrent.futures.ProcessPoolExecutor(max_workers=max(1, args.jobs)) as pool:
        for _ in pool.map(write_png, jobs, chunksize=16):
            done += 1
            if done % 500 == 0 or done == len(jobs):
                print("\r%d/%d PNGs" % (done, len(jobs)), end="", flush=True)
    print()
    with open(os.path.join(args.out, "index.json"), "w") as f:
        json.dump(dict(disc=files_dir, textures=entries), f, indent=1)
    print("wrote %s and index.json" % args.out)


if __name__ == "__main__":
    main()
