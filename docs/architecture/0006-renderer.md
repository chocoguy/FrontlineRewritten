# 0006: The game describes a scene, one renderer draws it

**Status:** accepted (2026-12-21); done 2026-12-22 · **Covers:** ROADMAP E2. The steps, what's done and the numbers are in [renderer-plan.md](../port/renderer-plan.md).

## Problem

The world, props and characters drew natively, but only by intercepting GX display lists while the game links its render bins (`platform/src/mesh/`). The renderer saw one list at a time with whatever GX state is set. It never saw the frame, which object a list belongs to, or where that object is in the world. Shadow maps, ray tracing, MetalFX and HDR (GR1 to GR4) all need some of that, and a frame's thousands of small draws are most of the game thread's work.

## Decision

**The game's `Draw` functions submit a scene, and nothing is drawn until it's complete.** [0005](0005-update-and-drawing.md) makes that safe: drawing only reads.

- **The API** is C, in `sdk/frontline/scene.h`; the renderer is `platform/src/render/`.
- **Meshes** are made once at load from the level, prop and character files, in explicit formats.
- **Textures** are handles made at load, read by index from one GPU table.
- **Objects** come with a world transform and an id that a reused address never shares.
- **Bones are relative to the object,** and the renderer multiplies in the object's transform and the camera. Not in world space: see below.
- **Passes** are an explicit list, in the order the bins had.
- **Color stays in the game's gamma space.** Linear light would change every blend and the whole look.

## Bones relative to the object

A bone in world space is rounded to a float step of the world's coordinates, which run to some hundreds of units: about 0.00003 units. For anything a few units away that's nothing. The weapon in hand is right at the camera, where its parts would shift against each other by a visible part of a pixel, differently as the player walks.

Measured by moving every draw in the second picture by one such step (`smoke.py --picture-check --nudge 1w`, all 19 stages, 640 x 448): up to 142 pixels a frame off by more than 8 of 255, and patches of up to 31 pixels, all on the weapon. With steps of the distance from the camera, as bones relative to the object round, four steps leave about one pixel a frame and no patches.

World positions, for shadows and motion, come from the same data: the bone times the object's transform.

## One pass

A frame is one pass over one picture, in the order the bins had: the sky, the solid scene, what's see-through, the weapon in hand, what's on the screen. It only stops for an effect that reads what's drawn so far (`effects.mm`). The weapon draws over the scene by having the front 1/1024 of the depth range to itself, so the scene's depth is never cleared.

What's drawn through a view takes the projection, the viewport and the fog from it. A part says for itself how it's blended and tested against the depth.

## Pipelines are made ahead

Metal takes about 25 ms to make a pipeline the first time a Mac sees it, and macOS keeps it until the shaders or the system change. Made as they were first drawn, they froze the game for a new player: 0.4 s at the first shot of 1_2, and again at a bullet hole.

- **What the settings can need is planned as the picture is made** (`PlanScene` in `scene_gpu.mm`, `SetUpEffects` in `effects.mm`), and again as a stage loads. Four workers make it in the background (`ahead.h`): 77 with ray tracing on, all there about 4 s after a Mac's first start, 2 of them for the shaders themselves, and in 5 ms from then on.
- **Whoever needs one first makes it.** If the game gets to one before the workers do, it makes that one itself and the sound goes on.
- **They're made on the player's Mac, not shipped:** Xcode's Metal compiler is a download of its own, which players who build the game wouldn't have.
- **Something new that's drawn** goes in `PlanScene` with the key its pass makes. If it's forgotten it still works, but holds up its first frame: `FRONTLINE_PIPELINE_TRACE=1` names it (`[pipelines] late: ...`).
- **A description given to a worker is a copy.** One that was changed for the next pipeline while the last was being made turned gun smoke black.

## Giving the GPU its work

Everything is committed through `CommitWork` (`commit.h`), never `[commands commit]`. iOS and tvOS refuse work from an app in the background, and what it was to make is then missing: a sky, a sheet of smoke. So it waits there until the app is back, with the game's interrupts going on. The display uses `TryCommitWork` and does without. `FRONTLINE_BACKGROUND=<from>:<seconds>` tries it in a headless run ([0026](0026-iphone-and-apple-tv.md)).

## Outputs

What HDR, MetalFX and shadow maps need besides the picture is made on request (`outputs.h`): the motion of each pixel, the HUD in its own layer, and the scene's depth from the key light. (HDR's float picture is a setting now: [0019](0019-hdr.md).) Whoever wants one says so in `Wants()`; nothing else in the renderer needs to know.

- **Motion is drawn after the picture,** in a pass of its own over the picture's depth. In the picture's pass it would cost every pixel a second color, with MSAA four.
- **The key light's view is drawn by the game,** as a second player's would be, not by the renderer from what it has: only the game knows what's out of the player's sight.

## Checking a picture

Two renderers that round differently flip single pixels along edges, at full contrast. That isn't a mistake. So a difference counts when it makes a cluster: pixels off by more than 8 in a block of 2 x 2 or more (`tools/picture_diff.py`). An edge, however long, is one pixel thick.

While the old path was there, both drew every frame of 19 stages and were compared; rounding alone made a cluster in one frame of some 15,000. Now two builds are compared, stopped at the same moment (`FRONTLINE_FREEZE_AT`, `tools/picture_diff.py`).

## Rejected

- **World-space bones:** above.
- **Exact equality as the check:** it nearly holds, but the order a shader's compiler puts its math in, or where one draw ends and the next begins, can change a pixel on a sliver of a triangle.
- **Keeping GX for the HUD, menus and movies:** two renderers to keep working, for a part that shares almost one setup.
