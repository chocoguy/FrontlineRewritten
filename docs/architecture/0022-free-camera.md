# 0022: Photo mode and the live camera

**Status:** accepted and done 2026-12-30 · **Covers:** ROADMAP GP7. The steps, controls and checks are in [free-camera-plan.md](../port/free-camera-plan.md).

## Problem

The player wants pictures and footage from outside Patterson's eyes. But the game knows one camera, and it's his: soldiers look for it, scripts wait for it, sounds are heard from it. Moving it would change the battle being filmed.

## Decision

**Only the picture is drawn from somewhere else.** The scene's camera is moved for the draw and put back exactly afterwards, so nothing in the game ever sees it moved. That works because drawing only reads the game ([0005](0005-update-and-drawing.md)) and the whole level is there ([0008](0008-whole-levels.md)).

There are two modes: **photo**, over the paused game, and **live**, while it goes on. Single player and the Mac only.

| Part | Where | What it does |
|---|---|---|
| Drawing from elsewhere | `game/render/FreeView.*` | Moves the scene's camera and lens for a frame. The level editor uses it too |
| The camera | `game/ui/FreeCamera.*` | The modes, flying, the edges, the controls on the screen, taking a picture |
| The menu's entry | `game/ui/PhotoEntry.*` | PHOTO MODE, beside a script that doesn't know of it |
| Pictures | `platform/src/photo.mm` (`sdk/frontline/photo.h`) | The frame on the screen as a PNG, written aside |
| Who has the controls | `game/player/InputManager.cpp`, `NATIVE_INPUT_*` in `sdk/frontline/hooks.h` | The player, the menus or a camera |

- **Photo mode is a pause.** `Pause::m_paused` stays set, so everything that asks was right already.
- **Live, the player's input is let go,** not blocked in each place that reads it: his events and `NativeFrameInput` say nothing is held. The camera reads `NativeCameraInput`.
- **He can't be hurt** through the cheat code's own checks: `PlayerUnhurt()`. Enemies still aim and hit, so the fight looks as it would.
- **The disc's pause menu isn't changed.** It's told only of moves it has to make, and its presses are held back meanwhile.
- **All of it is plain game memory,** so quick load closes it without being told ([0015](0015-rewind.md)).

## Writing new code

- **Something that shouldn't be in a picture** (it belongs to the player's view) asks `freecamera::On()` where it's drawn.
- **Something new that hurts the player** asks `PlayerUnhurt()`, not `g_cheats.m_invincible`.
- **Something new that reads the player's keys or buttons** uses the input events or `NativeFrameInput`. Raw controller state (`GetDeviceState`) isn't let go.
- **Something that happens where nobody looks** asks `freecamera::Sees` too.
- **Text over a live picture** ends up in the footage. Use `freecamera::Say`, and seldom.
- **A picture read back** needs the controls gone for some frames first: what's drawn reaches the screen later.

**Watch for:** the pause menu's `enabled` flags don't say which entry is picked. It goes back to CONTINUE whenever it opens or a question closes.

## Checking it

`FRONTLINE_FREE_CAMERA=8:live,20:off` (or `photo`) turns it on without a key, `@LIVE_CAMERA` in `FRONTLINE_INPUT` is F5, and `FRONTLINE_FREE_CAMERA_TRACE=1` says where it and the player are, and his health. Pictures need `FRONTLINE_PHOTOS=<folder>` in a headless run. `tools/smoke.py --draw-check` must stay clean with it on.

## Rejected

- **Moving the player's camera, or a camera object in the scene:** the soldiers, the scripts and the sound would follow it.
- **The level editor's camera for players:** the editor doesn't ship, and its camera is flown from its own windows.
- **A shortcut button in the pause menu:** the cheat codes use nearly all of them.
- **Enemies who ignore the player while he's filmed:** stages without allies would go quiet.

## Not covered

- **Sound** is heard from where the player stands (the user's choice).
- **A body for Patterson:** single player has none, so enemies seem to shoot at nothing.
- **Parking the camera to play on, stepping time, film looks and depth of field** were offered and left out.
- **What the level does by the player's place:** soldiers appear and scripts start where he is. D-Day's second stage shows the rooms that go with him ([0008](0008-whole-levels.md)).
- **Multiplayer, iPhone and Apple TV.**
