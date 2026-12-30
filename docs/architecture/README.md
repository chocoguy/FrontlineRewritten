# Architecture decisions

Phase 0 made these calls before any porting started. Each one records the problem, the decision, what was rejected and why, and how it was revised since (the restructure of 2026-12-19 among them).

| # | Decision | In one line |
|---|---|---|
| [0001](0001-pointers-and-memory.md) | Pointers and memory | All game memory lives in one arena. Pointers inside file structs are 32-bit arena offsets (`PTR32(T)`); everything else is a normal pointer. |
| [0002](0002-threads-interrupts-and-time.md) | Threads, interrupts and time | Real threads, but only one runs at a time, picked by a GameCube-style scheduler. Interrupts arrive at safe points. A 59.94 Hz clock drives game time. |
| [0003](0003-byte-order.md) | Byte order | CPU-read files are little-endian (the swaps turn off). GPU memory stays big-endian, as on hardware, and the Metal layer decodes it. |
| [0004](0004-compiler-rules.md) | Compiler, types and code conventions | Where the code lives (`game/`, `sdk/`), how it's edited and checked, the types and the compiler flags. |
| [0005](0005-update-and-drawing.md) | Update and drawing | The update produces everything a frame shows, for what's out of view too. Drawing only reads it, and a checker proves it. |
| [0006](0006-renderer.md) | Renderer | The game describes a scene and one native renderer draws it. It has replaced GX. |
| [0007](0007-saves.md) | Saves | Readable files with named, checked values, described once for writing and reading. The platform keeps them, never half written. |
| [0008](0008-whole-levels.md) | Whole levels | Every piece of a level is loaded before play, drawn and solid. A short table names the few that can't be shown together. |
| [0009](0009-sound.md) | Sound | EA's event system picks the sounds and one mixer of ours plays them, on the device's thread. The level around the player shapes them: walls, distance, echoes. |
| [0010](0010-sky.md) | Sky | The GPU draws each stage's sky once, as it loads, from a page of numbers. It stands still over the disc's horizon, and the disc's own is always there to fall back on. |
| [0011](0011-water.md) | Water | One moving surface drawn by the GPU in place of all of a stage's water, by a map made from the level as it loads. Only the picture changes, and the disc's own is always there to fall back on. |
| [0012](0012-effects.md) | Flashes, explosions and fires | The game keeps the disc's particles, and the GPU draws its own fire, smoke, earth and water where they are, from sheets it makes as the program starts. |
| [0013](0013-stickers.md) | Patches and rank insignia | Small pictures on a few of the body's own triangles, given soldier by soldier by uniform, stage and rank. No texture is changed. |
| [0014](0014-new-models.md) | Models and guns of our own | A new gun is a glTF file hung on a disc gun's hands, and a weapon type past the disc's 45 that acts as that gun. Nothing of the disc's is changed. |
| [0015](0015-rewind.md) | Going back in time | The quick save and checkpoints copy all of the game's memory at the end of a frame and put it back in the same run. |
| [0016](0016-text.md) | Text and menus | The disc's menus stay and run as they did. Core Text draws their words, our pictures stand in for theirs, and a few whole screens are ours. |
| [0017](0017-weapon-slots.md) | Two guns, crates and loadouts | The player carries any two guns, takes the ones enemies held, refills at crates and picks two before a stage. Native code around the disc's scripts, and one data file. |
| [0018](0018-ray-tracing.md) | Ray tracing | On top of the painted light: gunfire and blasts cast shadows, and water, glass and metal mirror what's there. Rays are traced ahead of the picture, never in its shaders. |
| [0019](0019-hdr.md) | HDR | Fire, the sun and the moon are drawn brighter than white, and fitted to the screen as it's shown. Everything else is as without it. |
| [0020](0020-beach-director.md) | D-Day's beach | A director runs the disc's own men across the sand, who falls, the gunners and the landing craft, by one data file. The scripts and the objectives are as they were. |
| [0021](0021-disguise-director.md) | Playing in disguise | Each soldier of On Track and Repunzel is fooled or knows, on his own. A director answers his script for him, stops him to ask for papers, and has leaders recognise the player. |
| [0022](0022-free-camera.md) | Photo mode and the live camera | Only the picture is drawn from somewhere else, and the game never sees its camera moved. The player's controls go to the camera, and nothing hurts him while he's filmed. |
| [0023](0023-day-and-night.md) | Day and night | A finished stage can be replayed at the other time of day. One small file of light beside its overlay, a sky, and a screen before the loadout. |
| [0024](0024-1999-mode.md) | 1999 mode | The game as on a console of 1999: its picture, HUD, health packs and sound. One switch in the launcher, which the settings answer for, so most code never asks. |
| [0025](0025-hd-textures.md) | HD textures | The launcher upscales the player's own disc on their Mac, with a small model that's part of the app. The game finds each texture by what's in it and draws it as it's kept on the disk. |
| [0026](0026-iphone-and-apple-tv.md) | iPhone, iPad and Apple TV | One UIKit app for all three around the same game, renderer and settings as the Mac's. What they can't do for themselves, the Mac does as it builds them. |

## Repo shape

```
FrontlineRewritten/
├── game/          the game image (FrontlineGame.so), by area: core/, render/, ai/, weapons/, ui/, ...
│                  EA's libraries (ea/), the movie player (movie/), MSL (msl/)
├── sdk/           shared by the game and the platform: types.h, dolphin/ (GameCube SDK headers),
│                  frontline/ (the hooks between them)
├── platform/      the GameCube system libraries' replacements (OS, audio, pads), the saves, and the renderer, on Metal
├── apps/          the Mac, iPhone/iPad and Apple TV apps, the headless runner, the texture upscaler's command line, the installer
├── content/       Rewritten's own data (level overlays, the color grade, the skies, how loud each stage is, the guns and ammo crates, D-Day's beach, the disguise, the uniforms' patches and ranks, models of our own, the font, the HUD's pictures, the changed text and the briefings)
├── tests/         native tests and the disc data check
├── tools/         extract_dol.py, smoke.py, codecheck.py, bsdis.py, bpd.py, extract_textures.py, ...
├── orig/          your disc (gitignored)
└── docs/          these decisions, development.md, port/ (feature plans and status logs)
```
