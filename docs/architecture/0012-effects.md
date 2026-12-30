# 0012: Flashes, explosions and fires

**Status:** accepted (2026-12-23) · **Covers:** ROADMAP GR11. How it was built, tuned, measured and checked is in [effects-plan.md](../port/effects-plan.md).

## Problem

The disc draws every muzzle flash, blast, fire and puff of smoke with a handful of pictures of 64 x 64 or less, up to 300 on top of each other. One flash serves every gun, and nearly all smoke is one gray blob. Sharper pictures don't help: they repeat, end in straight lines and are as bright at night as by day.

## Decision

**The game goes on making and moving the disc's particles; a look says what the GPU draws where one is.** No pictures are stored.

| Part | Where | What it does |
|---|---|---|
| Settings | `content/levels/effects.json`, `platform/src/effects_file.*`, `effects_format.mm` | Which of the disc's effects have a look, and what it's like; the flashes by weapon type |
| Looks | `platform/src/render/effect_looks.*` | An effect's look by its id. Those standing in a level have none, and are known by their picture's hash |
| Flashes | `flashes.*`, `flash_shader.cpp` | Worked out live from noise, by the shot's own number and age |
| Sheets | `effect_sheets.*`, `sheet_shader.cpp` | Fireballs, smoke, flames, earth and water, each a few lives of 24 or 36 frames, drawn once by the GPU as the program starts |
| Drawing | `particles.mm`, `look_shader.cpp` | Plays a sheet by the particle's age, colors it, lights it, and fades it out where it meets something |
| Tuning | `platform/src/editor/editor_effects.mm`, `game/world/EffectsTour.*`, `tools/effects_survey.py` | Sliders and Play in the level editor; before/after sheets, how much each hides, and what it costs |

- **Only the picture changes.** Timing, places, damage, sounds, scripts and random numbers are the disc's.
- **By effect, not by explosion.** A script starts each part of a blast by itself, so each part has a look.
- **An effect without a look keeps the disc's picture,** and so does every one with the Effects setting on Original, or until the sheets are ready.
- **Few and large, not hundreds:** `share` and `most` leave particles out by their seeds, so the same ones stay from frame to frame.
- **Sheets hold heat, light and thickness, not color,** so one kind serves many effects, and with HDR what's hot is brighter than white (`over`, [hdr-plan.md](../port/hdr-plan.md)).
- **Smoke hides about as much as the disc's,** within a fifth, so fights aren't easier or harder to see in. The survey holds it to that.
- **What a shot needs is set in the update** (`CWeapon::StartShot`); drawing only reads it ([0005](0005-update-and-drawing.md)).
- **While a blast covers much of the screen, the particles go through the fast-smoke buffer** whatever that setting, since the scene's depth can be read there.
- **Thick smoke from the player's own gun has a buffer of its own,** about 360 lines high, with Smoke on Fast (`Those::kHaze`). An automatic leaves some 50 screens of faint puffs right at the camera: at 1440 lines the B.A.R. took the game from 60 to about 43 fps, and now it stays at 60. It's the softest thing there is, so it looks the same that small (at most 25 of 255 off, in 490 of 3.7 million pixels by more than 8). Spray and sparks don't, so they stay in the larger one.

## Writing new code

- **A look for another effect:** in the editor's Level window, find it under **Effects**, give it a look and press **Play**. It works with the game frozen. Then run the survey: it says if it hides too much or too little (`cover`).
- **A new field** goes in `EffectLook`, `SceneEmitter` and the shader's `Emitter`, `kFields` (`effects_format.mm`) and a slider.
- **A new kind** goes in `EffectKind`, `kKindNames`, `CanDraw` and `LookColor`.
- **`kFireFrames` and the like** in the shader must match `effect_sheets.h`.
- **Colors go paler in the shader than on the screen:** the Vivid grade comes after, and reddens them.
- **Something else drawn with the particles** must count in `CParticleSystemManager::IsUsed`, or it waits till there are some.
- **A new `.mm`** goes in the sources and in the `-fobjc-arc` list of `platform/CMakeLists.txt`.

## Checking it

- `python3 tools/effects_survey.py [blasts or effects]`: under a minute. It fails if the file names something that isn't on the disc, a look draws nothing, or a blast hides over a fifth more or less than the disc's.
- `python3 tools/effects_survey.py --cost [blasts]`: the GPU's time with each.
- **Compare two looks inside one stopped run,** as the survey does (`NativeEffectsHide`), not between runs: the particles and whoever walks behind them differ, and the noise is larger than the limit.
- `frontline_scenetest` checks the file both ways, the ids, and that the shaders compile.
- `FRONTLINE_EFFECTS=original|realistic` overrides the setting. The other switches are in effects-plan.md.

## Rejected

- **Better pictures:** they'd still repeat, and upscaling carved a crescent into the flash.
- **Marching through noise for each fireball live:** 4.1 ms for a million pixels, against next to nothing from a sheet.
- **One new effect for a whole blast:** scripts mix the parts, so there's no one place to put it.
- **New particle systems:** the game has 128 places for them, and each takes random numbers.

## Not covered

- **The disc's on purpose:** glass, wooden splinters, leaves, feathers, bullet-hit puffs and sparks, steam, drinks, the cheat's explosions. Also trains' and exhausts' smoke, dust off ceilings, the landing craft's spray, D-Day's red smoke, and 5_1's jets.
- **iPhone, iPad and Apple TV** have it too, with the Effects setting ([0026](0026-iphone-and-apple-tv.md)). A 4th-generation Apple TV makes the sheets in 3.2 s as the app starts, in the background. Their cost in play hasn't been timed by itself.
- **Split screen and multiplayer (7_x)** haven't been tested.
- **Lighting from flashes** is a setting of its own, as before.
