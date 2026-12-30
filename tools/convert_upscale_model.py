#!/usr/bin/env python3
"""Make the HD textures' model file, content/upscale/span.safetensors.

    tools/convert_upscale_model.py [model.pth] [--out FILE]

The model is 4x-PBRify_UpscalerSPANV4 by Kim2091 (CC0), a SPAN network, as a PyTorch
file: https://openmodeldb.info/models/4x-PBRify-UpscalerSPANV4 (put it in tools/upscale/).
Training gives each convolution several branches. They're one 3x3 convolution in the end,
so only that is kept, in 16-bit floats: under 1 MB instead of 9. platform/src/upscale/span.mm
reads it: every convolution's NAME.weight (out, in, height, width) and NAME.bias.

If the model changes, so does what it makes: raise kRecipe in platform/src/upscale/job.h.

Needs torch and spandrel, like upscale_textures.py, and finds them the same way.
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import upscale_textures as up  # noqa: E402  (runs this again under chaiNNer's Python if it must)

import torch  # noqa: E402
from safetensors.torch import save_file  # noqa: E402
from spandrel import ModelLoader  # noqa: E402


def write_reference(model, path):
    """The 24 x 16 picture of TestModel (tests/upscaletest/model.mm) through the model, as RGB bytes."""
    x = torch.tensor([[[(x * (7 + 4 * c) + y * (13 - 3 * c) + x * y * (c + 1)) % 256 / 255 for x in range(24)]
                       for y in range(16)] for c in range(3)], dtype=torch.float32)
    with torch.inference_mode():
        y = model(x[None])[0].clamp(0, 1).permute(1, 2, 0)
    with open(path, "wb") as f:
        f.write((y * 255 + 0.5).to(torch.uint8).numpy().tobytes())


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("model", nargs="?", default=os.path.join(up.REPO, "tools", "upscale", "4x-PBRify_UpscalerSPANV4.pth"))
    ap.add_argument("--out", default=os.path.join(up.REPO, "content", "upscale", "span.safetensors"))
    ap.add_argument("--reference", help="also write what PyTorch makes of the test's picture (frontline_upscaletest "
                    "compares our own with it): tests/upscaletest/span_reference.bin")
    args = ap.parse_args()
    desc = ModelLoader().load_from_file(args.model)
    model = desc.model.eval()
    if desc.architecture.id != "SPAN" or desc.scale != 4 or desc.input_channels != 3 or model.is_norm:
        sys.exit("convert_upscale_model: not a 4x SPAN model for RGB, without a mean taken off")
    with torch.inference_mode():
        model(torch.rand(1, 3, 16, 16))  # (which folds the branches into eval_conv)
    tensors = {}
    for name, t in model.state_dict().items():
        if ".eval_conv." in name:
            tensors[name.replace(".eval_conv.", ".")] = t
        elif name.startswith(("conv_cat.", "upsampler.0.")):
            tensors[name.replace("upsampler.0.", "upsampler.")] = t
    tensors = {k: v.half().contiguous() for k, v in sorted(tensors.items())}
    if args.reference:
        write_reference(model, args.reference)
    save_file(tensors, args.out, metadata={"model": "4x-PBRify_UpscalerSPANV4 by Kim2091, CC0-1.0"})
    print(f"wrote {args.out}: {len(tensors)} tensors, {os.path.getsize(args.out)} bytes")


if __name__ == "__main__":
    main()
