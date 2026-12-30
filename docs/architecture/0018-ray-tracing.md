# 0018: Ray tracing

**Status:** accepted and done 2026-12-25 · **Covers:** ROADMAP GR1. How it was built, tuned, measured and checked is in [ray-tracing-plan.md](../port/ray-tracing-plan.md).

## Problem

The levels' light is painted into their vertices, so nothing that happens changes it: a blast lights the far side of a wall as well as the near one, water mirrors only the sky, and windows and helmets mirror nothing. Tricks that work from the picture can't know what's behind a wall or off the screen.

## Decision

**Rays on top of the painted light, for two things: the shadows of gunfire and blasts, and what water, glass and metal mirror.** Nothing is lit anew. A setting, for chips that trace in hardware (M3 and later).

| Part | Where | What it does |
|---|---|---|
| What rays meet | `platform/src/render/rays.*`, `game/render/RayView.*` | The level once, props by mesh, soldiers in each frame's pose, all in one structure made each frame |
| The shaders | `rays_shader.cpp` | What a ray meets first and its color, fog included, as the picture has it |
| Lights | `rays_lights`, `game/render/FlashLights.cpp` | Which lights reach what's seen, at every second pixel each way |
| Water | `rays_water`, `water_shader.cpp` | What each place of the surface mirrors, by the picture's own waves |
| Glass, big metal | `rays_shine`, `scene_shader.cpp` | The same, for what's listed as shiny |
| Guns, helmets, small metal | `rays_around` | All that's around each, in a small cube once a frame |
| What shines | `content/levels/shine.json`, `platform/src/shine_file.*`, `shine_format.mm` | Textures by what's in them, each with a kind, and the panes in a picture of a wall |
| Tuning | `platform/src/editor/editor_shine.mm`, `tools/rays_survey.py` | Pick a surface in the picture and give it a kind; before/after sheets, and what it costs |

- **Rays are never traced in the shaders that draw the picture.** Those run for every surface at a pixel, hidden ones too: one blast took so long that the GPU gave up. First how surfaces lie is drawn at half size, then a kernel traces from what shows, and the picture looks the answers up.
- **Nothing is random,** so nothing needs cleaning up afterwards, and the picture is as sharp as before. What's rough is read from smaller copies of the answers.
- **What's small and round has a cube, not a ray for each pixel:** a gun's edge turns past the whole room within a few pixels, which came out as dots.
- **Metal only adds light, glass also covers.** The disc's metal has its shine painted in.
- **Searches use an `intersector`** with functions of ours for what may have holes (`rays_hole`, `rays_leaf`), and each such triangle of the level carries what those need (`RayLeaf`). With an `intersection_query`, what rays added in woods was nearly twice as much.
- **Leaves over half opaque stop a ray.** Dozens lie in a row in a wood.
- **Drawing only reads the game** ([0005](0005-update-and-drawing.md)): the rays' view of props and soldiers is one more drawing of them.
- **Off is as before,** to the last pixel, and costs nothing.

## Writing new code

- **A surface that should shine:** in the editor's Level window, **Reflections**, pick it in the picture and give it a kind. For a window in a wall, mark its panes. Then run the survey.
- **A new field** goes in `kFields` (`shine_file.h`, `shine_format.mm`), `SceneMaterial` and the shader's `Material`, and gets a slider.
- **Something new that's drawn** is in reflections if it goes through `NativeWorld*` or `NativeObject*` (`sdk/frontline/scene.h`). If it's drawn another way, it isn't (stickers, particles, the weapon in hand).
- **A new kernel that traces** is set with `SetRayKernel`, and named in `Start` (`rays.mm`) so that it's made while a stage loads. Its rays go through `Blocked`, `TraceSolid` or `Comes`.
- **An instance's id** also says what kind it is: read it with `RowOf`.
- **Rays from the camera** begin at `NearOf`, where the picture does, or they meet the wall one stands against.
- **What's only reached by address** must be kept with `Keep` or `RayMemory`, and a pass that traces waits for `g_made`: Metal follows neither by itself.

**Watch for:**
- **The Mac slows its GPU down when it can:** the same frame then takes up to twice as long, and looks like a problem. Time with `FRONTLINE_RETRACE_RATE=300`, nothing else running, and hold `gpu` against 1000 / fps.
- **Too much for the GPU shows only at 1440 lines with 4x MSAA:** `frontline: a frame: ...` in the log.

## Checking it

- `frontline_scenetest`: rays, shadows and reflections against triangles gone through one by one, and `shine.json`.
- `python3 tools/rays_survey.py [stages]`: fails if what shines gets over 20 of 255 brighter or darker. `--cost` times it.
- `FRONTLINE_RAYS_CHECK=1`: how many pixels a ray from the camera finds as the picture has them.
- `python3 tools/smoke.py --draw-check` and `--rewind` with `FRONTLINE_RAYS=1`.
- `FRONTLINE_RAYS=0|1` overrides the setting. The other switches are in ray-tracing-plan.md.

## Rejected

- **Lighting the levels anew:** the paint is the look, and most stages have no lights placed.
- **Shadows of the sun and moon:** they're GR4's. The structures made here could serve them.
- **Shading where things touch:** the Ambient occlusion setting has it.
- **Many random rays and a filter over them (MetalFX):** softer, and it smears what moves.
- **Leaves left out of reflections:** cheap, but the trees around 1_1's canal and 4_3's hotel are what's there to see.

## Not covered

- **The player isn't mirrored:** single player has no body for them.
- **Fire, smoke and tracers aren't,** only the light they throw.
- **Split screen** has no rays.
- **iPhone, iPad and Apple TV** have the setting since 2026-12-30, on chips that trace in hardware. It's compiled there, but neither its look nor its speed has been reported ([0026](0026-iphone-and-apple-tv.md)).
