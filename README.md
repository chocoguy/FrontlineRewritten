# Frontline: Rewritten
## Medal of Honor: Frontline Remastered for macOS, iOS, and tvOS (Unofficial)

![alt text](https://mangogravy.com/FRLogoSmall.png)

[![Listed on PlayPorted](https://playported.com/badge.svg)](https://playported.com/ports/2366-medal-of-honor-frontline/)

This repo has **no game data**. You need your own copy of MOH: Frontline (USA, `GMFE69`).

## What this is

This is an unofficial remaster of the Medal of Honor frontline game.
It has been rewritten (heh) from the ground up. With completely new behavior at every level making for fresh experience.
It's based off the Gamecube Decomp of the original game, all logic has been rewritten to take advantage of modern system architecture

The idea is push the game to levels where it would have been impossible in original hardware
"Rewritten" means that the game has fundamentally changed at every aspect from the original.

This game is not outdated! I want to improve it's playability while maintaining it's timeless heavily stylized look

**This project runs on Apple Silicon only (iOS, macOS, tvOS)**

## What it adds:

- Mouse and Keyboard support for macOS
- FOV Slider
- 720p, 1080p, 1440p, and 4K native rendering using the Metal API
- Smarter enemy AI
- Widescreen support
- Longer distance render
- Per Pixel Lighting
- Shadows and dynamic lighting
- Ray tracing on chips that do it in hardware (M3, A17 Pro and later): gunfire and explosions cast shadows, and water, glass and metal reflect the level
- HDR on screens that can show it: gunfire, fire, the sun and the moon are brighter than white
- HD textures, made from your own disc
- 1999 mode: the game as on a console of 1999
- Mods
- Two weapon slots, with a loadout to pick before each level
- Replay finished levels by day or by night
- Take the guns enemies drop, and refill at ammo crates
- Higher rate of fire for weapons
- Enemies drop items faster
- Crosshairs in all weapons
- M1 Garand can now be reloaded mid clip (Important!)


## Requirements

- An **Apple silicon** Mac
- macOS 27
- XCode 27
- tvOS: Apple TV 4k (3rd gen or newer) with tvOS 27. It's made with the 4th gen in mind: the game as it is now hasn't been tried on the 3rd, so start with a lower resolution there
- iOS: An iPad or iPhone with iOS/iPadOS 27
- About 7 GB free on the Mac to build for an iPhone or iPad and an Apple TV, and 2.3 GB on each of them
- CMake 3.31 or later and Ninja and Python 3: `brew install cmake ninja`

## Install

Let's try the **Frontline Installer!** It's a simple app that takes your legally obtained disc image and builds the game from it: a .app for your Mac, or installed straight on your iPhone, iPad or Apple TV. It also keeps them up to date.

1. **Download Frontline Installer** from the [latest release](https://github.com/chocoguy/FrontlineRewritten/releases/latest), unzip it, and ***drag it to Applications Folder*** It's signed and notarized.
2. Have you dragged the .app package to the ***Applications Folder?*** 
3. **Install Xcode 27** from the App Store and open it once. Xcode builds the game; you won't need to use it.
4. **Open Frontline Installer and follow Setup.** It checks what this Mac needs and fixes what it can: it downloads CMake, and installs iOS or tvOS support in Xcode if you want those.
5. **Choose your disc:** a disc image of your own copy (ISO, GCM, CISO, GCZ, RVZ, WIA or TGC), or a disc extracted with Dolphin. You can drop it on the window.
6. **On Game, choose Install On…:**
   - **This Mac:** **Frontline Rewritten.app** goes in your Applications folder, set up to find your disc.
   - **An iPhone or iPad, or an Apple TV:** pick the device. It has to be paired with Xcode, and a paid Apple Developer team signed in to Xcode (Xcode → Settings → Accounts). See [iPhone and iPad](#iphone-and-ipad-manualdev-install) and [Apple TV](#apple-tv-manualdev-install) for pairing.

   The first build downloads the source and takes about 15 minutes; later ones are quicker. **Activity** shows what it's doing.

**Updates:** when a new version is released, **Updates** shows it with its notes. **Update All** rebuilds it once and reinstalls it everywhere you installed the game. A device that's off is finished later. When a release needs a new installer, it says so and links to it: download it and open it instead of the old one. Your disc, devices and build carry over.

**Before an install expires:** iPhone, iPad and Apple TV installs stop opening when their profile expires, after up to a year. The Game screen shows when each one stops working; press **Reinstall** before then. Your saves are kept.

Everything the installer downloads and builds (the source, the Xcode builds, CMake, logs) stays in one folder, `~/Library/Application Support/Frontline Rewritten Installer`, never in the app: **Setup → Storage** shows its size, frees the builds (several GB) or removes it all. It runs `tools/tvos/port`, which also works from the Terminal (below).

The game saves by itself after each stage, and you can keep as many named saves as you like (Mission Log, or the menu after a stage). On the Mac they're in `~/Library/Application Support/Frontline Rewritten/Saves`, one readable `.json` file per save. On iPhone, iPad and Apple TV they stay on the device, and deleting the app deletes them. Saves from a GameCube memory card can't be used, nor saves made with version 2.0 or earlier.

**HD textures (Mac):** press **Upscale Textures** on the launcher's screen, and your Mac makes sharper textures for every level from your own disc. It takes about 20 seconds on an M5, longer on older Macs, and 812 MB. You can play meanwhile: it pauses, and goes on the next time you open the app. They're in `~/Library/Application Support/Frontline Rewritten/Textures`, and **Delete…** on the same screen removes them.

**HD textures (iPhone, iPad and Apple TV):** they're made on the Mac as the app is built, and come with it. That takes about a minute the first time. **Textures** on the setup screen goes back to the originals.

**The picture on iPhone, iPad and Apple TV:** the setup screen starts at the original's resolution. Set **Resolution** to 1080p or so before the first game. HDR is on by itself on an iPhone or iPad whose screen can show it. On Apple TV it's off: turn it on there, and Match Dynamic Range in the Apple TV's Settings (Video and Audio → Match Content), and the TV changes to HDR as the game starts.



## Controls


### Mouse and Keyboard

| Gameplay | Keys |
|---|---|
| Move / walk | W A S D / hold Left Shift |
| Look | Mouse |
| Fire / aim | Left button / hold right button |
| Jump / crouch | Space / C or Left Control |
| Action (also takes a gun, opens an ammo crate) | F |
| Reload / melee | R / V |
| Throw a grenade | Hold and release G or the middle button |
| Next / previous weapon | Wheel, or Q / E |
| Scope zoom | Wheel |
| Hint from HQ / frag counts | H / hold Tab |
| Pause / continue | Esc |
| Quick save / quick load | F3 / F4 (with fn on most Mac keyboards). Gone when the level ends |
| Live camera, to film the battle: you stand still and can't be hurt | F5, and F5 again to go back |
| Original or HD textures, to compare | F2 |
| Photo mode: fly round the stopped game and save pictures | In the pause menu |

| Menus | Keys |
|---|---|
| D-pad | Arrow keys |
| A / B | Return / Esc or Delete |
| START | Space |
| X Y Z L R | X Y Z L R |


### Gamepad

It's just the standard FPS controls. It should automatically bind to whatever controller you are using, You can change the bindings in the launch settings screen, or in the game itself: Options > Controller. On the Mac the same goes for the keyboard and mouse


### Onscreen controls

Only on iPhone and iPad. You can also connect a gamepad and use that instead: the touch controls hide while you play with it, and come back when you touch the screen.

- **Left side:** the stick, wherever your thumb lands. In the menus it's the D-pad.
- **Right side:** drag to look, and buttons for everything else. The pause button is at the top right.
- **Scopes:** while you hold AIM, **+** and **−** on the left zoom.
- **Menus:** A, B, X and START.

How opaque they are, the look speed and inverted look are on the setup screen.





















## Developer Setup 
If you just want to play the game, you can ignore all that follows.

**Work mostly on the Mac:** its builds, tests and headless runs are the quickest way to try a change. When it touches what the apps share, compile the iOS and tvOS ones too (see [docs/development.md](docs/development.md)).

1. **Clone the repository.** The game code is all in it (`game/`, `sdk/`); there's no submodule any more.

2. **Put your disc in place:** extract your disc (in Dolphin: Properties → Filesystem → Extract Entire Disc) into `orig/GMFE69/disc`, and put the game's executable, converted to a DOL, at `orig/GMFE69/Moh2RelGC.dol`. Then extract the piece of it the build compiles in (the built-in font):

   ```sh
   python3 tools/extract_dol.py
   ```

   They go into `build/extracted`, where the build looks for them. (`tools/tvos/port prepare --disc <your disc image>` does the same from a disc image, into `build/port/include`; pass `-DFRONTLINE_EXTRACTED_DIR="$PWD/build/port/include"` when you configure to use that.) `orig/` is gitignored: never commit anything from it.

3. **For the iOS and tvOS builds,** add those platforms in Xcode → Settings → Components.

## Building (Nerd Stuff)

**Xcode** (day-to-day work):

```sh
cmake --preset xcode
open build/xcode/FrontlineRewritten.xcodeproj
```

Run the `FrontlineMac` scheme. To build from the command line instead, use `cmake --build --preset xcode --target FrontlineMac`.

**For playing** (and for benchmarks and Instruments), build optimized. The `xcode` and `ninja` presets are Debug builds, which run the game code unoptimized; a Debug app run from Xcode also has Metal API validation on, which slows every draw.

```sh
cmake --preset release
cmake --build --preset release --target FrontlineMac
open "build/release/apps/macos/Frontline Rewritten.app"
```

In Xcode, `cmake --build --preset xcode-release` builds the same configuration (`RelWithDebInfo`). Set `FRONTLINE_PERF=1` to print a line a second saying where each frame's time went: frame rate, CPU, GPU, the waits, and draw and texture counts.


**Data check:** loads the converted file formats from your disc through the native loaders and validates them:

```sh
cmake --build --preset ninja --target frontline_datacheck
build/ninja/tests/datacheck/frontline_datacheck orig/GMFE69/disc
```

**Headless run:** boots the game with no window or sound for a number of seconds (a smoke test), optionally saving the displayed frame each second (and, with `FRONTLINE_AUDIO_DUMP=<file.wav>`, the sound):

```sh
cmake --build --preset ninja --target frontline_headless
build/ninja/apps/headless/frontline_headless orig/GMFE69/disc 10
```

**Smoke test:** boots through the menus, then warps into every stage of missions 1–6 on Hard for 75 seconds each, headless, and reports any crash or hang (about 7 minutes, release build):

```sh
python3 tools/smoke.py
```

**Code check:** for a change meant to leave the program alone (moving, renaming, removing dead code), snapshot the game's compiled code before and after and compare; every function should come out the same:

```sh
python3 tools/codecheck.py snapshot build/release build/codecheck/before.json
python3 tools/codecheck.py compare build/codecheck/before.json build/codecheck/after.json
```

**OS test:** checks the platform's threads, interrupts, alarms and heaps against the console's rules:

```sh
cmake --build --preset ninja --target frontline_ostest
build/ninja/tests/ostest/frontline_ostest
```

**Native build report:** compiles the game code, collects every error and rewrites `docs/port/build-errors.md`:

```sh
python3 tools/build_report.py
```

Add `--sizes` to list the structs whose native layout differs from the GameCube's

**Frontline Installer** (`apps/installer`) builds with the Xcode preset; local builds are signed ad hoc, and build the releases of `port.json`'s major version:

```sh
cmake --build --preset xcode --target FrontlineInstaller
open "build/xcode/apps/installer/Debug/Frontline Installer.app"
```

`build/ninja/tests/installertest/frontline_installertest` (target `frontline_installertest`) checks its logic. Releases are made with `tools/release.sh`: see [docs/release.md](docs/release.md).

### Editing the game code (Nerd Stuff)

The game code is this repo's own: there's no GameCube build to keep matching. The conventions are in [0004](docs/architecture/0004-compiler-rules.md), and the day-to-day workflow in [docs/development.md](docs/development.md). In short:

1. Edit the code in `game/<area>/` (or `sdk/` for what the game and the platform share). Headers sit beside their source; includes are relative to `game/` or `sdk/` (`#include "render/DynamicMesh.h"`, `#include "frontline/hooks.h"`).
2. Add new source files to `game/Sources.cmake`, under their folder.
3. Build, run the tests, and run `python3 tools/smoke.py`. For changes meant to do nothing, compare with `tools/codecheck.py`. Then play it.

### Apple TV (Manual/Dev install)


**One-time setup:**
1. **Your team:** sign in to Xcode with your developer account (Xcode → Settings → Accounts). Your **Team ID** is on developer.apple.com → Account → Membership details.
2. **Nothing to set up on developer.apple.com:** the app uses no capabilities there, so Xcode registers the App ID (`com.frontlinerewritten.<your Team ID in lower case>`, or your own with `--bundle-id`) and makes the signing profiles itself when you build.
3. **Pair the Apple TV with Xcode:**
   - The Apple TV and the Mac have to be on the same network.
   - On the Apple TV, open Settings → Remotes and Devices → Remote App and Devices.
   - In Xcode, open Window → Devices and Simulators, pick the Apple TV and click Pair. Enter the code it shows.
   - If the Apple TV asks to turn on Developer Mode, accept.

**Or from Terminal**, in the repository root. First check that this Mac has everything:

```sh
tools/tvos/port check --disc "<your disc image>"
```

Then build and install. `xcrun devicectl list devices` shows your Apple TV's identifier:

```sh
tools/tvos/port build --disc "<your disc image>" --device <Apple TV identifier>
```

```sh
tools/tvos/port install --device <Apple TV identifier> --launch
```

`build` reads your disc once, in a few seconds: it checks that it's the right version of the game and extracts the pieces the app needs into `build/port`. Your image is never changed. The first time, it also makes the HD textures from it (about a minute, 812 MB, used for the iPhone too). It then builds the app and signs it with the paid team signed in to Xcode (`--team` picks another). Xcode registers the Apple TV and makes the signing profiles itself. The app is about 2.3 GB, so installing takes a few minutes over the network. `tools/tvos/port clean` removes the build, the extracted disc and the textures.

The tool and the script agree on [port.json](port.json), which describes what the port needs, and on the events `--json` prints.


**Updating, and expiry:** an app installed this way stops opening when its development profile expires, after up to a year. Build and install again to renew it, or to update it after pulling changes. Installing over the app keeps your saves.

**Troubleshooting:**
- **A provisioning error when building:** check that the paid team is signed in to Xcode, and that the bundle ID isn't another team's (pass a different `--bundle-id`).
- **The Apple TV isn't found:** wake it up, and check that it's paired in Xcode's Devices window.
- **The app quits right away:** run it with its console to see why:
  ```sh
  xcrun devicectl device process launch --console --device "<Apple TV name>" <bundle ID>
  ```
- **Crash reports from the Apple TV:**
  ```sh
  xcrun devicectl device info files --device "<Apple TV name>" --domain-type systemCrashLogs
  ```


**Simulator:** the `tvos-sim` preset builds for the Apple TV simulator without signing. It leaves the disc out:

```sh
cmake --preset tvos-sim
cmake --build --preset tvos-sim
xcrun simctl install booted build/tvos-sim/apps/ios/Debug-appletvsimulator/FrontlineTV.app
SIMCTL_CHILD_FRONTLINE_DISC="$PWD/orig/GMFE69/disc" xcrun simctl launch --console-pty booted <bundle ID>
```

### iPhone and iPad (Manual/Dev install)


**One-time setup:**
1. Sign in to Xcode with your developer account, as for the Apple TV.
2. Connect the iPhone or iPad to the Mac with a cable (or pair it over the network in Xcode's Devices window), and trust the Mac. Turn on **Developer Mode** when it asks (Settings → Privacy & Security → Developer Mode).


**Build and install** with [Frontline Installer](#install): choose your disc, pick iPhone or iPad and your device, and press Build & Install.

**Or from Terminal**, in the repository root. `xcrun devicectl list devices` shows your device's identifier:

```sh
tools/tvos/port check --platform ios --disc "<your disc image>"
```

```sh
tools/tvos/port build --platform ios --disc "<your disc image>" --device <device identifier>
```

```sh
tools/tvos/port install --platform ios --device <device identifier> --launch
```

The script is the Apple TV's, with the iOS SDK. The App ID is the same one, so the Apple TV and iPhone apps share a bundle ID.


**Simulator:** the `ios-sim` preset builds for the iPhone and iPad simulators without signing, and leaves the disc out:

```sh
cmake --preset ios-sim
cmake --build --preset ios-sim
xcrun simctl install booted build/ios-sim/apps/ios/Debug-iphonesimulator/Frontline.app
SIMCTL_CHILD_FRONTLINE_DISC="$PWD/orig/GMFE69/disc" xcrun simctl launch --console-pty booted <bundle ID>
```


### Layout

| Path | Contents |
|---|---|
| `game/` | The game image (`FrontlineGame.so`), by area: `core/`, `math/`, `script/`, `world/`, `collision/`, `anim/`, `render/`, `ai/` (Rewritten's AI in `ai/enhanced/`), `player/`, `weapons/`, `audio/`, `ui/`, `editor/`, `mods/`, `entry/`; EA's libraries in `ea/`, the movie player in `movie/` |
| `sdk/` | What the game and the platform share: `types.h`, the GameCube SDK headers (`dolphin/`), the hooks between them (`frontline/`) |
| `platform/` | The GameCube system libraries, natively: OS, DVD, VI, PAD and audio; the saves; and the renderer, on Metal |
| `apps/macos/` | SwiftUI + Metal app shell |
| `apps/ios/` | The iOS and tvOS app: UIKit scene, SwiftUI setup screen, game controllers, touch controls (iOS), the save backup (tvOS) |
| `apps/shared/` | What the apps share: the bridge to the game, settings, the picture's layer, the display thread, controllers and their screen in the game |
| `apps/headless/` | The game without a window, for smoke tests |
| `apps/installer/` | Frontline Installer |
| `content/` | Rewritten's own data: the HD textures' model, level overlays, the color grade, the skies, how loud each stage is, the uniforms' patches and ranks, and models of our own |
| `tests/` | `datacheck` (file formats on your disc), `ostest` (the OS layer), `aitest`, `sighttest`, `limitertest`, `textest`, `upscaletest` (the HD textures' upscaler), `launchertest` (the launcher's HD textures section), `installertest` |
| `tools/` | `extract_dol.py`, `smoke.py`, `drawcheck.py`, `codecheck.py`, `extract_textures.py`, `upscale_textures.py`, `bsdis.py`, `bpd.py`, `build_report.py`, `restructure/` (the 2026-12-19 file map) |
| `orig/` | Your disc (gitignored) |
| `docs/` | [development.md](docs/development.md), `architecture/` (decisions on pointers, threads, byte order and code conventions), `port/` (feature plans and status logs) |



## Legal
Medal of Honor: Frontline is © Electronic Arts.

The HD textures are made with [4x-PBRify_UpscalerSPANV4](https://openmodeldb.info/models/4x-PBRify-UpscalerSPANV4) by Kim2091, released under CC0 1.0 ([content/upscale](content/upscale/README.md)).

Shoutouts to Claude