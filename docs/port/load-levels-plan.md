# E4: load entire levels

Hand-maintained. Plan approved and finished 2026-12-22. A stage loads all its walls, floors and collision at the start and keeps them, instead of four pieces at a time. The decision in short: [0008](../architecture/0008-whole-levels.md).

## Before E4

The world comes in **compartments**: a `.cpt` (geometry) and a `.cdb` (collision) each, in the stage's `comp.viv`. The GameCube had room for four. A stage starts with 0-3, and walking into a **loader** (a placed object, `CompartmentLoader`) names the four wanted from there on. `CWorldObject` reads the missing ones during play and drops the others.

Everything else (props, scripts, textures of models, animations) already loads up front. The speech banks (`*Load1-9.abk`) swap during play too; that's sound, so it was left for E5, which loads them with the level too (E5.5, 2026-12-23). Joining two stages is GP6.

## Steps

| Step | What | State |
|---|---|---|
| E4.0 | The survey tool, the disc checks, a kept build | done 2026-12-22 |
| E4.1 | Everything loaded, shown by the loaders' sets as before | done 2026-12-22 |
| E4.2 | Everything shown and solid | done 2026-12-22, played by the user |
| E4.3 | The squad AI and level saves use it; docs | done 2026-12-22 |

The user commits after each step.

## E4.0: what the disc holds (2026-12-22)

`tools/compartments.py` lists every stage, or one in detail. `check` fails if a stage breaks something below.

- **4 to 24 compartments a stage,** 220 in all, numbered without gaps. The game's tables hold 32 (`CPT_MAX_COMPARTMENTS`).
- **At most 122 texture swaps in one** (breakable glass and the like); the tables hold 512.
- **A whole stage is 2.5 to 16 MB,** and 27.9 MB for 2_2. The arena is 256 MB.
- **5_4, 6_1 and mission 7 are whole already:** four compartments, no loaders.
- **Every compartment is wanted by some loader,** and no loader names one that isn't there.

**What can't be shown together.** Two compartments that no loader wants at once may have been made without regard for each other. The tool compares what every such pair draws, on a grid of one unit. Two stages have pairs that share a place:

- **6_2 (Into the Breach)** has six. Compartment 13 is the beach and the sea from afar, for the view from the bunker's top at the end; it runs through the real beach (0) and the bunker's rooms (2, 7, 8). And the beach's cliff runs through the rooms behind it (6, 7).
- **3_2 (Yard by Yard):** 4 and 8 touch at the corner of two houses. Harmless.

This first called the cliff harmless too, as "rooms that meet at a wall". E4.2 found that it stands across a tunnel.

**Checked**
- `frontline_datacheck` now checks the numbers, the files, the loaders and the limits. Copies of 1_1 with a gap, a doubled half, a missing file, a loader naming number 7 where they end at 6, and 513 swaps each fail for that reason; an undamaged copy passes.
- `compartments.py check` fails when the game has no rule for one of 6_2's pairs.
- The nine test programs, and `smoke.py --draw-check`. The game itself is unchanged.

**Kept for comparing:** the release build from before E4 (`026cc78`) in `build/e3-reference`.

## E4.1: everything loaded, shown as before (2026-12-22)

`Gameloop_Init` loads every compartment before play (`CWorldObject::Load`), and nothing is read for the world after that. A loader only says which four are shown and solid (`CWorldObject::EnterSet`), so the game looks and plays as it did.

- **Gone:** the streamer, its cache of four blocks, its lists and requests. A loader's set applies whole at the next update, where the streamer took several frames and could leave a hole meanwhile.
- **When it applies:** in `CWorldObject::BeginUpdate`, not at once, because loaders are entered while scripts are running. The world has to be in the scene first: the scene holds its bounds.
- **Broken glass stays broken.** Before, a compartment that was dropped and read again came back drawn whole but no longer solid. Restarting the level mends every compartment, not only 0-3.
- **Level saves** take the last loader's set as it is.
- **A file that can't be read** is named in the log and left out; the rest of the level loads.
- **`FRONTLINE_WORLD_TRACE=1`** prints each compartment's loading time and every set shown.

**What it costs**
- **Loading:** about 25 ms a compartment, most of it the game's file layer reading 32 KB at a time. 2_2 takes about half a second longer to start, the others less.
- **Memory:** 2_2 peaks at 443 MB for the whole program, 396 before.

**Checked,** headless, against `build/e3-reference`
- **Loaders:** the player put inside 43 of them, all of 6_2's and two in each other stage that has any, starting from a set with one wrong compartment. The new build switched to the loader's own set in all 43. In the 19 where the game let the player be saved, the old build's save named the same four; in the rest he was still in the air, or dead.
- **Pictures:** every stage's start and those 43 places, frozen at one moment in both builds. Two runs of one build don't always match either, so nine of the cases that differed, the steadiest among them, were looked at: the HUD, the gun's sway, smoke, and a player still landing. No piece of the level was missing or extra, and many places matched to the pixel.
- **Restarting** after dying (5_2, from deep in the level) goes back to 0-3, as before.
- **Changing levels:** 2_2 to 6_2 and 4_1 to 2_2 in one run.
- **The debug build** at 1440 lines with 4x MSAA on 2_2 and 3_1.
- The nine test programs, `compartments.py check`, and `smoke.py --draw-check` on the menus and all 19 stages.

**Not checked:** breaking glass far away and restarting (E4.2), and playing it in the app.

## E4.2: everything shown (2026-12-22)

The whole stage is drawn and solid all the time. Streets, trains, bridges and rooms that ended in sky a few houses away are complete.

**6_2 has a rule** (`kApart` in `game/world/WorldObject.cpp`): the last loader's four always show, and any other shows unless it's kept apart from one that does. The loaders are the disc's own, so it changes where it always did.

| Where the player is | Shown |
|---|---|
| Beach, trench, first rooms | 0-5 |
| The bunker's middle | 1-9 |
| The gun rooms at the top | 7-11 |
| The view at the end | as on the disc |

- **Why the first and second differ:** the beach's cliff stands across the tunnel in 7, and it's solid. Shown together, the player couldn't get through.
- **Why the top is on its own:** the rooms below would show through the gun slits, as boxes in the air.

**Collision** skips compartments out of a test's reach (`CWorldVolume`). A miss still has to leave the collision as a full test does: a fiber asks for the nearest hit from then on.

**The render list** stops with a message when it's full, where it wrote past its end before. The most any view used is 141 KB of its 3 MB.

**What plays differently**
- Shots, grenades and enemies' sight are stopped by walls that weren't loaded before.
- Soldiers left far behind no longer freeze for want of a floor. The plan expected more: at the start of a stage nobody stands without one, because soldiers appear as the player gets near. Counted in all 17 stages with loaders, old and new: none.

### How it was looked for

`FRONTLINE_WORLD_TOUR=<folder>` with `FRONTLINE_FREEZE_AT=4` (`game/world/WorldTour.h`) does two things in a stopped level:

- **Paths:** every step between linked path nodes, and lines of sight between near ones, that's clear with the old four but blocked by something shown now. About half a million steps: none is blocked by a compartment the disc never wants there. 58 are blocked by walls it does want there at times, so they were solid before too, depending on the way one came.
- **Pictures:** about 3,700 views, from every loader and some path nodes, each with the old four and with everything. The 600 that differ were looked at in contact sheets. Nothing was out of place after 6_2's rule. In 2_3, 5_1 and 5_2 some loaders are deep under the floor, and those views show the level from below, as they did.

**For a new rule:** run it for the stage, look at what it saves, add the pair to `kApart`, and run `tools/compartments.py check`.

### Checked

- **The skip against the full test,** both run on every test while a player walked and shot in seven stages: about 200,000 tests, 100,000 hits, 0 different, at half the time or less. With the reach made wrong on purpose, hundreds differ. The check is gone again. Boxes hardly came up; `compartments.py check` makes sure that no triangle on the disc is outside the bounds the skip goes by.
- **The path check** without 6_2's rule finds the cliff in the way of 26 steps in the tunnel.
- **6_2's rule,** by putting the player in its loaders on the way up and back down: ten changes, each as in the table.
- **Glass:** all of it broken in every compartment of 1_1, then the player died: whole again everywhere.
- **Cost,** at 15 places deep in 2_2, 2_3, 3_1, 4_1 and 5_1 (`FRONTLINE_WORLD=sets` against everything): at most 1.0 million more instructions a frame, 2.8 to 3.8, and 115,000 triangles where it was 61,000. At the start of a stage, nothing measurable.
- **Hitches,** 2_2 at 1440 lines with the upscaled textures and all lighting: the longest frames are the same with the old four and with everything. The longest is the level's first, reading textures.
- **The debug build** at those settings on 1_1, 2_2, 3_1 and 6_2, walking and shooting: no crash, 624 MB at most.
- The nine test programs, and `smoke.py --draw-check` on the menus and all 19 stages.

**Played by the user:** 6_2 to its end, where the rule is, without a problem.

### The crash while flying (2026-12-22)

The user crashed in 2_2 with the Flying mod. Loading whole levels wasn't the cause: flying wakes far more of a level at once than walking does, and that ran into four old limits. Two are bugs in the original.

- **What crashed:** when the level's soldiers are all in use (15), a new one waits, and his trigger's script hears (event `0xF3`) once he's made. The original sent that script the wrong object. Only one script listens, for soldiers who start attached to a prop (2_2 has one, D-Day's landing craft ten), so it hardly ever showed.
- **Props ran out next.** A level could have 170 alive, and 2_2 flown through needs more. It's 512 more now (`NATIVE_EXTRA_PROPS`; no stage places more than 300). If there's no room all the same, the prop is left out and the log says so.
- **The scene's tables** held about 250 objects without a check; flying reaches 230. They hold 2,048 (`NATIVE_MAX_SCENE_NODES`).
- **The pool of collision boxes** had memory for more soldiers since the editor's E3, but was still set to 450.
- **Speech banks:** asking for one while another was loading put it over the first in the same memory, and crashed the sound thread. It waits now.

**Checked:** the crash was made to happen again on D-Day by sending every new soldier through the queue; with the fix the ten men are in their places in the boat. Then the player was dropped on one trigger after another, three a second, about 100 a run, in all 19 stages: 2_2 on eleven routes, and seven runs with the debug build. The first runs of this found the props, the boxes and the speech banks. All of that test code is gone again.

**Left alone:** the limit of 15 soldiers itself, which is the level's own (GP2). Far soldiers go to make room for near ones.

## E4.3: what hangs off it (2026-12-22)

**The squad AI** (`game/ai/enhanced/SightCache.cpp`) looks through the level's own collision. It used to read every compartment again into copies of its own.

- **Its files stay good.** They're named by a hash of the collision as it is on the disc, which is now taken as the level loads (`CWorldObject::m_collisionHash`).
- **Dying leaked memory.** Each restart read the copies and the sight tables again and never gave back the old ones: 26 MB a time in 4_3, 3.6 in 1_1. After six or seven deaths in 4_3 the game would have run out. It's been so since the squad AI was built. A restart now keeps the tables, which also saves reading them again, about a second in 4_3.

**Level saves** (`game/core/LevelState.cpp`) still hold the last loader's four, because 6_2 shows by them. If they're missing or wrong, the level starts from its first four, and the save is used; before, such a save was refused.

**Known and left:** in 6_2 the AI counts the beach's cliff, which isn't there while the player is in the tunnel it crosses. That hides 97 of about 81,000 views between path nodes, all but one of them from that tunnel. It was so before E4 too.

### Checked

- **The files:** in all 18 stages that have path nodes, the user's own files were read as they were (from a copy). Built anew from the level's collision, all 18 come out the same to the byte.
- **The AI against the game** (`FRONTLINE_SQUAD_PROBE=1`), all 18 stages: the AI's line test and the game's never differ, and no line is blocked in the game but clear to the AI. In 17 stages every one of 4,000 lines agrees; the 18th is 6_2, which never has everything solid.
- **Restarting** five times in a row in 1_1 and 4_3: the free memory stays the same to the byte. The old code, run the same way, loses the amounts above.
- **Level saves:** saved and started again in 1_1, 3_3 and at both ends of 6_2, 0 values different, and 6_2 shows the right pieces each time. Five kinds of bad list (none, three, one too high, one below zero, a word) all start with 0-3.
- **The debug build** in 3_3 and at the end of 6_2, from those saves.
- The nine test programs, `compartments.py check`, and `smoke.py --draw-check` on the menus and all 19 stages.
