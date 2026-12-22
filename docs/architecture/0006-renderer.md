# 0006: The game describes a scene, one renderer draws it

**Status:** accepted (2026-12-21), being built · **Covers:** ROADMAP E2. The steps, what's done and the numbers are in [renderer-plan.md](../port/renderer-plan.md).

## Problem

The world, props and characters draw natively, but only by intercepting GX display lists while the game links its render bins (`platform/src/mesh/`). The renderer sees one list at a time with whatever GX state is set. It never sees the frame, which object a list belongs to, or where that object is in the world. Shadow maps, ray tracing, MetalFX and HDR (GR1 to GR4) all need some of that, and a frame's thousands of small draws are most of the game thread's work.

## Decision

**The game's `Draw` functions submit a scene, and nothing is drawn until it's complete.** [0005](0005-update-and-drawing.md) makes that safe: drawing only reads.

- **The API** is C, in `sdk/frontline/scene.h`; the renderer is `platform/src/render/`. GX goes when nothing uses it any more.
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

## Moving over part by part

Until a part (`NATIVE_PART_*`) is built, its bin draws as before; then its `Link` returns early. `FRONTLINE_RENDER=verify` draws both and compares every frame, and the reference is the renderer before E2, not bare GX.

## Checking a picture

Two renderers that round differently flip single pixels along edges, at full contrast. That isn't a mistake. So a difference counts when it makes a cluster: pixels off by more than 8 in a block of 2 x 2 or more (`platform/src/render/compare.h`). An edge, however long, is one pixel thick.

A stage fails when more than one frame in 1,000 has a cluster. Rounding alone makes one in some 15,000.

## Rejected

- **World-space bones:** above.
- **Exact equality as the check:** it nearly holds, but the order a shader's compiler puts its math in, or where one draw ends and the next begins, can change a pixel on a sliver of a triangle.
- **Keeping GX for the HUD, menus and movies:** two renderers to keep working, for a part that shares almost one setup.
