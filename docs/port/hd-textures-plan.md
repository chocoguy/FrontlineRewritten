# HD textures: upscaling on the player's Mac (FRM4)

Plan approved 2026-12-30, complete the same day. How it works, and what to mind in new code, is in [0025](../architecture/0025-hd-textures.md); this is how it was built.

## Context

HD textures exist today only for developers: `extract_textures.py` dumps the disc, `upscale_textures.py` runs PyTorch under chaiNNer's Python, and the game picks the PNGs up from `build/textures_up` (967 MB). Nothing can ship, because the PNGs are derived from the disc, and a player would need Python and the models.

FRM4 says HD upscaling happens at the user's end. So the launcher gets an **HD textures** section: press a button, the Mac upscales the player's own disc natively, and the game uses the result. No Python, and nothing derived from the disc in git.

**Your choices**
- One quality, the model called Fast below (PBRify SPAN V4, built in). Best (UltraSharpV2) was dropped on 2026-12-30, after U0: it has the "AI upscaled" look. With it went the download, the second engine and step U5.
- Play pauses the upscaling. It resumes the next time the launcher is open.
- Levels only: `DATA/1`–`7`, 6,589 textures. Menus, mission logs and loading screens stay the disc's.

**My assumptions**
- macOS only for now, as agreed 2026-12-19. The core avoids Mac-only APIs so iOS and tvOS can follow.
- One step per turn; you look and commit after each.

## What I measured or looked up

| | Fast: PBRify SPAN V4 | Best: UltraSharpV2 |
|---|---|---|
| Made for | 2000s game textures, removes compression itself | general images |
| Licence | CC0: can be in the repo | CC BY-NC-SA 4.0: separate download |
| Size | 9 MB (about half at fp16) | 140 MB |
| Whole disc on this M5 | not measured, expected minutes (U0 measures it) | about 1 hour (your 19 December runs) |

- Older Macs will take several times longer on Best, so pause and resume must be solid.
- **Result size:** about 810 MB per quality as ASTC 4×4 with mipmaps. The largest level archive needs about 124 MB on the GPU, against about 496 MB as today's RGBA8.
- **Encoder:** Apple ships one in the SDK (`AppleTextureEncoder.h`, `libate`) for ASTC 4×4 on macOS, iOS and tvOS. No third-party code.

## Design

**One engine, on MPSGraph.** The model is built as a graph from a weights file (safetensors), which needs no conversion toolchain, unlike Core ML.

**New code in `platform/src/upscale/`**

| File | Does |
|---|---|
| `disc_textures.cpp` | Walks `files/DATA/1`–`7`: `.viv` entries, `.tpk` names, embedded `SHPG` shapes. Gives each distinct texture its key, scale and padding. Port of `find_textures` and `plan()` |
| `prepare.cpp` | Bleed, pad (wrap, mirror, edge), crop, area resize, cutout threshold. Port of `Job` |
| `span.mm` | The weights and the graph |
| `encode.mm` | Mipmaps and ASTC blocks |
| `pack.cpp` | The result file: append-only data plus an index |
| `job.mm` | Runs it all on its own thread: start, pause, progress, time left |

**Reused as is**
- `DecodeTexture`, `Downsample`, `AlphaTestCoverage`, `KeepCoverage` (`texture_decode.cpp`)
- `ContentKey` (`replace.mm`), so keys match what the game looks up
- `ReadViv` moves from `tests/datacheck/viv.cpp` into the platform; datacheck uses it from there

**Rules carried over from the Python tool:** 4× for weapons, characters, props and sprites; 2× for level geometry; textures of 8 px or less only resized; alpha run through the model as gray.

**Skip list:** `content/upscale/skip.json`, by content key. It starts with the muzzle flash you rejected.

**The pack:** `~/Library/Application Support/Frontline Rewritten/Textures/`. A texture's data is written before its index entry, so quitting or crashing loses at most the current batch. The game maps the file and uploads the blocks directly, with no PNG decoding during a level load.

**Which replacement wins:** our own pictures (`content/hud`) → `FRONTLINE_TEXTURES` folders → hand-made textures → the pack → `build/textures_up` → the app's `Resources/textures`. Hand-made art overrides the pack, which leaves room for the "Fun" pack. (Changed after U0: 13 PNGs in `build/textures_up` are hand-made, and the first order would have hidden them. U3 gives them a folder of their own.) 1999 mode still ignores all of them, and F2 still compares live.

**Launcher (Mac `SetupView`), a section under Picture**
- *Before:* an "Upscale Textures" button, and the disk space needed.
- *During:* a progress bar with count and time left, and Pause. The Mac is kept from idle sleep.
- *After:* Textures: Original / HD, and "Delete…" showing the size.
- Not enough disk space and no disc each get a plain message.

## U0 results (2026-12-30)

41 textures, compared in `build/hd-textures-u0/` (sheets 1 to 7; derived from the disc, so not in git).

- **Speed, M5, PyTorch:** SPAN takes in 3.7 to 5.6 MP/s in batches of 144 px and up, so the disc's 94.6 MP is roughly 20 to 30 seconds of GPU time (worked out, not run). fp16 is within 5/255 of fp32. UltraSharpV2 took 41.6 s for the sample, against SPAN's 3.2 s.
- **SPAN's look:** clearly sharper than the original, with a fine grain; softer than UltraSharpV2. Two flaws, both fixed in the trial (sheet 7):
  - *Color:* it drifts pinkish, up to 4/255 on a texture's average. Fix: add back the blurred difference from the original (Gaussian, 3 texels). Left over: under 1/255.
  - *Cutout edges:* they stay stair-stepped. Fix: enlarge the original's alpha (a 0.7-texel blur, then bicubic, then threshold) instead of running it through the model. Soft alpha still goes through the model, which is sharper there.
- **Deblocking matters for UltraSharpV2:** without it the model sharpens the compression blocks (grenade body, pistol slide) and most textures come out not much sharper than SPAN's.
- **Hand-made textures** in `build/textures_up`: nine ammo and item pictures and `US7_LEFT` in 1_1, three in `4_2_ART.cpt`.

## Steps

**U0. Look and speed (nothing native yet).** Save this plan as `docs/port/hd-textures-plan.md`. Run about 40 varied textures through the existing Python tool and make one sheet: original, SPAN, UltraSharpV2, and UltraSharpV2 with your deblock pass. Measure SPAN's speed.
- Needs one download: `4x-PBRify_UpscalerSPANV4.pth` (9 MB, from the source OpenModelDB links to). Approving this plan covers it.
- **You decide** (decided: SPAN only): is SPAN good enough for Fast, and does Best need the deblock model? That model is CC BY-NC 4.0 and another 67 MB. If it's needed, it becomes a third, simple graph and part of the Best download, and we agree where to host the converted weights.

**U1. Disc reader, preparation and pack.** No GPU. New test `tests/upscaletest`. **Done 2026-12-30:**
- `platform/src/upscale/` has `disc_textures`, `prepare` (with both of U0's fixes) and `pack`; `ReadViv` is in `platform/src/archive/`, `ContentKey` in `render/content_key`.
- All 6,589 textures come out with the dump's keys and pixels, and the 6,542 in the upscaler's logs with the Python tool's scale, edges and alpha. Reading the disc takes about 2 s, preparing and finishing everything 2 to 6 s (M5).
- Cutouts keep the share of texels that's solid (the trial's plain threshold could lose wires one texel wide).
- *A bug found on the way:* 126 textures have palettes shorter than 16 or 256 colors, and the game's key hashed past them into whatever came next in memory. So their replacements never showed. The key now takes the palette's own length. Four windows in `shine.json` had keys made that way, and have their true ones now.

**U2. Fast engine.** `tools/convert_upscale_model.py` writes the fp16 weights into `content/upscale/`, with the licence. The SPAN graph, the job, and a command-line target `frontline_upscale` to run it without the launcher. **Done 2026-12-30:**
- `span.mm` (the graph), `encode.mm` (ASTC, with Apple's encoder), `job.mm` (start, stop, status), `apps/upscale` (`frontline_upscale`). The weights are 856 KB: only the one convolution each trained branch folds into is kept. No `safetensors.cpp`: `span.mm` reads the file itself.
- **The whole disc takes 19 s on this M5** (6,588 textures: all but the muzzle flash), 812 MB on disk, at most 560 MB of memory. Stopping takes under 0.1 s.
- The model is within 1/255 of PyTorch (61 dB; `frontline_upscaletest`, with `tests/upscaletest/span_reference.bin`). Finished textures are a median 45.7 dB from U0's trial, ASTC included.
- A run stopped and gone on with gives the same bytes as one that wasn't. A second copy, a folder that can't be written and a missing disc each fail with their own reason. A full disk is checked for but wasn't tried.
- To run it: `ninja -C build/release frontline_upscale`, then `build/release/apps/upscale/frontline_upscale orig/GMFE69/disc build/hd-pack`; `--export build/hd-pack <folder>` writes PNGs to look at. After a change to the model or to what comes out, raise `kRecipe` (`job.h`).

**U3. The game reads the pack.** Changes in `replace.mm` (lookup and order) and `Replacement()` in `textures.mm` (ASTC textures). First step where you can play with it. **Done 2026-12-30:**
- `replace.mm` looks a texture up in the pack after `FRONTLINE_TEXTURES` and the hand-made ones, before `build/textures_up`; `textures.mm` gives its blocks to the GPU as they are. The app looks in `Application Support/Frontline Rewritten/Textures`; `FRONTLINE_HD_TEXTURES=<folder>` overrides it, `off` leaves it out.
- The 13 hand-made PNGs were copied to `build/textures_made` (same paths as the dump). Put new ones there.
- In all 19 stages every replaced texture comes from the pack (44 to 639 a stage), and 4_2 has its three hand-made posters. 1999 mode has none.
- 2_3 at 1080 lines (337 textures): 540 MB of memory with the disc's own, 565 with the pack, 675 with the PNGs. The slowest second of loading runs at 16.5, 17.3 and 14.0 fps; with the PNGs the next one is slow too. 60 fps after that with all three.
- Off is as it was: the same frame of 1_1 from this build and the last commit differs only by the rifle's sway, as two runs of one build do.
- Not tried: F2 in the app.

**U4. The launcher.** Bridge calls in `FrontlineBridge.h/.mm`, `apps/shared/HdTextures.swift` for the state, the section in `SetupView.swift`, keys in `SettingsKeys.swift`. `Game.start()` pauses the job, waits for the current batch and frees the model before the game starts. **Done 2026-12-30:**
- `HdTextures.swift` (the state) and `HdTexturesSection.swift`, both in `apps/macos/Sources` rather than shared, since only the Mac has it so far. The pack's folder also keeps `textures.total`, so the launcher knows how far it has got without reading the disc.
- Play stops the work and leaves it marked as unfinished, and it goes on when the app next opens. The player's own Pause doesn't go on by itself.
- `Textures: Original / HD` shows once there are any. It sets what F2 starts from.
- `frontline_launchertest` runs the real section's code through all of it on the disc (24 s): made, paused, gone on with, Play, finished, deleted, no disc, and a full disk (a 200 MB disk image). Given a folder, it draws the section in each state.
- Not tried: clicking it in the app itself.

**U5** was Best's engine and download: dropped.

**U6. Finish.** ADR 0025, `docs/port/texture-replacements.md`, README, ROADMAP (FRM4), `third_party`-style credits for the model, full smoke run. **Done 2026-12-30:**
- Every stage plays with HD on (3,969 textures from the pack) and with every replacement off (none).
- Of the game's 4,979 compiled functions one differs from the commit before U1: `CTexture::Set`, which passes the palette's own length. `tools/codecheck.py` had never compared the first function of each file (391 of them, that one included); it does now.

## Verification

- **U1:** against the dump's `index.json`: same keys, scale and padding for every texture in `DATA/1`–`7`, and the same decoded pixels. The pack survives being cut off at any byte.
- **U2:** the native output matches PyTorch on a fixed set of textures (target 45 dB PSNR or better, no visible difference). Wall time and peak memory for the whole disc.
- **U2:** stop and rerun `frontline_upscale` mid-way: it carries on, and the final pack equals an uninterrupted one.
- **U3:** headless with `FRONTLINE_WARP`, `FRONTLINE_TEXTURES_TRACE=1` and display dumps: HD textures appear, off is identical to today's picture. `FRONTLINE_PERF=1`: 60 fps at 1080p, and a smaller dip at level load than PNGs give (48 to 39 fps).
- **U4:** in the app: start, pause, quit, reopen, Play midway, delete, no disk space. You check the look and feel.
- **U6:** `smoke.py` over all stages with the pack on and off, `codecheck.py`, all native tests. Independent runs go side by side, and disk use is checked before and after.

## Risks

- **ASTC could show on smooth gradients or cutout edges.** Checked in U3; the fallback is RGBA8 for just those textures.

Sources: [PBRify SPAN V4](https://openmodeldb.info/models/4x-PBRify-UpscalerSPANV4), [UltraSharpV2](https://openmodeldb.info/models/4x-UltraSharpV2), [UltraSharpV2 files](https://www.huggingface.co/Kim2091/UltraSharpV2/tree/main), [BC1-smooth2](https://openmodeldb.info/models/1x-BC1-smooth2)
