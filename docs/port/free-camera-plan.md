# GP7: photo mode and a live free camera

Hand-maintained. **Done 2026-12-30,** the day the plan was approved, and tried by the user in the app ("It's working correctly"). How it works, and what to know for new code, is in [0022](../architecture/0022-free-camera.md).

Two cameras of the player's own:

1. **Photo mode,** from the pause menu: fly round the frozen moment and save a clean picture.
2. **A live free camera,** on F5 in the Mac app: fly while the game goes on, to record footage from outside the player's view.

## The user's decisions (2026-12-30)

| | Photo mode | Live |
|---|---|---|
| Opened with | PHOTO MODE in the pause menu | F5, and F5 again to go back |
| Time | frozen, no stepping | running |
| Patterson | paused | stands still, seen and shot at, can't be hurt |
| Sound | paused | heard from where he stands |
| On-screen controls | shown until hidden | shown for 3 seconds, H brings them back |
| Pictures | a PNG in `Pictures/Frontline Rewritten` | none: the Mac's own recording |

- **Anywhere in the level,** through walls, stopping a little outside its edges.
- **Not now:** parking the camera to play on, a body for Patterson, film looks, depth of field.
- **Single player and Mac only.**

## Controls

The keyboard's are the player's own bindings, these the defaults.

| | Keyboard and mouse | Controller |
|---|---|---|
| Move / look | WASD / mouse | left / right stick |
| Up / down | Jump / Crouch (Space / C) | right / left trigger |
| Faster | hold Walk | hold Z's button |
| Zoom | wheel, or up/down arrows | D-pad up/down |
| Tilt | left/right arrows | D-pad left/right |
| Take the picture (photo mode) | left click or Return | A |
| Show or hide the controls | H | Y |
| Back to the start | R | X |
| Leave | Esc (photo mode), F5 (live) | B |

Live, Esc or Start goes back to the player and opens the pause menu.

## Steps

| Step | What | State |
|---|---|---|
| P1 | The camera | done 2026-12-30 |
| P2 | Photo mode in the pause menu | done 2026-12-30 |
| P3 | Taking the picture | done 2026-12-30 |
| P4 | The live camera, F5 | done 2026-12-30 |
| P5 | Docs and full checks | done 2026-12-30 |

## P1: the camera (2026-12-30)

Only a switch for testing opened it at first.

- **`game/render/FreeView.*`** draws a frame from somewhere else: it moves the scene's camera for the draw and puts it back exactly. It was the level editor's (`EditorView.cpp`), which now calls it. New is the lens, which goes back too.
- **`game/ui/FreeCamera.*`** is the player's: the modes, the flying and the edges. It starts where the picture is drawn from, a cutscene's camera included, and moves in the update, never while drawing.
- **The lens** goes from 10 to 110 degrees across at 4:3, and starts at the player's setting. The game's own flattens the picture as it widens; this one keeps the shape it has at 70, so at a wider setting the first frame isn't quite the player's.
- **The edges** are those of the collision that's shown, 15 meters out and 40 over the top.
- **Left out of the picture:** the HUD, subtitles, pop-ups, crosshair and scope, the gun in hand and the motion blur.

**Testing:** `FRONTLINE_FREE_CAMERA=8:live,20:off` (or `photo`) by the seconds the level's been up, and `FRONTLINE_FREE_CAMERA_TRACE=1` for where it is each second. `FRONTLINE_INPUT` flies it. In photo mode the level's clock stands still, so leave `FRONTLINE_INPUT_CLOCK=level` out.

**Checked:**
- The moved editor code draws the same picture as before, pixel for pixel, for the editor's camera and for `FRONTLINE_LOOK_FROM`.
- Both modes in pictures at 1080 lines, 4:3: the first frame is the player's view without the gun and HUD; moving, turning, tilt, zoom, reset, and a level's edges on three sides (2_2).
- Photo mode stops the game: the stamp goes on where it was afterwards.
- D-Day's opening scene from outside it, without its black bars.
- All 19 stages with `--draw-check` and the live camera on from 14 to 40 seconds, and with `--rewind` without it; the native tests in both builds; Metal's validation in the debug build (1_2).

**Not checked:** a controller's right stick and triggers (the test input has none), split screen (it's never on there), and how the speeds feel.

## P2: photo mode in the pause menu (2026-12-30)

- **PHOTO MODE** is between CONTINUE and QUIT, drawn as they are, pulse and all (`game/ui/PhotoEntry.*`). The disc's script isn't changed and doesn't know of it: it keeps the entry it has, its moves are held back (`IStudio::iSirenUpdate`), and it's told of a move only when it has to change (`IStudio::Press`).
- **What the script does,** measured: left and right only, no going round, and CONTINUE whenever the menu opens or a question closes. Its `enabled` flags don't say which is picked. The picked one pulses by its alpha; `g_uisSteady` keeps it still while ours is picked.
- **While it's open** the game stays paused and the menu waits underneath, neither updated nor drawn. B or Esc goes back to it, and so does an unplugged controller. Quick load closes both.
- **Input:** `NativeTakeInput` says what the input is for: the menus, playing or a camera. Flying a camera, the Mac captures the mouse (`FrontlineIsFlyingCamera`) and a controller has the menus' buttons, so rebinding can't take any of them away.
- **The controls** are two rows at the bottom, the keys by the names they're bound to, and get smaller if those are long.
- **Only on the Mac** (`NativeFreeCameraOffered`), and not in multiplayer, which has the same menu.

**Testing:** `FRONTLINE_INPUT=10:@PAUSE,12:@MENU_RIGHT,14:@MENU_A,16:@FORWARD+2,20:@PAUSE`, or `START`, `RIGHT`, `A`, `SUP`, `B` for a controller. `FRONTLINE_WIDESCREEN` wants a shape: `16:9`.

**Checked:**
- In pictures, by keys and by controller, 4:3, 16:9 and 21:9: picking each of the three from both sides, "Abort Mission?", the stick, continuing, hiding the controls, and a cheat code after a visit.
- The pause menu's picture above the entries is the same byte for byte before and after flying.
- Paused while aiming (5_4) and in D-Day's opening scene: no gun, sights or black bars, and the scene goes on afterwards.
- Quick load from inside photo mode: back in play, with the memory as it was saved.
- All 19 stages through the menu into photo mode and out, with the drawing check, and with `--rewind`; the native tests in both builds; Metal's validation in the debug build (1_1).

5_2 crashed once in the `--rewind` round, at the start, inside Metal's own cache of shaders on the disk, with 19 copies starting together. It passed three times after that. Nothing here touches it.

**Not checked:** the app's window (the mouse, and a real controller's right stick and triggers), an unplugged controller, and multiplayer's pause menu.

## P3: taking the picture (2026-12-30)

- **The press** (Fire or Return, A on a controller) holds the camera still for six frames without the controls, since a drawn frame reaches the screen a few later. Then the frame on the screen is read (`TakePicture`, `game/ui/FreeCamera.cpp`).
- **The file** is written aside by `platform/src/photo.mm`: `The Golden Lion 2026-12-30 at 10.20.11.png`, tagged sRGB as the window is, with HDR as a screen without shows it. Nothing is ever written over: more in one second get a number.
- **Its size is the frame's:** at 1080 lines 1929 x 1080 in 16:9, as the game's grid is 800 x 448 there. In 4:3 it's without the console's empty lines (448 of 480 are drawn): 2880 x 2016 at 2160.
- **Where:** `Pictures/Frontline Rewritten`, which the app gives (`SetPhotoFolder`). A headless run saves nothing unless `FRONTLINE_PHOTOS=<folder>` says where.
- **Then** "Saved to Pictures" with the pause menu's sound, or "Not saved:" and why.

**Checked:**
- The files against what the screen showed without controls: the same but for scaling (43 to 47 dB), at 1080 lines in 16:9, and at 2160 in 4:3 with ray tracing, HDR and 4x MSAA.
- One taken with the controls up and one with them hidden: the same byte for byte once the camera has settled.
- Three quick presses give three files. A folder that can't be written to is said on the screen.
- A picture in every one of the 19 stages, with the drawing check, and all of them with `--rewind`; the native tests in both builds; Metal's validation with HDR in the debug build.

**Not checked:** the app writing to the real Pictures folder, and a full disk.

## P4: the live camera (2026-12-30)

- **F5** turns it on and off (`FrontlineToggleLiveCamera`), with or without the level editor. It does nothing in menus, paused, in D-Day's opening screens, or while the player is dying. B on a controller goes back too, and isn't the player's button until it's let go.
- **He stands still:** every input event but Start is let go (`HoldPlayer`, `game/player/InputManager.cpp`), a held trigger too. The camera reads `NativeCameraInput`, what was pressed before that. Scripts, boats and trucks still move him.
- **He can't be hurt:** `PlayerUnhurt()` (`game/core/Main.h`) is the cheat code or a live camera, asked wherever the cheat was. He's still seen, shot at and hit, for nothing.
- **Pausing** (Esc, Start, an unplugged controller, or the app going to the background) goes back to him first. So do dying and quick load, and the stage can end.
- **No quick save,** which says so on the screen, and a checkpoint waits until the player's back.
- **D-Day's beach** sends men away where nobody looks, and `freecamera::Sees` makes the camera somebody. `FRONTLINE_BEACH_TRACE` now says who was sent away.
- **The controls** show for 3 seconds, so they're soon out of the footage. H brings them back, and hides them.

**Testing:** `@LIVE_CAMERA` in `FRONTLINE_INPUT` is F5. The trace also says where the player is, his health and what's in his gun. For a fight at once: `FRONTLINE_WARP=6_1:hard FRONTLINE_PLACE=112:62,-122,-21,0 FRONTLINE_RETRACE_RATE=240 FRONTLINE_INPUT_CLOCK=level FRONTLINE_INPUT=114:@LIVE_CAMERA`.

**Checked:**
- In the open on D-Day's beach on Hard, filmed at six moments: 30 bullets hit him and his health was never under what it was at F5. Back in his view he's hurt again.
- Forward and the trigger held over F5: he stops, and one shot was fired, the one before it.
- Every way out: F5, B, Esc into the pause menu and on to photo mode, quick load, and the stage ending. F5 does nothing in the menu or in photo mode. A quick save is refused, and a checkpoint asked for meanwhile is made afterwards.
- With the beach set to send men away early: none of those in the picture went.
- All 19 stages going live and back with the drawing check, and all with `--rewind`; `beach_survey.py` and `disguise_survey.py`; the native tests in both builds; Metal's validation in the debug build (1_1).

**Not checked:** F5 itself and going to the background in the app, a screen recording, a mounted gun or a vehicle while live, and dying by a script while live.

## P5: docs and full checks (2026-12-30)

[0022](../architecture/0022-free-camera.md) is the design, with what to know for new code. ROADMAP GP7 is marked done.

**Checked, with everything in:** both cameras one after the other in the stages, with a picture saved in all 19 and the drawing check; all 19 with `--rewind`; the native tests in both builds. F5 came during D-Day's opening screens in 6_1, where it's refused; P4 has it live there. And filmed on a mounted gun (1_1), surrounded and with 2 health left: he lived until the camera was put away, and dying after that went to the checkpoint.

**Still not tried,** unless the user has: an unplugged controller in photo mode, a vehicle while live, and a full disk.
