# 0005: The update decides, drawing only reads

**Status:** accepted (2026-12-21) · **Covers:** ROADMAP E1. How it was built and measured is in [draw-split-plan.md](../port/draw-split-plan.md).

## Problem

In the original, drawing a frame moved the game on. `CAnimObject::Draw` was the only place a soldier's skeleton was posed, and only for soldiers in view. Hit boxes, the AI's eyes and gun muzzles all read those bones, so an enemy out of view aimed, looked and was hit in the pose he was last seen in. Drawing also decided whether the player was looking through a scope, ended muzzle flashes, dropped dying soldiers' weapons, rolled gameplay random numbers and ran the HUD's timers.

So a frame couldn't be drawn twice, skipped or drawn from another camera without changing play. High frame rates (GR2), a photo camera (GP7), co-op (GP10) and LAN play (GP11) all need that.

## Decision

**The update produces everything the frame shows. Drawing only reads it.**

- **`ISceneNode::FinishUpdate(float dt)`** is the end of the update. `CScene::Update` moves everything (`Advance`), then calls it once on every node, in view or not. It holds what depends on where things ended up, and what the next update reads: poses and bounds, objects carried in hands, fades, the scope view, counters of frames shown.
- **`Draw` and `IsVisible` change nothing** in the node or in anything the game reads. What they need is ready, or worked out into locals.
- **The HUD and text** have an update called from the update half of `GameLoop()` (`UserInterface::Update`, `PopUpMessageHandler::Update`, `UpdateXFilesText`) and a draw called from the draw half.
- **Randomness that only shows** (a muzzle flash's spin) uses `MathFunCosmeticReal`, so effects can't change what the game rolls next.
- **Level load and restart run `FinishUpdate` once**, because a level can open paused (D-Day does) and be drawn before its first update.

## Writing new code

- Anything with a timer, a counter or a random number goes in an update.
- State that belongs to one frame's picture goes in `FinishUpdate`, not at the top of `Draw`.
- Making a sprite or texture on first use inside `Draw` is fine: it's the renderer's.
- Check with `python3 tools/smoke.py --draw-check`.

## Checking it

`FRONTLINE_DRAW_CHECK=1` (`game/core/DrawCheck.h`) copies the game's state before each drawing and compares it after: every node in the scene and what it holds, the HUD, and all of the game image's static data. It also poses every character it draws again and compares that with the bones the update left. `tools/drawcheck.py` names what changed and leaves out what only the renderer uses; a new renderer-only variable outside `game/render/` is added to its `RENDERER` list with the reason.

`FRONTLINE_DRAW_TIMES=0` or `2` never draws a level's frames, or draws each twice. The game must play on the same.

## Not covered

- **The pause menu and the front end** still animate as they draw (EA's IStudio). The game is stopped then.
- **Which old body goes** when the 256 kept ones run out depends on which are in view, on purpose (`world/Corpses.cpp`).
- **Hit boxes are one frame behind the picture**, as in the original: bullets are tested before the frame's poses are made.
- **Multiplayer's split screen** follows the same split but isn't covered by the checker (warping into mission 7 crashes).

## Rejected

- **Posing on demand** (the first reader of a frame poses the soldier): the pose would depend on who asked first and when.
- **Posing in `CommitUpdate`:** it runs once per collision sub-step, and carried soldiers are moved after their own.
- **An aim penalty for unseen enemies**, to keep the old difficulty: the user chose to let them shoot straight.
