# Texture replacements

PNGs that stand in for the disc's textures, at any size. Built 2026-12-19: the loader is `platform/src/render/replace.mm`, hooked into `Texture()` in `textures.mm`.

The launcher's **HD textures** section upscales the levels' textures on the player's own Mac: [hd-textures-plan.md](hd-textures-plan.md). Those are kept in one file (the pack), not as PNGs, and the rest of this page is about the PNGs.

## The pipeline

1. **Dump:** `tools/extract_textures.py` writes every distinct texture as a PNG into `build/textures/`, with `index.json` giving each one's content hash and every place it's used.
2. **Make replacements:** `tools/upscale_textures.py` upscales the numbered folders (`DATA/1` … `DATA/7`) into `build/textures_up/`, at the same paths. Hand-made ones go at the dump path of the texture they replace, in `build/textures_made/` (see Folders).
3. **Play:** the game finds a texture's replacement by its content key and draws the PNG instead.

A replacement has the same shape as the texture it replaces (width to height) at any size: 512×512 for a 128×128 is 4×. Keep the orientation of the dump's PNG.

## How a texture is matched

By what it is, not where it sits. When the game decodes a texture, the loader computes the same key `index.json` gives it: the first 8 bytes of a SHA-1 of the shape format, width, height, top level's texels and, for C4/C8, the palette type and its entries (as many as it has, in blocks of 8, at most 16 or 256; before 2026-12-30 the game always read 16 or 256, so the 126 textures with shorter palettes never matched). These bytes are the same in memory as in the file (texels and palettes stay big-endian). So one PNG covers every copy of a texture: US5 is in `tpk6_1`, `tpk6_2`, the `tpk7`s and the Higgins boat's mesh, and its one PNG reskins all of them.

- Only the formats on the disc are matched (RGB565, RGBA8, C4, C8, CMPR); movie planes never are.
- A texture redrawn often (contents changed within 120 frame copies of its last decode) isn't looked up again, so render targets aren't hashed every frame.
- Replacements are made into GPU textures (RGBA8, with coverage-preserving mipmaps if the original gets them) once per level, shared by every copy, and freed at the level change (`ResetGx`).
- Bicubic filtering uses the replacement's own size; texture coordinates keep the game's.
- The loading, victory and return screens and the briefings' slides are never replaced (`StaysAsItIs`).
- Our own logo and ammo icons (`content/hud/overrides.json`) come before any replacement and are always on: see [menu-plan.md](menu-plan.md), UI2.

## Folders

First found wins, per texture:

| Where | When |
|---|---|
| `FRONTLINE_TEXTURES=<folder>[:<folder>…]` | if set; `0` or `off` turns replacements off |
| `build/textures_made` in the source tree: the ones made by hand | builds with the level editor (`ninja`, `release` presets) |
| the HD textures' pack in `Application Support/Frontline Rewritten/Textures`, or `FRONTLINE_HD_TEXTURES=<folder>` (`off` for none) | if there is one |
| `build/textures_up` in the source tree | builds with the level editor |
| the app's `Resources/textures` | shipped (nothing is bundled yet) |

Which hash each PNG path stands for comes from the dump's `index.json`: `FRONTLINE_TEXTURE_DUMP=<dump folder>`, else the source tree's `build/textures` (editor builds). Without it, the folders' `DATA/<n>/upscale.jsonl` logs are used instead, which only cover what the upscaler wrote.

## Testing

- **In the app** (a `ninja` or `release` build): replacements are on from launch. **F2** turns them off and on live, to compare with the originals.
- `FRONTLINE_TEXTURES_TRACE=1` prints each replacement as it loads; the startup line says how many were found and where.
- `FRONTLINE_PERF=1` adds "N replaced" to the per-second line.

Checked headless on 2026-12-19 with `DATA/1` upscaled: 1_1 loads 104 replacements, 1_2 147, 1_3 154, 1_4 92, none unreadable. Frames show the sharper textures (pistol engraving, hand, crate grain). Play holds 60 fps at 1080p; the second a level loads drops from about 48 to 39 fps, because PNGs are decoded as textures first appear. Memory is flat across a level change. F2 hasn't been tried in the app.

## Not done

- **Compression:** PNG replacements are uncompressed RGBA8 (about 1.4 MB for a 512² with mipmaps). The HD textures' pack is ASTC, a quarter of that, with no decoding at load.
- **Per-level scope:** a replacement applies everywhere its texture is used.
- **Shipping:** nothing is copied into the app; the PNGs are derived from disc art and stay out of git (`build/` is ignored).
- Textures the game samples nearest-filtered without mipmaps keep that filtering, so a large replacement can shimmer when minified.
