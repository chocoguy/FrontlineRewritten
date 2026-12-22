# Development

How to build, change and check Frontline: Rewritten day to day. The code's layout and conventions are in [architecture/0004](architecture/0004-compiler-rules.md).

## For now: macOS builds only

**No tvOS or iOS builds until the project is in a good state.** Build and check on the Mac only (the `ninja` and `release` presets, the tests, headless runs). The Apple TV, iPhone and iPad apps and their presets stay in the repo, but nobody builds them for now, so they're expected to need fixes when they come back. Since the restructure (2026-12-19) their Xcode projects in particular need regenerating, since file lists and paths changed.

## Setting up

1. Put your extracted disc (USA, `GMFE69`) in `orig/GMFE69/disc` (`sys/` and `files/`). It's gitignored; never commit anything from it.
2. Put the game's executable at `orig/GMFE69/Moh2RelGC.dol`, then extract the few pieces of it the build compiles in (the built-in font and the memory card icon):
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
  `FRONTLINE_WARP=6_1:hard` starts a stage straight away (stages by disc folder: D-Day is 6_1), `FRONTLINE_INPUT` scripts controller 1 (`platform/src/pad.cpp`), and `FRONTLINE_DISPLAY_RATE` with `FRONTLINE_DISPLAY_DUMP=<folder>` saves what the window would show each second.

## Changing the game code

The code in `game/` and `sdk/` is ours to change directly; there's no GameCube build to keep matching. New sources go in `game/Sources.cmake` under their folder. A hook in `sdk/frontline/` is only for something the platform provides or calls.

## Checking a change

- **Tests:** build and run them after platform or shared changes:
  ```sh
  ninja -C build/ninja frontline_aitest frontline_datacheck frontline_limitertest frontline_ostest frontline_scenetest frontline_sighttest frontline_textest frontline_installertest
  ```
  `frontline_datacheck` takes the disc folder; the others take nothing.
- **Smoke test:** boots through the menus, then warps into every stage of missions 1–6 on Hard for 75 s each, headless. It catches crashes and hangs, not wrong behavior. About 7 minutes:
  ```sh
  python3 tools/smoke.py
  ```
  Mission 7 (the multiplayer maps) crashes when warped into, as it did before the restructure, so it's left out unless asked for (`--stages all`).
  After touching anything that draws, or that has a `Draw`, add `--draw-check`: every stage must also draw without changing the game ([0005](architecture/0005-update-and-drawing.md)). It walks and fires a little in each stage. About 4 minutes with `--seconds 60 --jobs 7`:
  ```sh
  python3 tools/smoke.py --draw-check
  ```
  After touching the renderer, `--picture-check`: the scene renderer's picture must match the GX path's, frame by frame ([0006](architecture/0006-renderer.md)). About a minute with `--seconds 30 --jobs 10 --boot 0`:
  ```sh
  python3 tools/smoke.py --picture-check
  ```
- **Code check, for changes meant to do nothing** (moves, renames, removing dead code): snapshot the game's compiled code before and after, and compare. Every function should come out the same.
  ```sh
  python3 tools/codecheck.py snapshot build/release build/codecheck/before.json
  ```
  ```sh
  python3 tools/codecheck.py compare build/codecheck/before.json build/codecheck/after.json
  ```
- **Behavior:** play it in the app. Headless traces help find out why (`FRONTLINE_AI_TRACE`, `FRONTLINE_WEAPON_TRACE`, `FRONTLINE_REGEN_TRACE`, `FRONTLINE_GRENADE_TRACE`, `FRONTLINE_HIT_TRACE`, and `FRONTLINE_SHOT_TRACE` for how well enemies shoot, in view and out of it).

## Tools

| Tool | What it does |
|---|---|
| `tools/extract_dol.py` | The executable's font and memory card icon, for the build |
| `tools/extract_textures.py` | Every texture on the disc as a PNG, with an index of where each is used |
| `tools/upscale_textures.py` | AI-upscales the dump's numbered level folders (4× models and characters, 2× level geometry) into `build/textures_up/`, one folder at a time and resumable; models go in `tools/upscale/` (ignored by git), and it runs under chaiNNer's bundled Python; the game draws its output in place of the originals ([texture-replacements.md](port/texture-replacements.md)) |
| `tools/smoke.py` | The crash test above |
| `tools/drawcheck.py` | Names what drawing changed, from logs made with `FRONTLINE_DRAW_CHECK=1` (`smoke.py --draw-check` runs it) |
| `tools/codecheck.py` | The code comparison above |
| `tools/render_bench.py` | What drawing costs, by stage, standing still and in a scripted fight ([renderer-plan.md](port/renderer-plan.md)) |
| `tools/bsdis.py` | Disassembles the level scripts (`.cbs`/`.sin`) |
| `tools/bpd.py` | Reads a level's placed objects (`.bpd`) |
| `tools/build_report.py --sizes` | Lists runtime structs whose layout differs from the GameCube's |
| `tools/restructure/` | The 2026-12-19 restructure: the file map (`map.tsv`, `MAP.md`), `apply.py` that moved the files, `fix_paths.py` that rewrites old paths in text |
