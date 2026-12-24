# Quick save and checkpoints (GP1, GP15)

Hand-maintained. Plan approved 2026-12-24. F3 saves the exact moment and F4 goes back to it; completing an objective sets a checkpoint, and dying returns there instead of to the start of the stage.

## The user's decisions (2026-12-24)

- **Memory only.** Both are lost on quitting or leaving the stage. This replaces E3's "checkpoints survive quitting" ([save-plan.md](save-plan.md)); checkpoints on disk stay open.
- **Dying always returns to the last checkpoint,** never to a quick save. Without one, the stage restarts as before.
- **F3 saves, F4 loads,** on the Mac only. Checkpoints are for every platform.
- **A checkpoint at each completed objective,** as a start.

## How

One engine under both: copy all of the game's memory at one fixed point and put it back in the same run. Every address stays valid, so soldiers, scripts and doors need no code of their own. The point is the end of a frame in `main()`'s level loop, always in the same call of `main()`, so its stack is never copied.

It needs a quiet moment, when nothing is under way that the game's memory doesn't hold: no disc read, no interrupt waiting, and every helper thread (timer, file reader, sound driver) asleep where it waits for work.

## Steps

| Step | What | State |
|---|---|---|
| Q0 | Measure | done 2026-12-24 |
| Q1 | The engine | done 2026-12-24 |
| Q2 | Quick save (GP1) | done 2026-12-24, tried by the user |
| Q3 | Checkpoints (GP15) | done 2026-12-24, for the user to play through |
| Q4 | Full checks and docs | done 2026-12-24; the design is [0015](../architecture/0015-rewind.md) |

The user commits after each step.

## Q0: measured (2026-12-24)

`FRONTLINE_REWIND_TRACE=1` (`platform/src/os/rewind.cpp`) prints it every 600 frames. All 19 stages, their first 20 to 30 s with a little walking and firing, all at once on an M5:

| What | Result |
|---|---|
| The game image | 5.4 MB |
| The heap in use | 38 MB (1_2) to 72 MB (4_3) of 224 |
| Finding the pages in use | 5 to 12 ms on one core |
| Copying them | 3 to 11 ms into new memory, 1 to 3 into old |
| Quiet frame ends | 99% or more, and never two in a row that weren't |
| Why not | an interrupt that had just come, or now and then a disc read; never a thread |
| Loaded in play | disc reads (19 to 109) and up to 8 meshes; no world pieces, nothing into sample memory |

What follows for Q1:
- **Plain copies do.** No copy-on-write. Finding the pages costs more than copying them, so both go on several cores.
- **Waiting a frame is enough** where a moment isn't quiet.
- **Props' meshes are made on first use** (a helmet, a thing a script makes), so the renderer has to keep a freed mesh's number once there's a copy: an older one may still name it.
- **Pages the system has compressed** aren't "in core" to `mincore`. A copy has to ask for `MINCORE_PAGED_OUT` too, or it would miss them when memory is short.
- **State outside the game's memory:** the game image keeps none across frames (its host threads are joined at once, its `malloc`s are development tools'). In the platform it's the mixer, the alarms and OS heaps, the texture cache's "already checked", the mesh numbers, and for looks only the water's clock and boats and the last frame's motion.

Not covered: later parts of the stages, and dying. Q1's switches will get there.

Also moved: where the game's memory is found, out of `reboot.cpp` into `platform/src/os/game_memory.cpp`, for both.

**Checked:** both builds; `ostest`, `savetest`, `mixertest`, `scenetest`; a reboot from 1_1 into 6_1; boot and all 19 stages for 45 s.

## Q1: the engine (2026-12-24)

`platform/src/os/rewind.cpp`, called through `sdk/frontline/rewind.h`. A copy is 60 to 95 MB. On an M5 with nothing else running, a save takes 13 to 18 ms and a load 7 to 19: a frame, about.

| In a copy | Put back by |
|---|---|
| The game image's data and the arena's pages in use, without the stacks | `rewind.cpp`; pages used since are zeroed |
| OS heaps and arena bounds; alarms and the time; the animations' part of ARAM; the mixer | a `RewindPart` each (`os_internal.h`): a flat block, a save and a load |

- **The helper threads** (timer, file reader, sound driver) are asleep in the same place at both moments, so their stacks need nothing. Their host thread's state is inside their `OSThread`s, in the game's memory: the live one is kept.
- **The time goes on from the save's** (`OSGetTime`), so alarms are due when they were going to be. `RunTime()` is the clock that never goes back, for scripted input.
- **The mixer comes back to the sample,** music and speech included. It leaves off and goes on over 5 ms, so there's no click. The limiter isn't put back.
- **The renderer isn't copied, but told.** Every cached texture is compared with memory again at its next draw. A mesh that's replaced after a save stays under its number until the level ends. The next frame counts as a cut for the motion.
- **A quick save holds on to the checkpoint there was,** and brings it back with it. Copies are shared, so there are three at most, and they go at the reboot that ends every level.

- **The game keeps nothing in the system's memory.** The debug build did: dyld merged a C++ library function that both images had into the platform's, so a list in `ParticleSystem.cpp` grew in the system's heap, and the game crashed after a load. The game image now keeps those functions to itself (`game/CMakeLists.txt`). `FRONTLINE_REWIND_CHECK=1` looks for such addresses before each save.

**For new code:** what a level changes while it's played belongs in the game's memory, or in a `RewindPart`. A table the platform hands over must stay the same until the level ends.

**Changed from the plan:** an interrupt waiting isn't a reason to wait. Only clocks raise one then, and it means the same to the game before and after.

## Q2: quick save (2026-12-24)

`game/core/Rewind.cpp`, called at the end of each frame of a level.

- **F3** saves in single player, scenes included. Not when dead or dying, when the stage is over, or paused.
- **F4** goes back any time in the level: also dying, after dying and starting over, and from the pause menu.
- **"Quick saved", "Quick loaded" and "No quick save"** show at the top, as hints do. A scene in letterbox hides them.
- **Options** changed since the save stay as they are now.
- **In the menus** the keys do nothing, and aren't remembered for the next level.
- **The stage's results go back too:** time, shots and kills are those of the save.

**Checked,** headless:
- Memory compared after each load: all 19 stages, five loads each with a death before the last, and 25 in a row in 6_1. Not a byte differs, and the memory used stays at 542 MB.
- The third frame after a save and after two loads, all 19 stages: the same but for the message, and for things that move by part of a frame. In five stages the two loads' are the same to the pixel.
- Sound recorded over two loads: the same music each time, and no click.
- Loading while dying, after starting over, and paused; finishing the stage after two loads, its results, and saving.
- `ostest` and `mixertest` have a test each; the other eight native tests; `--draw-check` on all stages; the debug build at 1440 lines in eight stages.

**Not checked:** the keys in the Mac app, and stages far past their start.

**Corrected in Q3:** the test's death skipped the player's script, so the level never started over. "Loading after starting over" was only tested with a real one then. It works.

## Q3: checkpoints (2026-12-24)

- **When:** an objective the level lists is completed (`SetObjectiveStatus`, `game/ui/Pause.cpp`), from 5 s into the stage.
- **Then it waits** 2 s after the last one, since some are completed together and the last ends the stage; until he's on the ground and holds no live grenade; and until he hasn't been hurt for 3 s and no scene is on, but no more than 20 s for those two. If he dies first, there's none.
- **"Checkpoint reached"** shows at the top.
- **Dying, or failing the mission,** goes back there and fades in. Without one the stage starts over, as before.
- **A quick load** goes back to its own checkpoint too, so a later one is forgotten.
- **Quitting** from the pause menu forgets it, and Replay Level then starts the stage over. That's the way out of a bad one.

**Changed from the plan:** a checkpoint waits for a scene to end, or he'd see it again after each death.

**Found on the way:** a restart after a death loads a speech bank for the next taunt, so the banks do change during play. They're part of a copy now, 15 to 18 MB, once for all the copies that have the same. And the taunt came back with the memory, so he'd have heard the same one at each death: what's been said is now kept, and another is drawn.

**Checked,** headless:
- All 19 stages: save, load, an objective, a death, on from the checkpoint, and the quick save again, with every byte compared (`smoke.py --rewind`). D-Day apart, on the beach.
- Dying before the checkpoint is made, and without one; two objectives at once; a quick load behind the last checkpoint, then dying; seven deaths in a row (seven different taunts, the memory used stays the same); finishing the stage and going on into the next; quitting.
- No stage of missions 1 to 5 makes one by itself in its first minute.
- The debug build at 1440 lines in three stages, the ten native tests, `--draw-check` on all stages.

**Not checked:** objectives completed by playing. The tests complete them through the function the scripts call.

**Uneven:** 5_2, 5_4 and 2_1 have few objectives, and D-Day's first comes from the captain, up the beach. `checkpoint::Ask()` is there for more places.

## Switches (development)

| Switch | What it does |
|---|---|
| `FRONTLINE_REWIND=5:save,9:load,12:objective,20:die` | Quick saves, loads, completes the first open objective (or only asks for a checkpoint) or dies, that many seconds into each stage |
| `FRONTLINE_REWIND_CHECK=1` | Compares the memory with the copy after each load, and lists what in the game points to the system's memory before each save |
| `FRONTLINE_REWIND_PICTURES=<folder>` | The third frame after each save and load, for `tools/picture_diff.py` |
| `FRONTLINE_REWIND_TRACE=1` | How big and how long each was; every 600 frames, how many were quiet and what loaded in play |

`python3 tools/smoke.py --rewind --seconds 60` does the first two in every stage.
