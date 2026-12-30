# 0011: Water

**Status:** accepted (2026-12-23) · **Covers:** ROADMAP GR10, and the water half of GR5. How it was built, tuned, measured and checked is in [water-plan.md](../port/water-plan.md).

## Problem

The disc's water is flat sheets with a still texture that repeats every 10 to 18 m. D-Day's sea is two of them that don't match, and nine copies of one looped wave along the sand. Sharper textures can't hide that: the edges, the repeats and the flatness are in the level.

## Decision

**The GPU draws one moving surface in place of all of a stage's water,** from a page of numbers. No pictures are stored.

| Part | Where | What it does |
|---|---|---|
| Settings | `content/levels/water.json`, `platform/src/water_file.*`, `water_format.mm` | Which of the disc's materials are a stage's water, at which heights, and how it looks |
| Leaving the disc's out | `platform/src/render/world.mm`, `game/render/StaticMesh.cpp` | Skips the triangles of those materials that lie flat at those heights, and the surf's meshes |
| The map | `platform/src/render/water_map.*` | The level from above: where the water is, how deep, how high it stands, how far the beach is. Made on the CPU as the stage loads |
| The waves | `platform/src/render/water_waves.*` | 200,000 waves added up each frame by a Fourier transform, in three squares of different sizes |
| Drawing | `platform/src/render/water.*`, `water_shader.cpp` | A grid around the camera, moved by the waves and cut to the map: sky, color by depth, foam, surf, wake |
| Tuning | `platform/src/editor/editor_water.mm`, `tools/water_survey.py` | Sliders in the level editor; before/after sheets, and what it costs |

- **Only the picture changes.** Walking, shots, splashes, sounds and the boats' paths are the disc's. The surf's scripts still run.
- **The disc's water is always there to fall back on:** with the Water setting on Original, for a stage without settings, and if none of its materials are found.
- **By triangle, not by material.** 6_1's sea shares its material with the walls of the underwater scene.
- **Its time is the game's** (`NativeWaterTick`, from `CScene::Update`), never the frame's ([0005](0005-update-and-drawing.md)). It stops when the game does.
- **It's drawn after everything solid and before what's blended,** and leaves its depth, so smoke and spray sort against it. (Not where the disc hangs lamps under it: `mirrored`.)
- **It reflects the sky of [0010](0010-sky.md),** or the fog's color with the original sky. With ray tracing on it also mirrors what stands around it ([0018](0018-ray-tracing.md)); without, nothing else.
- **The seam is `NativeWater*`** in `sdk/frontline/scene.h`: which meshes are boats or surf, the time, and when to draw.

## Writing new code

- **A new stage:** find its materials (the table in water-plan.md says how the others lie), give it `materials` and `level` by hand, then **Start from** another stage's look in the editor.
- **A new field** goes in `Water` (`water.h`), `WaterUniforms`, the shader and `kFields` (`water_format.mm`); then give it a slider.
- **Water at another height** goes in `also`. The map carries each place's height, so the shader must use `in.level`, not `u.eye.w`.
- **Work something out once a pixel.** Three goes at the surf's noise cost more than all the rest.
- **Keep the grid coarse.** Triangles thinner than a pixel are what's dear, not the pixels: half as many cells a side took a third off, and can't be told apart.

## Checking it

- `python3 tools/water_survey.py [stages]`: fails if a stage has no new water, or it's over a third brighter or darker than the disc's (3_1's is, on purpose).
- `python3 tools/water_survey.py --cost [stages]`: the GPU's time with each water, from the same places. The target is 1.5 ms more than the disc's at 1440 lines with 4x MSAA.
- `frontline_scenetest` checks the map, the settings file, that the shaders compile, and the waves against adding them up one by one.
- `FRONTLINE_WATER=original|realistic` overrides the setting.
- **Compare two waters inside one stopped run** (`NativeWaterHide`), not between runs: guns sway and shells burst.
- **Time with the GPU kept busy** (`FRONTLINE_RETRACE_RATE`). At 60 frames a second it slows its clock till everything seems to take 7 ms.

## Rejected

- **Sharper or scrolling textures:** the sheets still end, repeat and lie flat.
- **A few sine waves:** the eye finds the pattern, and the transform turned out cheap.
- **Reflecting the level:** drawing it twice, for water that's mostly rough or far off.
- **Reading the picture's depth for the shore:** it would stop the picture's pass, which is what makes ambient occlusion dear with MSAA. The map does it for free.

## Not covered

- **Multiplayer (7_x)** keeps the disc's: those stages can't be warped into to check.
- **iPhone, iPad and Apple TV** have it too, with the Water setting ([0026](0026-iphone-and-apple-tv.md)). Its cost there hasn't been timed by itself.
- **Split screen** hasn't been tested.
- **2_2's mirrored lamps** don't ripple.
