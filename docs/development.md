# Development

How to build, change and check Frontline: Rewritten day to day. The code's layout and conventions are in [architecture/0004](architecture/0004-compiler-rules.md).

## iPhone, iPad and Apple TV builds

They're back since 2026-12-30 ([port/devices-plan.md](port/devices-plan.md)). Work mostly on the Mac (the `ninja` and `release` presets, the tests, headless runs), and compile the others when you change what they share, without signing or the disc:

```sh
cmake --preset ios -DFRONTLINE_DISC_IN_BUNDLE=OFF && cmake --build --preset ios-release -- -quiet CODE_SIGNING_ALLOWED=NO
```

`tvos`, `ios-sim` and `tvos-sim` go the same way. After adding or removing a file, configure again.

- **Work for the GPU** is committed with `CommitWork` (`platform/src/render/commit.h`), never `[commands commit]`: iOS and tvOS refuse it from the background. `FRONTLINE_BACKGROUND=<from>:<seconds>` tries that in a headless run.
- **A clock thread with deadlines of its own** asks `os::SuspendedFor`, since the system suspends the app there.

## Setting up

1. Put your extracted disc (USA, `GMFE69`) in `orig/GMFE69/disc` (`sys/` and `files/`). It's gitignored; never commit anything from it.
2. Put the game's executable at `orig/GMFE69/Moh2RelGC.dol`, then extract the piece of it the build compiles in (the built-in font):
   ```sh
   python3 tools/extract_dol.py
   ```
   They land in `build/extracted/`. (The installer does the same with `tools/tvos/port prepare`.)
3. Configure and build:
   ```sh
   cmake --preset ninja
   ```
   ```sh
   ninja -C build/ninja
   ```
   `ninja` is a debug build, `release` (RelWithDebInfo) the one to play and measure with.

## Running

- **The app:** `build/ninja/apps/macos/Frontline Rewritten.app`.
- **Headless,** without a window or sound, for checks:
  ```sh
  build/ninja/apps/headless/frontline_headless orig/GMFE69/disc 60
  ```
  `FRONTLINE_WARP=6_1:hard` starts a stage straight away (stages by disc folder: D-Day is 6_1), `FRONTLINE_INPUT` scripts controller 1 (`platform/src/pad.cpp`), `FRONTLINE_INPUT_TWO=1` adds a controller 2 that does the same (a match: `3:START,7:START,11:START,14:B,17:LEFT,19:LEFT,21:LEFT,23:START,27:A,30:A,33:A,36:A`), and `FRONTLINE_DISPLAY_RATE` with `FRONTLINE_DISPLAY_DUMP=<folder>` saves what the window would show each second.

  Headless saves nothing unless `FRONTLINE_SAVES=<folder>` says where. Use a new folder, never the app's own (`~/Library/Application Support/Frontline Rewritten/Saves`). [save-plan.md](port/save-plan.md) lists the switches that finish a stage, save inside a level and check what was saved.

## Changing the game code

The code in `game/` and `sdk/` is ours to change directly; there's no GameCube build to keep matching. New sources go in `game/Sources.cmake` under their folder. A hook in `sdk/frontline/` is only for something the platform provides or calls.

**Something new to save:** one line in the section it belongs to (`game/core/SaveGame.cpp`), with a fallback that suits older saves. It's written and read by the same line ([0007](architecture/0007-saves.md)). `FRONTLINE_SAVE_CHECK=1` compares every byte after an autosave.

## Checking a change

- **Tests:** build and run them after platform or shared changes:
  ```sh
  ninja -C build/ninja frontline_aitest frontline_datacheck frontline_limitertest frontline_mixertest frontline_ostest frontline_savetest frontline_scenetest frontline_sighttest frontline_textest frontline_upscaletest frontline_installertest frontline_launchertest
  ```
  `frontline_datacheck` takes the disc folder, and `frontline_upscaletest` can take it, then the texture dump and the upscaled folder, to check every texture; `frontline_launchertest` takes the disc folder and needs `FRONTLINE_HD_TEXTURES=<a folder to fill and delete>` (it upscales the disc for real; build it in `release`); the others take nothing.
- **Smoke test:** boots through the menus, then warps into every stage of missions 1–6 on Hard for 75 s each, headless. It catches crashes and hangs, not wrong behavior. About 7 minutes:
  ```sh
  python3 tools/smoke.py
  ```
  Mission 7 (the multiplayer maps) crashes when warped into, as it did before the restructure, so it's left out unless asked for (`--stages all`).
  After touching anything that draws, or that has a `Draw`, add `--draw-check`: every stage must also draw without changing the game ([0005](architecture/0005-update-and-drawing.md)). It walks and fires a little in each stage. About 4 minutes with `--seconds 60 --jobs 7`:
  ```sh
  python3 tools/smoke.py --draw-check
  ```
  After adding something a level keeps while it's played, or touching the OS layer or the mixer, add `--rewind`: every stage quick saves and goes back, makes a checkpoint, dies and goes on from there, and its memory must come back byte for byte ([0015](architecture/0015-rewind.md)):
  ```sh
  python3 tools/smoke.py --rewind --seconds 60
  ```
- **Pictures,** after touching the renderer: keep the build from before (`apps/headless/frontline_headless` and `game/FrontlineGame.so`), and have both draw one moment, three times each. The closest pair should differ in single pixels, not clusters ([0006](architecture/0006-renderer.md)). Two runs don't always stop at the same moment, so a soldier's pose or the camera's sway can differ. A stopped game hides its HUD: look at that, and at a movie, in a running one:
  ```sh
  FRONTLINE_WARP=1_1:hard FRONTLINE_FREEZE_AT=7 FRONTLINE_DISPLAY_RATE=30 FRONTLINE_DISPLAY_DUMP=<folder> build/release/apps/headless/frontline_headless <disc> 11
  ```
  ```sh
  python3 tools/picture_diff.py --closest old1.ppm old2.ppm old3.ppm -- new1.ppm new2.ppm new3.ppm
  ```
  `MTL_DEBUG_LAYER=1` has Metal check every call.
- **Stutter:** `FRONTLINE_PIPELINE_TRACE=1` says when all the planned shaders are made, and names each the game had to wait for (`[pipelines] late: ...`). Only the first screen of a run may be: anything else belongs in `PlanScene` ([0006](architecture/0006-renderer.md)). macOS remembers what it has made, so to see what a new player does, run a copy of the headless program from inside an `.app` with a bundle identifier that's never been used.
- **Smoke:** `FRONTLINE_PARTICLES=haze` with `FRONTLINE_PERF=1` and `FRONTLINE_FREEZE_AT` draws thick gun smoke into its own small buffer only every other second, to compare in one stopped moment. The Mac's GPU is shared with whatever else is running, so compare within a run.
- **Before handing over a build,** load a few levels with the debug build (`build/ninja`) at the settings it'll be played at, with the replacement textures: it's several times slower at loading them, which has found a crash the release build hid.
- **Code check, for changes meant to do nothing** (moves, renames, removing dead code): snapshot the game's compiled code before and after, and compare. Every function should come out the same.
  ```sh
  python3 tools/codecheck.py snapshot build/release build/codecheck/before.json
  ```
  ```sh
  python3 tools/codecheck.py compare build/codecheck/before.json build/codecheck/after.json
  ```
- **Sound:** record a run with `FRONTLINE_AUDIO_DUMP=<file.wav>`, headless too. `FRONTLINE_SOUND_TRACE=1` says where each sound is and what the walls, the distance and the room do to it. What to compare with and how is in [0009](architecture/0009-sound.md). How loud each stage is: `content/levels/sound.json`.
- **Skies:** `python3 tools/sky_survey.py [stages]` draws each stage's sky beside the disc's into `build/sky_survey/index.html`, and fails on a seam or a change in brightness that's too big. `FRONTLINE_SKY=original` brings the disc's back. The skies are in `content/levels/sky.json`; how they work is in [0010](architecture/0010-sky.md).
- **Water:** `python3 tools/water_survey.py [stages]` puts each stage's water beside the disc's in `build/water_survey/index.html`, and fails if a stage has none or it's much brighter or darker. `--cost` times both on the GPU. `FRONTLINE_WATER=original` brings the disc's back. The water is in `content/levels/water.json`; how it works is in [0011](architecture/0011-water.md).
- **Ray tracing:** `python3 tools/rays_survey.py [stages]` puts views without and with what glass and metal mirror side by side in `build/rays_survey/index.html`, and fails if that's much brighter or darker. `--of rays` compares all of ray tracing, `--cost` times it on the GPU, and `--sheets` lists a stage's textures by how much they cover, for `content/levels/shine.json`.
- **Effects:** `python3 tools/effects_survey.py [blasts]` puts each blast and fire beside the disc's at the same moment in `build/effects_survey/index.html`, and fails if one hides much more or less than the disc's, or draws nothing. `--cost` times both on the GPU. `FRONTLINE_EFFECTS=original` brings the disc's back. To see one in play, `FRONTLINE_EFFECT_AT=GrenadeExplosion+GrenadeSmoke,0,8,0` sets any off in front of the player; `FRONTLINE_EFFECT_AT=placed:DmitriParticle12` with `FRONTLINE_LOOK_FROM=89,-54,-1.5,-90` lights a fire standing in 1_1 and looks at it; `FRONTLINE_FLASH_AT=12+19+26,-1,4,0,90` fires guns' flashes, by weapon type. The looks are in `content/levels/effects.json`; how they work is in [0012](architecture/0012-effects.md).
- **Rays:** `FRONTLINE_RAYS_CHECK=1` with `FRONTLINE_RAYS=1` prints each second how many pixels a ray from the camera finds as the picture has them, and `FRONTLINE_SCENE_VIEW=raydiff` paints those it doesn't. Use it with `FRONTLINE_TEXTURES=off FRONTLINE_GRADE=0 FRONTLINE_AO=0 FRONTLINE_PARTICLES=off FRONTLINE_WATER=original`, since rays have none of those. Under 1% off is normal, and up to 6% in woods. `FRONTLINE_RAYS_WITHOUT=0` leaves a compartment out and must fail. `FRONTLINE_LIGHT_AT=behind,0,1.5,0,255,0,255` puts a magenta lamp behind the wall ahead: none of it may show on this side. Time anything that traces at 1440 lines with 4x MSAA: too much there makes the GPU drop frames (`frontline: a frame: ...` in the log), and smaller pictures hide it. How they work is in [0018](architecture/0018-ray-tracing.md).
- **HDR:** `python3 tools/hdr_survey.py [stages or blasts]` reads the real colors: what's over white in false colors beside each picture in `build/hdr_survey/index.html`, and it fails if anything but fire and the sky is over white or looks different from without HDR. `--only stages|sky|blasts` does a part. `FRONTLINE_HDR=alternate` with `FRONTLINE_PERF=1` and `FRONTLINE_FREEZE_AT=3` draws one stopped moment with and without it by turns. Headless has no headroom, so give it some with `FRONTLINE_HDR_HEADROOM=2`; `FRONTLINE_DISPLAY_DUMP` then writes a `.pfm` beside each picture, with what's over white. How bright the fire and the skies are is `over` in `content/levels/effects.json` and `sky.json`; how it works is in [0019](architecture/0019-hdr.md), and its other switches in [hdr-plan.md](port/hdr-plan.md).
- **Patches and rank insignia:** `python3 tools/stickers.py check` validates `content/levels/stickers.json` and the overlays' `"insignia"` blocks against the disc, and says if a picture doesn't fit a body that wears it. `survey [stage]` lists who wears what. With `FRONTLINE_STICKER_TRACE=1`, `compare <log>` checks a run against it. `FRONTLINE_STICKER_LOOK=422,60,1.4,25` draws from beside a soldier, by his record. How they work is in [0013](architecture/0013-stickers.md).
- **The player's guns:** `python3 tools/gun_survey.py check` validates `content/levels/guns.json` against the disc, and `survey [stage]` shows what each stage hands out, what its enemies carry and what's borrowed for them. `FRONTLINE_GUN_TRACE=1` logs the guns given, taken and left, and each throw (`@GRENADE` in `FRONTLINE_INPUT`). `FRONTLINE_KILL_ENEMIES=8,12` kills every enemy there is at those seconds, and `FRONTLINE_PLACE=<seconds>:<x>,<y>,<z>,<yaw>[,<pitch>]` puts the player somewhere. `FRONTLINE_LOADOUT=14,20` starts any stage with those guns, by weapon type. `FRONTLINE_CRATE_SPOTS=1` logs good places for ammo crates near the ones there are; the editor's Level window moves them.
- **D-Day's beach:** `python3 tools/beach_survey.py` plays four landings in a minute and fails if too few men are there or the share who make it isn't about half; `check` looks at the places in `content/levels/beach.json`. `FRONTLINE_BEACH=off` is the disc's, and `FRONTLINE_BEACH_TRACE=1` says each second who's where. How it works is in [0020](architecture/0020-beach-director.md).
- **The disguise:** `python3 tools/disguise_survey.py` plays its rules on 4_1 and 2_3 in a minute and a half, 27 scenarios (`--list`); `leaders` finds NCOs and officers who can't be got round; `check` looks at `content/levels/disguise.json`. `FRONTLINE_DISGUISE=off` is the disc's, and `FRONTLINE_DISGUISE_TRACE=1` says who learns what. `FRONTLINE_INPUT_CLOCK=level` times `FRONTLINE_INPUT` by the level's clock, as `FRONTLINE_PLACE` is, so the two don't drift apart on a busy machine. How it works is in [0021](architecture/0021-disguise-director.md).
- **Models of our own:** `python3 tools/models.py check` says what's in each file in `content/models` and whether the game can use it. `FRONTLINE_CARROT_RIFLE=1` has the carrot rifle in every stage, and `FRONTLINE_GIVE_GUNS=1` hands over every gun at once. How they work, and how to add a gun, is in [0014](architecture/0014-new-models.md).
- **Day and night:** `python3 tools/time_survey.py [stages]` puts each stage beside itself at the other time of day in `build/time_survey/index.html`, and fails if it's hardly darker or brighter, or too dark to play; `--reuse` keeps the disc's pictures while a look is tuned, and `check` looks at the files only. `FRONTLINE_TIME_OF_DAY=night` (or `day`) starts a stage that way, finished or not. How it works is in [0023](architecture/0023-day-and-night.md).
- **Text, menus and the HUD:** `frontline_datacheck` checks that every message and menu string fits. `FRONTLINE_SUBTITLE_TEST="1:One.|5:Two."` shows subtitles of your own, seconds into a stage. `FRONTLINE_CONTROLS="K,ESC,F"` is what's pressed when the controls screen asks for a key, and `none` brings back the disc's controller screens. `FRONTLINE_MENU_TRACE=1` logs what the menus' scripts do. The words are in `content/text`, the pictures in `content/hud`; how it works is in [0016](architecture/0016-text.md), and the presses that reach the controls screen are in [menu-plan.md](port/menu-plan.md).
- **HD textures:** `build/release/apps/upscale/frontline_upscale orig/GMFE69/disc <folder>` makes them, and `FRONTLINE_HD_TEXTURES=<folder>` has the game use them (`off`: not those in Application Support either). `--export <folder> <where to> [key ...]` writes them as PNGs. `tools/smoke.py` plays every stage with them with that in its environment. How they work is in [0025](architecture/0025-hd-textures.md).
- **1999 mode:** `FRONTLINE_1999=1` turns it on, whatever else is set. `tools/smoke.py` plays every stage in it with that in its environment. `FRONTLINE_1999_RATES=11025,18900` tries other sound rates: of effects and speech, then of music, long dialogue and films. How it works is in [0024](architecture/0024-1999-mode.md).
- **The free camera:** `FRONTLINE_FREE_CAMERA=8:live,20:off` (or `photo`, which stops the game) turns it on and off by the seconds a level's been up, `FRONTLINE_INPUT` flies it, and `FRONTLINE_FREE_CAMERA_TRACE=1` says where it and the player are each second. `@LIVE_CAMERA` in `FRONTLINE_INPUT` is the Mac app's F5. Photo mode's pictures need `FRONTLINE_PHOTOS=<folder>` in a headless run. How it works is in [0022](architecture/0022-free-camera.md).
- **Behavior:** play it in the app. Headless traces help find out why (`FRONTLINE_AI_TRACE`, `FRONTLINE_WEAPON_TRACE`, `FRONTLINE_REGEN_TRACE`, `FRONTLINE_GRENADE_TRACE`, `FRONTLINE_HIT_TRACE`, and `FRONTLINE_SHOT_TRACE` for how well enemies shoot, in view and out of it).

## Tools

| Tool | What it does |
|---|---|
| `tools/extract_dol.py` | The executable's built-in font, for the build |
| `tools/extract_textures.py` | Every texture on the disc as a PNG, with an index of where each is used |
| `tools/upscale_textures.py` | AI-upscales the dump's numbered level folders (4× models and characters, 2× level geometry) into `build/textures_up/`, one folder at a time and resumable; models go in `tools/upscale/` (ignored by git), and it runs under chaiNNer's bundled Python; the game draws its output in place of the originals ([texture-replacements.md](port/texture-replacements.md)) |
| `tools/smoke.py` | The crash test above |
| `tools/drawcheck.py` | Names what drawing changed, from logs made with `FRONTLINE_DRAW_CHECK=1` (`smoke.py --draw-check` runs it) |
| `tools/codecheck.py` | The code comparison above |
| `tools/picture_diff.py` | How much two pictures differ, for comparing two builds' renderers |
| `tools/sky_survey.py` | Every stage's sky before and after, with seams and brightness checked (above) |
| `tools/hdr_survey.py` | What's brighter than white with HDR, and that nothing else is (above) |
| `tools/render_bench.py` | What drawing costs, by stage, standing still and in a scripted fight ([renderer-plan.md](port/renderer-plan.md)) |
| `tools/models.py` | What's in a model of ours, and whether the game can use it (above) |
| `tools/carrot_rifle.py` | Makes the carrot rifle's model, `content/models/carrot_rifle.glb` ([new-models-plan.md](port/new-models-plan.md)) |
| `tools/bsdis.py` | Disassembles the level scripts (`.cbs`/`.sin`) |
| `tools/bpd.py` | Reads a level's placed objects (`.bpd`) |
| `tools/compartments.py` | The pieces a level's walls and collision come in, and whether any that share a place lack a rule (`check`; [load-levels-plan.md](port/load-levels-plan.md)) |
| `tools/audio.py` | What the disc's sounds are made of: formats, rates, and what the sound modules ask for ([native-audio-plan.md](port/native-audio-plan.md)) |
| `tools/build_report.py --sizes` | Lists runtime structs whose layout differs from the GameCube's |
| `tools/restructure/` | The 2026-12-19 restructure: the file map (`map.tsv`, `MAP.md`), `apply.py` that moved the files, `fix_paths.py` that rewrites old paths in text |
