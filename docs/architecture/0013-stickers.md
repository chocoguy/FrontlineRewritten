# 0013: Patches and rank insignia

**Status:** accepted (2026-12-23) · **Covers:** the overrides part of ROADMAP FRM4. Who wears what, how it was built and what was found on the way is in [stickers-plan.md](../port/stickers-plan.md).

## Problem

The disc paints patches and shoulder straps into the uniforms' textures. Upscaled, the airborne patches turned to mush. D-Day's Rangers have none. Many soldiers share each uniform, so a sergeant can't look different from a private by changing its texture.

## Decision

**A sticker is a small picture on a few of the body's own triangles, given soldier by soldier.** No texture is changed.

| Part | Where | What it does |
|---|---|---|
| Pictures | `content/stickers/src/*.svg`, `tools/stickers/render.swift` | Drawn as SVGs and turned into the PNGs in `content/stickers` that the game reads |
| Who wears what | `content/levels/stickers.json`, `platform/src/stickers_file.h`, `stickers_format.mm` | Places on the body, sets worn together, and rules by uniform, body, stage and rank |
| By hand | the `"insignia"` block of a stage's overlay, `platform/src/overlay.*`; the editor's Inspector | More sets for single soldiers |
| Choosing | `game/render/Stickers.*` | As a soldier is made, and again once he has his rank |
| The mesh | `ProjectSticker` in `platform/src/render/geometry.cpp`, `NativeStickerMesh` in `objects.mm` | The triangles under the picture, with new texture coordinates |
| Checking | `tools/stickers.py`, `tests/scenetest/stickers.mm` | The file against the disc, and the game against the file |

- **The triangles are copied to the last bit** and drawn after the whole body, so they land on the same depths. They don't flicker, and need no offset.
- **They move with the body's bones,** and take its light, fog and fading. The dead keep theirs.
- **Made once** per body and sticker each level, and shared by everyone with that body.
- **The look's own stage counts, not the one it stands in.** Ranks and imports dress soldiers in other stages' uniforms, and one texture name can be a different painting in each stage.
- **What's painted underneath is covered,** not removed. Only the airborne patches needed more: their panel is drawn as plain cloth first (`panel`, `cloth`).
- **Off means off:** with `FRONTLINE_STICKERS=0` the picture is the same as before, to the pixel.

## Writing new code

- **A new picture:** add the SVG, run `swift tools/stickers/render.swift <name>`, give its width in `images`, and put it in a set.
- **A new place:** easiest in the joint `Top`, which stands upright between the feet of every body: `at` is then meters to the right, forward and up. For something on an arm use `uparm_L` or `uparm_R`. Joint names mind the case.
- **Then run `python3 tools/stickers.py check`.** It says how much of the picture lands on each body that wears it. A body where it doesn't fit gets its own numbers under `bodies`.
- **Draw silver and white as dull grey.** The game's light brightens uniforms, and true silver glares.
- **Look at every stage's version of a uniform.** `build/textures/index.json` says which stages share a painting.
- **At most 8 stickers a soldier, 255 pictures and 255 places** (a sticker is two bytes).

## Checking it

- `python3 tools/stickers.py check`: a few seconds. `survey` says who wears what, and which leaders wear nothing.
- `FRONTLINE_STICKER_TRACE=1` with any run, then `python3 tools/stickers.py compare <log>`: every soldier made, against the tool's own choice.
- `FRONTLINE_STICKER_LOOK=<record>,<degrees>,<meters>,<above>` draws from beside one soldier.
- `frontline_scenetest` checks the projection, and that the shipped file reads.

## Rejected

- **Editing the textures as they load:** everyone in the uniform changes. The straps are also tiny there.
- **A flat square floating over the cloth:** it cuts through a bending arm, and needs an offset against flicker.
- **One new texture per rank and uniform:** many large pictures, for the same few centimeters.

## Not covered

- **Collars, helmets, and soldiers whose hat and tunic are from different branches.**
- **A player's setting.** The switch above is for testing.
- **iPhone, iPad and Apple TV** have them too ([0026](0026-iphone-and-apple-tv.md)); nobody has looked at them closely there.
- **Multiplayer (7_x)** uses the American uniforms, so should get their patches. It hasn't been tested.
