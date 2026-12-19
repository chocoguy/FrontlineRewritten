#!/usr/bin/env python3
"""Upscale the texture dump with AI models, one numbered folder at a time.

    tools/upscale_textures.py              every numbered folder (DATA/1 ..
                                           DATA/7) in turn, skipping finished
                                           ones and textures already written
    tools/upscale_textures.py 6            only DATA/6 (D-Day); several may
                                           be given: 6 7
    tools/upscale_textures.py 6 --limit 20 the first 20 textures of DATA/6,
                                           to check the look and the speed
    tools/upscale_textures.py 6 --only tpk6_1
                                           only textures whose dump path
                                           contains "tpk6_1"
    tools/upscale_textures.py --list       what each folder holds and how
                                           far it has got; upscales nothing

Reads build/textures/ (written by tools/extract_textures.py) and writes
build/textures_up/ in the same layout, so a replacement sits at the dump
path of the texture it replaces. DATA/SHELL, DATA/LOADING and the loose
DATA/*.png screens are never touched: those are done by hand.

Models are PyTorch .pth/.safetensors files that spandrel loads (what
chaiNNer uses). Defaults, from tools/upscale/:

    --model    4x-UltraSharpV2.safetensors    the upscaler
    --deblock  1x_BC1-smooth2.pth             run first on CMPR textures
                                              (the console's DXT1) to smooth
                                              its 4x4 block artifacts;
                                              --deblock none to skip

Per texture, from index.json (every place the texture occurs counts; the
largest scale wins):

    4x   weapons, characters, props and sprites: copies in .msh, .tpk,
         .mpk and loose .gsh files
    2x   level geometry: .cpt compartments and .bpd level files (4x from
         the model, then shrunk by area averaging, which looks better than
         a 2x model)
    tiny textures (8 px or less on a side, mostly solid fills) are only
         resized, never run through a model

Edges: textures are padded before the model and the padding cropped after,
so the model sees what lies past each edge. Level geometry repeats across
surfaces, so it is padded by wrapping (no seam where it tiles); models and
sprites by mirroring; skybox faces (*_BK/_DN/_FR/_LF/_RT/_UP) by repeating
the edge.

Alpha: opaque textures run as RGB. Elsewhere the color under fully
transparent texels is filled from the nearest visible ones first (no dark
halos), the alpha runs through the model as gray, and cutout alpha (only 0
and 255 in the dump, as CMPR's 1-bit alpha is) is thresholded back to hard
edges.

Each finished texture is logged to <out>/DATA/<n>/upscale.jsonl (scale,
model, padding, alpha kind), and a finished folder gets a .done file; --redo
starts a folder again. Stop with Ctrl-C at any time: a rerun picks up where
it left off.

Needs torch, spandrel, numpy and OpenCV. Run with a Python that lacks them,
it runs itself again under chaiNNer's bundled Python if chaiNNer is
installed. Uses the Mac's GPU (MPS) when it can.
"""

import argparse
import glob
import json
import os
import re
import sys
import time

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CHAINNER_PYTHON = os.path.expanduser("~/Library/Application Support/chaiNNer/python/python/bin/python3*")


def _need_modules():
    try:
        import cv2  # noqa: F401
        import numpy  # noqa: F401
        import spandrel  # noqa: F401
        import torch  # noqa: F401
    except ImportError as e:
        for python in sorted(glob.glob(CHAINNER_PYTHON)):
            if re.search(r"python3(\.\d+)?$", python) and os.path.realpath(python) != os.path.realpath(sys.executable):
                os.execv(python, [python] + sys.argv)
        sys.exit(f"upscale_textures: {e.name} is missing. Install torch, spandrel, numpy and opencv-python, "
                 "or install chaiNNer (its bundled Python has them).")


_need_modules()

import cv2  # noqa: E402
import numpy as np  # noqa: E402
import torch  # noqa: E402
from spandrel import ImageModelDescriptor, ModelLoader  # noqa: E402

# Scale by the kind of file a copy sits in (the entry's extension; a loose
# or .viv .gsh is kind "gsh").
SCALE_BY_ENTRY = {".msh": 4, ".tpk": 4, ".mpk": 4, ".gsh": 4, ".cpt": 2, ".bpd": 2}
WRAP_ENTRIES = {".cpt", ".bpd"}  # level geometry: textures tile
SKY_FACE = re.compile(r"_(BK|DN|FR|LF|RT|UP)\.png$", re.I)
TINY = 8  # px: at most this on both sides, resize only
PAD = 8  # px of padding around each texture before the model
BLEED_STEPS = 32  # passes of filling transparent texels' color


# --- Planning ---------------------------------------------------------------


def entry_ext(copy):
    if copy["kind"] == "gsh":
        return ".gsh"
    return os.path.splitext(copy["entry"] or "")[1].lower()


def plan(tex):
    """(scale, padding mode) of an index.json texture."""
    exts = {entry_ext(c) for c in tex["copies"]}
    scale = max((SCALE_BY_ENTRY.get(e, 2) for e in exts), default=2)
    if SKY_FACE.search(tex["png"]):
        pad = "edge"
    elif exts & WRAP_ENTRIES and scale == 2:
        pad = "wrap"
    else:
        pad = "reflect"
    return scale, pad


def numbered_folders(dump):
    root = os.path.join(dump, "DATA")
    return sorted((d for d in os.listdir(root) if d.isdigit() and os.path.isdir(os.path.join(root, d))), key=int)


# --- Models -----------------------------------------------------------------


class Model:
    def __init__(self, path, device, batch_pixels, full_precision):
        desc = ModelLoader().load_from_file(path)
        if not isinstance(desc, ImageModelDescriptor) or desc.input_channels != 3:
            sys.exit(f"upscale_textures: {path} is not a 3-channel image model")
        self.name = os.path.basename(path)
        self.scale = desc.scale
        self.minimum = desc.size_requirements.minimum
        # fp16 where the model allows it, else bf16 (DAT models: twice as fast
        # as fp32 on an M-series GPU, within 1/255 on 99% of texels); fp32 on
        # the CPU or when asked
        self.dtype = torch.float32
        if device.type != "cpu" and not full_precision:
            if desc.supports_half:
                self.dtype = torch.float16
            elif desc.supports_bfloat16:
                self.dtype = torch.bfloat16
        self.desc = desc.eval().to(device)
        self.desc.model.to(self.dtype)
        self.device = device
        self.batch_pixels = batch_pixels

    def run(self, images):
        """Runs float32 HxWx3 RGB arrays in 0..1 through the model; returns
        them scaled. Same-sized images go through together, as many as fit in
        batch_pixels (a big batch of a heavy model runs the GPU out of memory
        and crawls)."""
        out = [None] * len(images)
        by_shape = {}
        for i, img in enumerate(images):
            by_shape.setdefault(img.shape, []).append(i)
        for indices in by_shape.values():
            h, w = images[indices[0]].shape[:2]
            batch = max(1, self.batch_pixels // (h * w))
            for b in range(0, len(indices), batch):
                chunk = indices[b:b + batch]
                x = torch.from_numpy(np.stack([images[i] for i in chunk])).permute(0, 3, 1, 2)
                with torch.inference_mode():
                    y = self.desc(x.to(self.device, self.dtype)).float().clamp_(0, 1)
                y = y.permute(0, 2, 3, 1).cpu().numpy()
                for k, i in enumerate(chunk):
                    out[i] = y[k]
        return out


# --- Per texture ------------------------------------------------------------


def bleed(rgb, alpha):
    """Fills the color of fully transparent texels from visible neighbors,
    so a model and the mips don't pull dark or garbage color into edges."""
    known = (alpha > 0).astype(np.float32)
    if known.all() or not known.any():
        return rgb
    color = rgb * known[..., None]
    filled = known.copy()
    for _ in range(BLEED_STEPS):
        if filled.all():
            break
        c = cv2.blur(color, (3, 3), borderType=cv2.BORDER_REFLECT)
        w = cv2.blur(filled, (3, 3), borderType=cv2.BORDER_REFLECT)
        grow = (filled == 0) & (w > 0)
        color[grow] = c[grow] / w[grow][:, None]
        filled[grow] = 1
    if not filled.all():  # unreachable texels: the mean visible color
        color[filled == 0] = rgb[known > 0].mean(axis=0)
    return np.where(known[..., None] > 0, rgb, color)


def pad(img, n, mode):
    widths = ((n, n), (n, n)) + (((0, 0),) if img.ndim == 3 else ())
    return np.pad(img, widths, mode={"wrap": "wrap", "reflect": "symmetric", "edge": "edge"}[mode])


def resize(img, w, h):
    smaller = w < img.shape[1] or h < img.shape[0]
    return cv2.resize(img, (w, h), interpolation=cv2.INTER_AREA if smaller else cv2.INTER_LANCZOS4)


class Job:
    """One texture on its way through: loaded, then run, then written."""

    def __init__(self, tex, dump, out):
        self.tex = tex
        self.src = os.path.join(dump, tex["png"])
        self.dst = os.path.join(out, tex["png"])
        self.scale, self.pad = plan(tex)
        bgra = cv2.imread(self.src, cv2.IMREAD_UNCHANGED)
        if bgra is None:
            raise RuntimeError(f"can't read {self.src}")
        if bgra.ndim == 2:
            bgra = cv2.cvtColor(bgra, cv2.COLOR_GRAY2BGRA)
        elif bgra.shape[2] == 3:
            bgra = cv2.cvtColor(bgra, cv2.COLOR_BGR2BGRA)
        self.h, self.w = bgra.shape[:2]
        rgba = cv2.cvtColor(bgra, cv2.COLOR_BGRA2RGBA).astype(np.float32) / 255.0
        alpha8 = bgra[..., 3]
        if (alpha8 == 255).all():
            self.alpha_kind = "opaque"
        elif np.isin(alpha8, (0, 255)).all():
            self.alpha_kind = "cutout"
        else:
            self.alpha_kind = "soft"
        self.alpha = rgba[..., 3]
        self.rgb = bleed(rgba[..., :3], self.alpha) if self.alpha_kind != "opaque" else rgba[..., :3]
        self.tiny = self.w <= TINY and self.h <= TINY
        self.deblock = tex["format"] == "CMPR" and not self.tiny

    def inputs(self, minimum):
        """The padded images for the model: RGB, then alpha as gray."""
        n = max(PAD, (minimum - min(self.w, self.h) + 1) // 2)
        self.n = n
        out = [pad(self.rgb, n, self.pad)]
        if self.alpha_kind != "opaque":
            out.append(np.repeat(pad(self.alpha, n, self.pad)[..., None], 3, axis=2))
        return out

    def finish(self, outputs, model_scale):
        w, h = self.w * self.scale, self.h * self.scale
        if self.tiny:
            rgb, alpha = resize(self.rgb, w, h), resize(self.alpha, w, h)
        else:
            c = self.n * model_scale
            crop = [o[c:o.shape[0] - c, c:o.shape[1] - c] for o in outputs]
            rgb = resize(crop[0], w, h) if crop[0].shape[:2] != (h, w) else crop[0]
            if self.alpha_kind == "opaque":
                alpha = np.ones((h, w), np.float32)
            else:
                a = crop[1].mean(axis=2)
                alpha = resize(a, w, h) if a.shape != (h, w) else a
        if self.alpha_kind == "cutout":
            alpha = (alpha >= 0.5).astype(np.float32)
        elif self.alpha_kind == "opaque":
            alpha = np.ones((h, w), np.float32)
        rgba = np.dstack([np.clip(rgb, 0, 1), np.clip(alpha, 0, 1)])
        bgra = cv2.cvtColor((rgba * 255.0 + 0.5).astype(np.uint8), cv2.COLOR_RGBA2BGRA)
        os.makedirs(os.path.dirname(self.dst), exist_ok=True)
        tmp = self.dst + ".tmp.png"
        cv2.imwrite(tmp, bgra)
        os.replace(tmp, self.dst)  # a stopped run never leaves half a PNG
        return w, h


def run_chunk(jobs, model, deblock):
    """Deblocks, upscales and writes a list of jobs, batching the models."""
    if deblock is not None:
        todo = [j for j in jobs if j.deblock]
        imgs = [pad(j.rgb, PAD, j.pad) for j in todo]
        for j, o in zip(todo, deblock.run(imgs)):
            j.rgb = o[PAD:PAD + j.h, PAD:PAD + j.w]
    live = [j for j in jobs if not j.tiny]
    flat, owners = [], []
    for j in live:
        for img in j.inputs(model.minimum):
            flat.append(img)
            owners.append(j)
    results = model.run(flat)
    per_job = {}
    for j, r in zip(owners, results):
        per_job.setdefault(id(j), []).append(r)
    for j in jobs:
        j.size = j.finish(per_job.get(id(j), []), model.scale)


# --- Main -------------------------------------------------------------------


def folder_textures(index, folder):
    prefix = f"DATA/{folder}/"
    return [t for t in index if t["png"].startswith(prefix)]


def list_folders(index, dump, out):
    for folder in numbered_folders(dump):
        texs = folder_textures(index, folder)
        done = sum(os.path.exists(os.path.join(out, t["png"])) for t in texs)
        fours = sum(plan(t)[0] == 4 for t in texs)
        state = "finished" if os.path.exists(os.path.join(out, "DATA", folder, ".done")) else f"{done} written"
        print(f"DATA/{folder}: {len(texs)} textures ({fours} at 4x, {len(texs) - fours} at 2x), {state}")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("folders", nargs="*", help="numbered DATA folders (default: all, in order)")
    ap.add_argument("--dump", default=os.path.join(REPO, "build", "textures"))
    ap.add_argument("--out", default=os.path.join(REPO, "build", "textures_up"))
    ap.add_argument("--model", default=os.path.join(REPO, "tools", "upscale", "4x-UltraSharpV2.safetensors"))
    ap.add_argument("--deblock", default=os.path.join(REPO, "tools", "upscale", "1x_BC1-smooth2.pth"),
                    help="1x model run first on CMPR textures, or 'none'")
    ap.add_argument("--batch-pixels", type=int, default=4 * 144 * 144,
                    help="input pixels per model call (default: four padded 128s)")
    ap.add_argument("--fp32", action="store_true", help="full precision (slower; no visible difference)")
    ap.add_argument("--chunk", type=int, default=16, help="textures loaded (and logged) at once")
    ap.add_argument("--only", help="only textures whose dump path contains this")
    ap.add_argument("--limit", type=int, default=0, help="stop after this many textures (a trial)")
    ap.add_argument("--redo", action="store_true", help="redo the folders' textures already written")
    ap.add_argument("--cpu", action="store_true", help="don't use the GPU")
    ap.add_argument("--list", action="store_true", help="show each folder's progress and stop")
    args = ap.parse_args()

    index_path = os.path.join(args.dump, "index.json")
    if not os.path.exists(index_path):
        sys.exit(f"upscale_textures: no {index_path}; run tools/extract_textures.py first")
    with open(index_path) as f:
        index = json.load(f)["textures"]

    if args.list:
        list_folders(index, args.dump, args.out)
        return

    available = numbered_folders(args.dump)
    folders = args.folders or available
    for folder in folders:
        if folder not in available:
            sys.exit(f"upscale_textures: no numbered folder DATA/{folder} (there are {', '.join(available)})")

    device = torch.device("mps" if torch.backends.mps.is_available() and not args.cpu else "cpu")
    model = Model(args.model, device, args.batch_pixels, args.fp32)
    deblock = None if args.deblock == "none" else Model(args.deblock, device, args.batch_pixels * 4, args.fp32)
    if model.scale < 4:
        print(f"note: {model.name} is {model.scale}x; 4x textures are enlarged from its output by Lanczos")
    print(f"{model.name} ({model.scale}x, {str(model.dtype)[6:]})"
          + (f", deblocking CMPR with {deblock.name}" if deblock else "") + f", on {device.type}")

    budget = args.limit or None
    for folder in folders:
        folder_out = os.path.join(args.out, "DATA", folder)
        marker = os.path.join(folder_out, ".done")
        if os.path.exists(marker) and not args.redo and not args.folders:
            print(f"DATA/{folder}: finished before, skipped")
            continue
        texs = folder_textures(index, folder)
        todo = [t for t in texs if args.redo or not os.path.exists(os.path.join(args.out, t["png"]))]
        if args.only:
            todo = [t for t in todo if args.only in t["png"]]
        # similar sizes together, so batches fill
        todo.sort(key=lambda t: (t["height"], t["width"], t["png"]))
        if budget is not None:
            todo = todo[:budget]
        print(f"DATA/{folder}: {len(texs)} textures, {len(todo)} to do")
        os.makedirs(folder_out, exist_ok=True)
        start, done = time.time(), 0
        with open(os.path.join(folder_out, "upscale.jsonl"), "a") as log:
            for c in range(0, len(todo), args.chunk):
                jobs = [Job(t, args.dump, args.out) for t in todo[c:c + args.chunk]]
                run_chunk(jobs, model, deblock)
                for j in jobs:
                    log.write(json.dumps(dict(png=j.tex["png"], hash=j.tex["hash"], width=j.size[0],
                                              height=j.size[1], scale=j.scale, pad=j.pad, alpha=j.alpha_kind,
                                              model=None if j.tiny else model.name,
                                              deblock=deblock.name if deblock and j.deblock else None)) + "\n")
                log.flush()
                done += len(jobs)
                rate = done / max(time.time() - start, 1e-6)
                left = (len(todo) - done) / rate if rate else 0
                print(f"  {done}/{len(todo)}  {rate:.2f}/s  about {left / 60:.0f} min left", flush=True)
        if budget is not None:
            budget -= len(todo)
        if all(os.path.exists(os.path.join(args.out, t["png"])) for t in texs):
            open(marker, "w").close()
            print(f"DATA/{folder}: finished in {(time.time() - start) / 60:.1f} min")
        if budget is not None and budget <= 0:
            break


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        print("\nstopped; run again to carry on", file=sys.stderr)
        sys.exit(130)
