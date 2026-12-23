# GR10: realistic water, drawn by the GPU

Hand-maintained. **Approved 2026-12-23.** The disc's sea on D-Day is two motionless sheets with different 128 x 128 textures, repeating every 17.6 m and 10.2 m, and nine copies of one 21 m surf animation playing in step (`wavesurf.mpk`, `wavefoam*.mpk`: 97 frames, 3.2 s). One surface drawn by the GPU replaces all of it.

## The user's decisions (2026-12-23)

- **D-Day first** (6_1, 6_2), then the other stages with open water.
- **D-Day's sea is rough and gray:** Channel chop, whitecaps farther out, foaming breakers on the sand.
- **It's a toggle in the graphics settings:** Water, Original or Realistic, beside Sky.

## Steps

The user commits after each. W1, W2 and W4 are theirs to look at.

| Step | What | State |
|---|---|---|
| W0 | The setting, `water.json` and its reader, the disc's water left out, the map, a flat plain surface in 6_1 | done 2026-12-23 |
| W1 | Open sea: waves, ripples, sky, color, whitecaps, fog; boats and camera kept dry | |
| W2 | Beach: breakers, foam, wash; the underwater scene; 6_2's sea | |
| W3 | The editor's Water section, and `tools/water_survey.py` | |
| W4 | 1_3 and 1_4 (harbor), 3_1 (river), 2_1, 1_1, 2_2, 5_2; night versions | |
| W5 | Speed, all checks, an ADR, ROADMAP | |

## How it works

- **Settings:** `content/levels/water.json` (format in `platform/src/water_file.h`, fields in `platform/src/render/water.h`), applied in `NativeLevelLightingFor` as a stage loads.
- **Leaving the disc's out:** each strip of the level carries its material's number (`NATIVE_WATER_MATERIAL`). `world.mm` `FindWater` marks the triangles of the water's materials that lie flat at its height, and `WriteIndices` skips them. By triangle, because 6_1's material 167 also makes the walls of the underwater scene. The surf's meshes return early from `CStaticMesh::Draw` (`NativeWaterHides`); their scripts still run.
- **The map** (`water_map.cpp`): the level seen from above, at 0.25 m a cell or up to 2048 cells a side: how far inside the water's edge a place is, how deep, how far from the shore. The water goes on under the shore for `reach`, so its edge is wherever the ground comes through it.
- **Drawing** (`water.mm`): squares of cells around the camera, each twice as coarse as the one inside it, whose corners slide onto the next one's towards the edge. `CWaterBin` puts it after everything solid and before what's blended, in frames where a compartment that had some of the disc's water is drawn.
- **Falling back:** the disc's water with the setting on Original, for a stage without an entry, or if none of its materials are found at the level.

## The stages' water

Found by going through every stage's level geometry. The materials are the shared compartment's, but for 6_2's.

| Stage | Height | Material |
|---|---|---|
| 6_1 | -22.7 | opaque 167, alpha 4, and the surf meshes |
| 6_2 | -7.26 | compartment 13's opaque 0 |
| 1_1, 1_3 | -5.9 | alpha 0 |
| 1_4 | -5.0 | alpha 0 |
| 2_1 | -44.2 to -44.5 | alpha 7 |
| 2_2 | 4.04 | alpha 3 |
| 3_1 | -7.25 | opaque 136 |
| 5_2 | -34.13 | alpha 2 |

## W0: what was checked (2026-12-23)

- **Original is as before,** against the build before (`build/water-reference`), frozen: 1_3 to the last pixel, 3_1 within 4 of 255 everywhere. 6_1 differs no more than two runs of the old build do from each other. 6_2 varies too much between runs to say, and has no entry yet.
- **Realistic in 6_1,** painted magenta, from the boats to the beach: no cracks, gaps or leftovers, and no water inside the boats.
- **1,545 triangles replaced;** the map is 2048 x 861 and takes about 0.12 s at load.
- **The setting:** the real setup screen drawn off screen has the row, and unset, Original and Realistic reach the game. Choosing it by hand wasn't tried.
- **Tests:** `frontline_scenetest` checks the map, the settings file both ways, and that the shaders compile.
- **The game:** `tools/smoke.py --draw-check` passes on all 19 stages and the boot, and drawing changes nothing. Entering 6_1 from another stage and restarting it after a death both bring the water back.
- **The debug build** loads 6_1, 6_2 and 3_1 at 1440 lines with everything on and Metal's checks. (Its map takes 0.9 s, unoptimized.)
- **Not measured yet:** what it costs a frame (W5).

## Switches (development)

| Switch | What it does |
|---|---|
| `FRONTLINE_WATER=original\|realistic` | Over the setting |
