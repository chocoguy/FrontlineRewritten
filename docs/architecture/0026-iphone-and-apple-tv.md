# 0026: iPhone, iPad and Apple TV

**Status:** accepted 2026-12-30 · **Covers:** the iPhone, iPad and Apple TV apps, as they came back after a month of work on the Mac only. How each step was built and checked, and what's still to try, is in [devices-plan.md](../port/devices-plan.md); how they came to be, in [phase3-status.md](../port/phase3-status.md) and [ios-status.md](../port/ios-status.md).

## Problem

Both apps were last built in November. Since then came a new renderer, saves, sound, menus, guns, skies, water, effects, ray tracing, HDR, 1999 mode and HD textures. And these devices do what a Mac doesn't: they stop an app in the background, refuse the GPU's work from there, may have no keyboard or controller, and on Apple TV keep no files for good.

## Decision

**One UIKit app for all three, around the same game, renderer and settings as the Mac's. What the Mac's app does goes in `apps/shared`, and what a device can't do for itself, the Mac does as it builds the app.**

| Part | Where | What it does |
|---|---|---|
| The app | `apps/ios` | The setup screen, then the game's view: Frontline on iPhone and iPad, FrontlineTV on Apple TV |
| Shared with the Mac | `apps/shared` | The bridge, the settings and what they're called, controllers, the controls screen's rows (`ControlsLink`), the layer's colors (`PictureLayer`) |
| Touch | `TouchControls.swift` | Buttons that hold the same actions a controller's do, so the game knows no touch |
| In the background | `platform/src/render/commit.h`, `os::SuspendedFor` | The GPU's work waits, and the clocks leave the time out |
| HD textures | `tools/tvos/port`, `embed_hd_textures.sh` | Made once on the Mac from the disc, and put in both apps |
| HDR | `GameViewController.swift` | The screen's headroom each refresh; on Apple TV, asking the TV for HDR10 first |

- **The user's disc is in the app,** and now its HD textures: 2.3 GB, for their own devices only.
- **A setting shows only where it can do something:** ray tracing by the chip, HDR by the screen, HD textures if they were built in.
- **Quick save, photo mode and the level editor** are the Mac's.
- **The controls screen always has rows,** a controller's as they come when none is connected. Without any, the disc's own controller screens would come up, and their layouts.
- **The scope's zoom buttons are on the left,** since the right thumb holds AIM.

## Writing new code

- **A new setting** goes in `SettingsKeys.swift` and both setup screens (`apps/macos`, `apps/ios`). They drifted apart for a month because nothing said so.
- **Work for the GPU:** `CommitWork` ([0006](0006-renderer.md)).
- **A thread with a clock of its own:** `os::SuspendedFor` ([0002](0002-threads-interrupts-and-time.md)).
- **A new folder in `content/`** has to be added to both apps' `CMakeLists.txt`. File names count their case on these devices, and usually not on a Mac.
- **Something the player presses in a menu** needs a touch button too: there are A, B, X, START and the D-pad.
- **A framework** may be missing from the simulator: the Apple TV's has no MPSGraph (`upscale/span.mm`).

## Checking it

- Compile all four presets without signing ([development.md](../development.md)). It catches most of what goes wrong.
- `FRONTLINE_BACKGROUND=<from>:<seconds>,...` in a headless run is the app going away. `kill -STOP` and `-CONT` suspend it.
- On a device, `FRONTLINE_*` variables go in with `devicectl device process launch --environment-variables`. `FRONTLINE_PERF=1` says how much memory the system still gives.

## Rejected

- **Making the HD textures on the device.** An Apple TV may lose them, and an iPhone would have a second way to build and test.
- **HDR on Apple TV by default:** it changes the TV's mode, which goes black for a moment.
- **Trying it in the simulators first:** they have neither the devices' memory limits nor their signing rules, and not all of the GPU.

## Limits

- **Played on a device** (iPhone Air, 4th-generation Apple TV 4K, 2026-12-30): the first step only, both apps built again. The settings, the controls screen, the new touch buttons, HD textures, ray tracing and HDR are compiled, and nobody has reported on them yet.
- **Speed:** on that Apple TV, D-Day held 60 fps with 1.0 GB used and 2.4 GB still free, but the GPU took over 13 ms a frame for much of it and 16.9 at worst, so there's little to spare for ray tracing. No other stage has been measured, and nothing on an iPhone.
- **The setup screen starts at the original's resolution** on every device; there are no defaults by chip yet.
- **The 3rd-generation Apple TV (A15)** can install it, unmeasured.
- **HDR on Apple TV** depends on tvOS telling an app its headroom. If it doesn't, the picture is as without HDR.
- **Aiming by touch:** the thumb that holds AIM or FIRE can't turn the view too.
- **Not tried there:** split screen, surround sound, an iPad.
