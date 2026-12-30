# iPhone, iPad and Apple TV again

Hand-maintained. The design is in [0026](../architecture/0026-iphone-and-apple-tv.md). Plan approved 2026-12-30: both apps, last built at 2.0.0 in November, get everything the Mac app has had since. The November work is in [ios-status.md](ios-status.md) and [phase3-status.md](phase3-status.md).

**The user's choices**
- The agent compiles only (and runs the Mac's tests). The user runs both apps, on simulators and devices, and signs them.
- Ray tracing, HDR on iPhone and iPad, and HDR on Apple TV come too. Quick save and photo mode stay on the Mac.
- HD textures are made on the Mac during the build and built into both apps, like the disc.
- Tuned on the 4th-generation Apple TV 4K. The 3rd (A15) can install, with cautious defaults, unmeasured.

| Step | What | State |
|---|---|---|
| B0 | Both apps build | done 2026-12-30; runs well on Arona and AnimeBox (the user, the same day) |
| B1 | Settings, the controls screen, touch | done 2026-12-30, compiled only; **stop 2: touch and controller, menus to a finished level** |
| B2 | HD textures built in | done 2026-12-30, compiled only; to try with stop 2 |
| B3 | Ray tracing and HDR | done 2026-12-30, compiled only; **stop 3: by eye, and the runs for B4** |
| B4 | Speed and defaults | not started: it needs the runs of stop 3 |
| B5 | Installer, docs, release 2.1.0 | docs and `port.json` done 2026-12-30; the release not made |

## B0: both apps build (2026-12-30)

- **Little had broken:** the game's and the platform's C++ compiled as it was. The Xcode projects had to be generated again (`cmake --preset <name> --fresh`).
- **The tvOS simulator has no MPSGraph,** which the HD textures' upscaler uses. There `upscale/span.mm` is a model that never loads.
- **The layer's colors are sRGB's** on every platform now (`apps/shared/PictureLayer.swift`, the Mac's code). iPhones, iPads and TVs got them untagged, so a screen wider than sRGB would show them too strong.
- **The GPU's work waits while the app is in the background** (`platform/src/render/commit.h`). iOS and tvOS refuse it from there, and a sky or smoke being made then would have been missing. Every commit goes through `CommitWork`; `SetInBackground` also waits until the GPU has taken what it was given, so the system can suspend the app.
- **The clocks leave out the time the app was suspended** (`os::SuspendedFor`). The retrace and the sound's clock caught up on every tick they had missed, 160 for each second away, through a queue of 2,560. On the Mac a minute's worth passed in a rush without a crash; after an hour it would be 576,000.

**Checked:**
- All four presets compile and link, Debug and RelWithDebInfo. In both device apps: the seven content folders whole, the game image, iOS and tvOS 27.0 at least, and every symbol the game image needs.
- On the Mac: the twelve native tests, boot and all 19 stages with `--rewind`.
- The background, with `FRONTLINE_BACKGROUND=<from>:<seconds>,...` in headless runs: in play (3_2), while loading (6_1, five times), and in 2_2 with ray tracing, whose sky was interrupted and came out whole.
- A headless run stopped for 30 s (`kill -STOP`) goes on where it was.
- Two stages with the disc and the content on a case-sensitive disk, as the devices' are.

**Not checked:** anything on a device or a simulator. The shaders are compiled by the device as the app starts, so that's the first thing the run shows.

**Known:** `session.mm` uses audio session names that iOS 27 deprecates. They still work.

## Stop 1: the first device run (passed 2026-12-30)

The user: "Runs well on both platforms". AnimeBox's log (D-Day): no GPU errors, 1.0 GB used and 2.4 GB still free, 39 shaders made ahead in 3.9 s and none late after the first screen. The numbers for B4 are there too.

It replaces the 2.0.0 on AnimeBox (the same bundle ID). Saves from its memory card aren't read any more ([save-plan.md](save-plan.md)). The settings and touch controls are still November's: those are B1.

For the iPhone, from the repository root; for the Apple TV, `--platform tvos`, `--device AnimeBox` and another log name:

```sh
tools/tvos/port build --platform ios --disc "<disc image>" --device Arona
```

```sh
tools/tvos/port install --platform ios --device Arona
```

```sh
mkdir -p build/device-logs && xcrun devicectl device process launch --console --device Arona --environment-variables '{"FRONTLINE_PERF":"1","FRONTLINE_PIPELINE_TRACE":"1"}' com.frontlinerewritten.uslhq524fw 2>&1 | tee build/device-logs/arona-first.txt
```

- [ ] The setup screen opens, and Play starts the game: logos, then the main menu, with sound.
- [ ] Set Resolution to 1080p, start a new game, and play a few minutes of D-Day. The picture looks as on the Mac, in color and in the sky and sea.
- [ ] Leave the app in the middle of a level's loading, wait half a minute, and come back: the level has its sky and sea, and explosions have smoke.
- [ ] Leave it while playing for a few minutes, and come back: the pause menu is up, and the game goes on without a rush or a crash.
- [ ] Save, close the app, open it again, load.
- [ ] Apple TV: a controller plays, and B on the main menu offers Exit Game.

## B1: settings, the controls screen, touch (2026-12-30)

- **Settings:** the setup screen has 1999 mode, Sky, Water, Effects, Winchester slam fire and the Carrot Rifle, in the Mac's words. 1999 mode turns the Picture section off. (Ray tracing and HDR come in B3, HD textures in B2.)
- **The controls screen** (Options > Controller) is the Mac's now, with rebinding: `ControlsLink.swift` moved to `apps/shared`, its keyboard half for the Mac only. With no controller connected it shows a controller's buttons as they come, and says to connect one when asked to change them. Without rows the disc's own screens would come up, and New Game would ask for a layout.
- **Touch:**
  - X in the menus: deleting a save, clearing a control, the loadout.
  - **+** and **−** at the left edge while a scope is up. They hold the D-pad's up and down. On the left because the right thumb holds AIM. The game says when a scope is up through `NativeScopeUp`.
  - GRENADE and NEXT are 12 points lower: NEXT touched the pause button on the smallest iPhones.

**Checked:**
- All four presets compile and link; the Mac in both builds.
- The scope in 1_2 with a Springfield, headless: the hook follows it up and down, and D-pad up goes from 35 to 5 degrees.
- The controls link's code in a program of its own, in both its forms: 13 rows without a controller, and the note for each change.
- The touch layout, worked out for four screens from the iPhone 17e to the iPad mini: nothing overlaps or leaves the screen.
- Nine native tests. Boot and all 19 stages with `--draw-check`, 20 at once: 3_2 crashed once, in Metal's shader cache, which the 20 share on disk; then 18 runs of it passed. The same crash was there that morning, before any of this.

**Not checked:** all of it on a device.

**Seen on the way:** on the Mac the wheel zooms a scope *out* when turned up. Left as it is.

## Stop 2

Build, install and launch as for stop 1.

- [ ] The new settings are there, and are remembered. With 1999 mode on, the Picture section is greyed out and the game looks and sounds it.
- [ ] iPhone, by touch alone: Options > Controller shows the controls, and changing one says to connect a controller.
- [ ] iPhone: X deletes a save in Load Game, and does what the loadout screen says.
- [ ] iPhone: with a Springfield or the Carrot Rifle, hold AIM: + and − come up on the left and zoom. They go when you let go.
- [ ] iPhone: finish a level by touch.
- [ ] Either, with a controller: change a button in Options > Controller, play with it, and find it in the setup screen's Controller buttons too. Reset puts it back.
- [ ] Apple TV: the same screen with the Siri Remote alone doesn't get stuck.

## B2: HD textures built in (2026-12-30)

- **`tools/tvos/port build`** has a stage for iOS and tvOS, "Sharpening the textures", between reading the disc and setting up the project. It builds `frontline_upscale` for the Mac in a project of its own (`xcode-textures`, deleted afterwards), and runs it on the prepared disc into `build/port/textures`.
- **Once for both apps.** `textures.json` says what they were made from: the disc, and a hash of the upscaler's sources and `content/upscale`. The same again takes no time.
- **It never ships half of them.** Stopped, it goes on from there the next time; anything but all of them is an error that says what to do.
- **In the app** they're `HdTextures/`, copied by `embed_hd_textures.sh` (`FRONTLINE_HD_TEXTURES_DIR`; empty for none, as in the presets). Not "Textures": in the simulator, where case doesn't count, that's the folder of PNG replacements the game looks for.
- **The setting,** Textures: Original or HD, is in the Picture section, on unless turned off, and only there when the app has them.
- **The installer** shows whatever stage the script reports, so the 2.0.0 one can do it.

**Checked, with the stage's own code on the user's disc:**
- Fresh: 6,588 textures, the count the Mac app makes, in 26 s, and about 45 s to build the upscaler. Again: nothing to do.
- Stopped at 1,795 and gone on with, in a folder with a space in its name; and a pack cut in half and repaired. Both come out byte for byte as in one go.
- A full disk, and a disc without textures: each says so.
- All four presets with them and without, and with a folder that isn't there (refused). Without, an earlier build's are taken out.
- 1_1 headless from a read-only pack: 120 textures used.

**The whole script:** the user's build for the Apple TV, the same day, went through: signed, 2.28 GB, with all of the pack. The iPhone's hasn't been built with it yet.

**Not checked:** all of it on a device, with its memory and loading times.

**To try, with stop 2:**
- [ ] The first build shows "Sharpening the textures"; the second app's build says they're already made.
- [ ] Textures: HD looks sharper than Original in a level (it's read when the game starts, so quit to the setup screen to change it).
- [ ] Levels still load quickly, and nothing stutters as they start.

## B3: ray tracing and HDR (2026-12-30)

- **Ray tracing** is in the Picture section on chips that trace in hardware (`FrontlineRayTracingSupported`), off at first. It has Corrected lighting and Flash lighting on, as on the Mac.
- **HDR, iPhone and iPad:** there when the screen can be brighter than white (`UIScreen.potentialEDRHeadroom`), and on unless turned off, as on the Mac. `GameViewController.updateHeadroom` tells the game each refresh how bright the screen can get now.
- **HDR, Apple TV:** there when the TV is in an HDR mode or can be put in one (`AVPlayer.eligibleForHDRPlayback`), and off at first. With it on, `matchDisplay` asks for HDR10 where it asked for SDR, which the Apple TV does with Match Dynamic Range on. The game then follows the headroom as on iPhone.
- **Whether tvOS tells an app its headroom is the open question.** Without any, HDR looks as without it, and nothing breaks. The log says: `[hdr] asked the TV for HDR10; Match Content is on`, then `[hdr] <now> times white now, <most> at most`.

**Checked:** all four presets, and the Mac. The HDR10 description has BT.2020 and PQ in it. On the Mac at 1080 lines, both on, 45 s each in 2_2, 4_3 and 6_1 (which also went to the background): no GPU errors, 1.25 GB at most, in 2_2, against 0.87 without.

**Not checked:** all of it on a device.

## Stop 3

**The looks:**
- [ ] iPhone, HDR on: gunfire, fire and the sun are brighter than the menus' white. Turn the screen's brightness down a bit first: at its highest there may be no room above white.
- [ ] Both, Ray tracing on: gunfire throws shadows, water and metal mirror.
- [ ] Apple TV: Settings > Video and Audio > Match Content > Match Dynamic Range on, then HDR on in the setup screen. The TV goes into HDR as the game starts, and the colors stay right.
- [ ] Apple TV, if HDR looks the same as without: launch with `"FRONTLINE_HDR_CARD":"1","FRONTLINE_HDR_HEADROOM":"4"`. The card over the picture's upper half has squares of 1.25 to 8 times white in its first row. If they stand out from white, and from each other, the TV can do it and only the headroom is missing.

**The runs for B4,** each about a minute in the level, played: 1_1, 2_2, 4_3 and 6_1, at 1080p with 4x MSAA and HD textures, once as it is and, in 2_2 and 6_1, once with ray tracing on.

```sh
xcrun devicectl device process launch --console --device AnimeBox --environment-variables '{"FRONTLINE_PERF":"1","FRONTLINE_PIPELINE_TRACE":"1","FRONTLINE_WARP":"2_2:hard"}' com.frontlinerewritten.uslhq524fw 2>&1 | tee build/device-logs/animebox-2_2.txt
```

## Docs (2026-12-30)

At the user's word ("That should do it, update the docs"): README, ROADMAP, `port.json` (7 GB of disk space, measured at 6.0 with only one app holding the textures; no submodules), the design docs' limits, and [0026](../architecture/0026-iphone-and-apple-tv.md). They say what was reported from a device, which is B0, and what wasn't.

**Still open:**
- **Stops 2 and 3** haven't been reported on.
- **B4.** The setup screen starts at 480 lines on every device. From the one log there is (AnimeBox, D-Day, 227 s): 60 fps in play, the GPU over 13 ms in 97 of those seconds and 16.9 at most.
- **The release,** `tools/release.sh 2.1.0`, from a clean `main` that's pushed.
