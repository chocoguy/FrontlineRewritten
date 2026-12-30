# 0025: HD textures

**Status:** accepted and done 2026-12-30 · **Covers:** ROADMAP FRM4 (HD upscaling at the user's level). How each step was built and checked is in [hd-textures-plan.md](../port/hd-textures-plan.md).

## Problem

The levels' textures are mostly 128 texels across, in the console's compressed format. Upscaled ones look much better, but they're made from the disc's pictures, so they can't be given out. Until now they took Python, a few hundred MB of models and an hour.

## Decision

**The launcher upscales the player's own disc on their Mac, with a small model that's part of the app. The game draws the results as they are on the disk.**

| Part | Where | What it does |
|---|---|---|
| Finding them | `platform/src/upscale/disc_textures.cpp` | Every distinct texture of `DATA/1` to `DATA/7`: its content key, how much larger it's made, and what's past its edges |
| Before and after the model | `prepare.cpp` | Fills the color under clear texels, pads, takes the model's drift in color back out, enlarges cutouts from their own alpha |
| The model | `span.mm`, `content/upscale/span.safetensors` | PBRify's SPAN (CC0, 856 KB), as an MPSGraph on the GPU |
| Blocks | `encode.mm` | Mipmaps, then ASTC 4 x 4 with Apple's encoder |
| Keeping them | `pack.cpp` | One file that only grows, and an index beside it |
| The work | `job.mm` | A thread of its own that can stop at any time and go on from there |
| The game | `replace.mm`, `textures.mm` | Looks a texture up by content key, and gives the mapped blocks to the GPU |
| The launcher | `apps/macos/Sources/HdTextures*.swift` | Makes them, shows how far it is, turns them on and off, deletes them |

- **By what a texture is.** The content key (`render/content_key.h`) is the same on the disc, in memory and in the dump. One upscaled texture stands for every copy.
- **A texture is on the disk before its record is.** Whatever ends the program, the index lists only whole ones.
- **Play comes first.** It stops the work, and the game has the GPU to itself and uses what's done.
- **Hand-made ones go before the pack:** `FRONTLINE_TEXTURES`, then `build/textures_made`. Our own pictures (`content/hud`) go before everything.

## Rejected

- **UltraSharpV2,** the model used before. It has the "AI upscaled" look, takes about an hour, and its license doesn't allow it in the app as it is.
- **Core ML.** It needs its own tools to convert the model, and MPSGraph runs this one from a plain file.
- **Apple's own super resolution** (VideoToolbox). It's made for photos and video, and isn't on the Apple TV.
- **Menus, mission logs and loading screens.** They have words painted in, which any model garbles.

## Writing new code

- **Changing what comes out** (the model, `prepare.cpp`, `encode.mm`) needs `kRecipe` in `job.h` raised, or old packs stay in use.
- **A texture that looks wrong upscaled** goes in `content/upscale/skip.json`, by its content key. Those who have it keep it until the recipe changes.
- **Something that reads a texture's texels back** must not take them from what `TextureFor` gives: that may be compressed, and larger than the disc's.
- **A palette has its own length.** `NativeTexturePalette` takes how many entries it really has. Reading 16 or 256 regardless is what kept 126 textures from ever being replaced.

## Checking

- `frontline_upscaletest [disc [dump [upscaled]]]`: the pieces, the model against PyTorch, the pack cut off at every byte, and every texture on the disc against the Python tools.
- `frontline_launchertest <disc>`: the launcher's section through all it does, for real.
- `frontline_upscale <disc> <folder>` does the same work from the command line, and `--export` writes PNGs to look at.
- `FRONTLINE_HD_TEXTURES=<folder>` (or `off`) picks the pack, `FRONTLINE_TEXTURES=off` turns every replacement off, and `FRONTLINE_TEXTURES_TRACE=1` names each as it loads. F2 switches them in the Mac app.

## Limits

- **Timed on an M5 only:** 19 seconds, 812 MB, at most 560 MB of memory.
- **iPhone, iPad and Apple TV don't make them themselves.** An Apple TV app can only keep files in Caches, which the system may empty. So `tools/tvos/port` makes them on the Mac as it builds, with the same code (`apps/upscale`), and they're in the app ([0026](0026-iphone-and-apple-tv.md)).
- **Another app version may make them again,** when the recipe changes.
