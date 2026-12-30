# GR10: realistic water, drawn by the GPU

Hand-maintained. **Approved and complete 2026-12-23** (decision: [0011](../architecture/0011-water.md)). The disc's sea on D-Day is two motionless sheets with different 128 x 128 textures, repeating every 17.6 m and 10.2 m, and nine copies of one 21 m surf animation playing in step (`wavesurf.mpk`, `wavefoam*.mpk`: 97 frames, 3.2 s). One surface drawn by the GPU replaces all of it.

## The user's decisions (2026-12-23)

- **D-Day first** (6_1, 6_2), then the other stages with open water.
- **D-Day's sea is rough and gray:** Channel chop, whitecaps farther out, foaming breakers on the sand.
- **It's a toggle in the graphics settings:** Water, Original or Realistic, beside Sky.

## Steps

The user commits after each. W1, W2 and W4 are theirs to look at.

| Step | What | State |
|---|---|---|
| W0 | The setting, `water.json` and its reader, the disc's water left out, the map, a flat plain surface in 6_1 | done 2026-12-23 |
| W1 | Open sea: waves, ripples, sky, color, whitecaps, fog; boats and camera kept dry | done 2026-12-23, approved |
| W2 | Beach: breakers, foam, wash; the underwater scene; 6_2's sea | done 2026-12-23, approved |
| W3 | The editor's Water section, and `tools/water_survey.py` | done 2026-12-23, approved |
| W4 | 1_3 and 1_4 (harbor), 3_1 (river), 2_1, 1_1, 2_2, 5_2; night versions | done 2026-12-23, approved |
| W5 | Speed, all checks, an ADR, ROADMAP | done 2026-12-23 |

## How it works

- **Settings:** `content/levels/water.json` (format in `platform/src/water_file.h`, fields in `platform/src/render/water.h`), applied in `NativeLevelLightingFor` as a stage loads.
- **Leaving the disc's out:** each strip of the level carries its material's number (`NATIVE_WATER_MATERIAL`). `world.mm` `FindWater` marks the triangles of the water's materials that lie flat at its height, and `WriteIndices` skips them. By triangle, because 6_1's material 167 also makes the walls of the underwater scene. The surf's meshes return early from `CStaticMesh::Draw` (`NativeWaterHides`); their scripts still run.
- **The map** (`water_map.cpp`): the level seen from above, at 0.25 m a cell or up to 2048 cells a side: how far inside the water's edge a place is, how deep, how far from the beach, and how high the water stands there (a stage can have it at several heights: `also`). The water goes on under the shore for `reach`, so its edge is wherever the ground comes through it.
- **Drawing** (`water.mm`): squares of 64 x 64 cells around the camera, each twice as coarse as the one inside it, whose corners slide onto the next one's towards the edge. Tiles of 8 x 8 that are out of view or have no water are left out, and so are the waves' far sides. `CWaterBin` puts it after everything solid and before what's blended, in frames where a compartment that had some of the disc's water is drawn.
- **Falling back:** the disc's water with the setting on Original, for a stage without an entry, or if none of its materials are found at the level.

- **The waves** (`water_waves.*`): a spectrum of waves, each moving at the speed its length gives it, added up by a Fourier transform on the GPU each frame (Tessendorf's way), in three squares of about 140, 32 and 7 m that each hold the waves of their own lengths. Where the surface folds over itself a crest breaks, and its foam stays a while. Time is the game's (`NativeWaterTick`, from `CScene::Update`), so it stops with the game.
- **Its look** (`water_shader.cpp`): the sky by the angle it's seen at, from a small blurred copy of GR9's cube (the fog's color with the Sky setting on Original), over the water's own color, with light through the crests, and foam in a net the GPU draws once. Gusts, much bigger than the squares, change the ripples and the foam from place to place.
- **Boats** (`calm`, `NativeWaterBoat`): the water is cut out inside the hull as it lies at the waterline, waves are lower beside it, and a moving one has foam along it and a wake. It has to be cut: `dday_higginsboat1`'s deck lies 0.25 m under the water, and the disc's went through it too.
- **The camera:** waves are lower near it, by how far over the water it is.

- **The surf** (`surf`, `surfLength`, `wash`; `SurfAt` in the shader): waves come in along the map's distance from the shore, steep in front, break and run on as foam, lower and lower; each has a size of its own and is stronger along some parts of the beach. The one that's reached the shore runs up it and draws back, over sand that stays dark and shiny. Swell fades out where it's shallow. What's under the water shows through it by its depth (`murk`).
- **What counts as shore:** land of 1,500 square units or more that slopes gently. A wreck or an obstacle stands in the water, which goes right up to it (`kSmallest`, `kSteep`), and no surf breaks on a quay.
- **From below,** the sky shows through the surface where the angle lets it, and past that the water mirrors itself.
- **Through the surface:** what's nearer than the near plane is kept (`MTLDepthClipModeClamp`), and within 0.1 of the surface the game's fog says which side the camera is on, since the script changes it a frame off.

## The stages' water

Found by going through every stage's level geometry. The materials are the shared compartment's, but for 6_2's.

| Stage | Height | Material |
|---|---|---|
| 6_1 | -22.7 | opaque 167, alpha 4, and the surf meshes |
| 6_2 | -7.26 | compartment 13's opaque 0 |
| 1_1 | -5.9 the canal, -5.3 the sea by the lighthouse | alpha 0, opaque 11 |
| 1_3 | -5.9 | alpha 0 |
| 1_4 | -5.0 | alpha 0 |
| 2_1 | -44.2 to -44.7, in steps | alpha 7 |
| 2_2 | 4.04 and, in the upper town, 8.5 to 8.7 | alpha 3 |
| 3_1 | -7.25, and slabs round the piers at -6.0 | opaque 136, alpha 21 |
| 5_2 | -34.13, and a pool at -30.9 | alpha 2 |

## W0: what was checked (2026-12-23)

- **Original is as before,** against the build before (`build/water-reference`), frozen: 1_3 to the last pixel, 3_1 within 4 of 255 everywhere. 6_1 differs no more than two runs of the old build do from each other. 6_2 varies too much between runs to say, and has no entry yet.
- **Realistic in 6_1,** painted magenta, from the boats to the beach: no cracks, gaps or leftovers, and no water inside the boats.
- **1,545 triangles replaced;** the map is 2048 x 861 and takes about 0.12 s at load.
- **The setting:** the real setup screen drawn off screen has the row, and unset, Original and Realistic reach the game. Choosing it by hand wasn't tried.
- **Tests:** `frontline_scenetest` checks the map, the settings file both ways, and that the shaders compile.
- **The game:** `tools/smoke.py --draw-check` passes on all 19 stages and the boot, and drawing changes nothing. Entering 6_1 from another stage and restarting it after a death both bring the water back.
- **The debug build** loads 6_1, 6_2 and 3_1 at 1440 lines with everything on and Metal's checks. (Its map takes 0.9 s, unoptimized.)
- **Not measured yet:** what it costs a frame (W5).

## W1: the open sea (2026-12-23)

- **D-Day's:** waves of 1.05 m (the highest third), the biggest 15 m long, toward the beach at a slant; gray.
- **The waves are right:** `frontline_scenetest` adds them up one by one too: 0.0004 m off at worst, and as high as asked.
- **Looked at:** the whole boat ride, frames 1/12 s apart, and from above: no repeats to be seen, nothing pops, the decks are dry.
- **Cost,** the ride at 1440 lines with 4x MSAA on the M5: 7.4 ms of GPU a frame with it, 6.2 with the disc's (10 s each, one run). 0.3 ms on the game thread.
- **With everything on** in the debug build, and with the original sky and no MSAA: fine.
- **The game:** the smoke test passes on all stages, and drawing changes nothing. With the setting on Original, 3_1 matches the build before (7 of 255 at most), and 1_3 is closer to it than two of its own runs are; five tries of each, since two runs seldom stop at the same moment.

## W2: the beach (2026-12-23)

- **6_1's beach** is a shelf 25 m wide and at most 0.6 m deep, steep behind: swells break at its edge.
- **6_2's sea** was one blank gray plane, seen from the bunker's top. It has the same sea as 6_1 now, with surf.
- **Quick looks:** `FRONTLINE_DEATH_TEST=9` brings the player back in the surf at about 30 s, not 115. `FRONTLINE_WORLD_TOUR_AT` photographs any place, six ways round.
- **Fixed on the way:** the wash climbed the wrecked landing craft, which the map took for shore; the sea floor showed for a frame as the cutscene's camera surfaced (now looked at frame by frame).
- **Original is as before,** to the last pixel in 3_1 and 1_3 (six tries each, three at a time; with more at once they seldom stop at the same moment).
- **Cost** on the beach at 1440 lines with 4x MSAA on the M5: 6.9 ms of GPU a frame, 6.6 with the disc's (9 s each, one run).
- **The game:** the smoke test passes on all stages, and drawing changes nothing. The debug build runs both stages with everything on.

## W3: tuning (2026-12-23)

**In the editor** (developer builds, F1, the Level window's **Water**, below Sky; `platform/src/editor/editor_water.mm`):
- A slider for every field, in groups: Waves, Color, Surf, Where it is. The water changes as one moves, with the game stopped too. A change of where it is waits till the slider's let go: the map is made again (0.15 s; the debug build takes most of a second).
- **Compare** shows the disc's for as long as it's ticked. **The disc's water** is for good, and unticking it brings the stage's settings back.
- **Start from** copies another stage's waves, colors and surf, but not where it is. A stage that shares another's says so, and can be given its own.
- **Save water.json** writes the file; until then edits are kept here, over restarts too. No undo; **Reload** forgets what isn't saved. With nothing unsaved, a restart picks up changes made to the file by hand.
- It says how many of the disc's triangles are replaced, or that none of the materials lie at the height. The lists (materials, meshes, boats, boxes) are changed in the file only, so a stage's first entry is written by hand.

**The survey:** `python3 tools/water_survey.py [stages]` writes `build/water_survey/index.html`: each stage's views with the most water, the disc's beside the new one. It stops the game and goes round the places people walk, and draws each view twice in one run (Compare), so nothing but the water differs. It exits with 1 if a stage has no new water or it's over a third brighter or darker than the disc's. `--at` looks from places of one's own; `3_1.night` is the night version.

| Stage | The water's brightness, of 255 |
|---|---|
| 6_1 | 71 to 85 (+20%), white with foam |
| 6_2 | 110 to 92 (-16%) |

**Checked** (headless, with scripted clicks; not tried in the app):
- Dragging with the game stopped, Compare, The disc's water and back, a height without water, Reload, Save (only what was changed differs), Start from, Make it this stage's own, and an unsaved edit over a restart. The same in the debug build at 1440 lines with Metal's checks.
- Compare shows what the setting on Original does: between two runs in 6_2 only an explosion and specks differ.
- All test programs, and `tools/smoke.py --draw-check` on every stage.
- **Fixed on the way:** `FRONTLINE_EDITOR_LEVEL=1` brought its window to the front every frame, which closed its lists.

## W4: the other stages (2026-12-23)

| Stage | Its water | Brightness, of 255 |
|---|---|---|
| 1_1 | Gray-green canal and sea under the overcast | 56 to 67 (+20%) |
| 1_3, 1_4 | A dark blue harbor under the moon. The disc's was yellow-green in places | 34 to 35, 39 to 44 |
| 2_1 | A still, brown-green canal with the evening sky in it | 43 to 47 (+11%) |
| 2_2 | Nearly black canals, with the lamps in them | 24 to 22 (-7%) |
| 3_1 | A dark river with the clouds' light on it. The disc's was a black sheet | 7 to 19 (past the survey's guard, on purpose) |
| 5_2 | Clear greenish water, the rocks showing through; no sky in it | 25 to 19 (-25%) |

- **Heights:** `also` lists the others a stage has. Each triangle goes to the nearest within `tolerance`; with a wide one, 3_1's slabs round the piers go down to the river.
- **Lamps:** 2_2 hangs its lamps upside down under the canals, to look mirrored. With `mirrored` the water leaves no depth behind, so their glow, drawn later, still shows. (They don't ripple.)
- **No surf in 1_1:** the disc has no ground between the lighthouse's green and the sea, which can only be seen from the water.
- **Night:** (since 2026-12-30 stages have their other time of day, [0023](../architecture/0023-day-and-night.md)) no stage had a night lighting file yet. Tried with the editor's Night preset in a file of its own, in 1_1, 2_1 and 6_1: the water darkens with the level and what's mirrored with the sky. D-Day's disc surf doesn't: it glows, as its meshes aren't tinted.
- **Checked:** `frontline_scenetest` has the heights, the quays and the file; every test program, and the smoke test with the draw check on all stages, passes. The debug build runs all seven at 1440 lines with Metal's checks. With the setting on Original, 3_1 is within 7 of 255 of the build before; 1_3's runs never stopped at the same moment. Looked at as stills only.
- **Multiplayer (7_x)** keeps the disc's: those stages can't be warped into to check.

## W5: speed (2026-12-23)

`python3 tools/water_survey.py --cost` holds each stage's most watery views with one water and then the other. Milliseconds of GPU a frame at 1440 lines with 4x MSAA on the M5, over two or three runs (one repeats to about 0.3):

| Stage | The disc's | The new | More |
|---|---|---|---|
| 6_1, in the surf | 1.8 to 2.2 | 3.2 to 3.5 | +1.2 to +1.7 |
| 1_3 | 1.2 to 2.3 | 2.0 to 2.8 | +0.5 to +1.0 |
| 3_1 | 2.1 | 2.3 to 2.7 | +0.6 at most |
| 2_1 | 1.9 to 2.0 | 2.2 to 2.4 | +0.5 at most |
| 2_2 | 2.0 to 2.1 | 2.3 | +0.3 at most |
| 1_1 | 1.0 to 2.1 | 2.0 to 2.4 | 0 to +0.5, once +1.2 |
| 1_4, 5_2, 6_2 | 2.1 to 2.2 | 1.9 to 2.2 | none that shows |

The target was 1.5 more at most: D-Day's surf is right at it, the rest well under. 6_1 at 2160 lines: 2.3 to 2.9 becomes 6.3 to 6.5.

**What made it cheaper** (6_1's worst view was +2.7):
- **The surf's pattern is worked out once a pixel,** not three times: about 1 ms.
- **Half as many cells a side.** Far off, the old ones were slivers thinner than a pixel. 64, 48 and 32 from the middle to the edge can't be told apart in the same six views.
- **Nothing behind the camera, on dry land or on a wave's far side is drawn.**
- **The transform reads its sines from a table.** The waves are the same to the last bit the test shows.
- **Ripples and foam are read with 4x anisotropy,** not 8x: a little, and it can't be seen. (2x can, far off.)

**Earlier figures here (W1, W2) are too high or too low:** at 60 frames a second the GPU slows its clock until everything takes about 7 ms. `FRONTLINE_RETRACE_RATE=300` keeps it busy.

**Checked:**
- **Leaving tiles out changes nothing:** 52 of 54 views in 1_1, 1_3, 2_2, 3_1 and 6_1 are the same to the last pixel as with all of them (one tile a draw both times: how they're batched moves specks along edges by itself). Two in 1_1 differ by 4 of 255 at most in a dozen pixels on the horizon; why isn't known.
- **In motion:** the boat ride, a breaker passing the player in the surf, and 1_3's harbor: nothing pops.
- **Original is as before GR10** to the last pixel in 3_1 and 1_3 (eleven tries each way for 1_3: two runs seldom stop at the same moment).
- **The rest:** the test programs; the smoke test with the draw check on every stage, and again on the nine with water after the last change to the shader; all nine in the debug build at 1440 lines with everything on and Metal's checks.
- **Not tried:** split screen, iPhone and Apple TV, and nobody has clicked the setting or the editor's section in the app.

## Switches (development)

| Switch | What it does |
|---|---|
| `FRONTLINE_WATER=original\|realistic` | Over the setting |
| `FRONTLINE_WORLD_TOUR=<folder>`, `FRONTLINE_WORLD_TOUR_AT=[stops;]<x>,<y>,<z>[,<four compartments>][;...]` | Each view from those places with both waters, with `FRONTLINE_FREEZE_AT`. `stops`: also from the tour's own, where the water shows |
| `FRONTLINE_WORLD_TOUR_HOLD=<frames>` | How long each view is held, for timing |
| `FRONTLINE_RETRACE_RATE=<n>` | n frames a second in place of 60; the whole game goes that much faster |
| `FRONTLINE_EDITOR_LEVEL=1` | Opens the editor's Level window from the start (with `FRONTLINE_EDITOR_SHOW=1`) |
