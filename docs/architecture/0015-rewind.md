# 0015: Going back in time is a copy of the game's memory

**Status:** accepted and done 2026-12-24 · **Covers:** ROADMAP GP1 (quick save) and GP15 (checkpoints). The steps, checks and numbers are in [quicksave-plan.md](../port/quicksave-plan.md).

## Problem

Dying started the stage over, and nothing inside one could be saved. What makes up a moment is spread over soldiers, scripts, doors, particles, sound and Rewritten's own AI, all full of addresses. Saving each by name is most of a rewrite, and every new feature would add to it.

## Decision

**Copy all of the game's memory at the end of a frame, and put it back in the same run.** Every address in it is still good, so nothing in the game needs code of its own to be saved.

- **One place.** Saving and loading both happen at the end of a frame in `main()`'s level loop (`rewinding::Point`), or right after it (`ToCheckpoint`), always in the same call of `main()`. So the running thread's stack is never copied, and `main()`'s variables must mean the same each time.
- **A quiet moment.** No disc read under way, and every other game thread asleep where it waits for work. That's nearly every frame.
- **What the platform keeps for the game** is a `RewindPart` (`platform/src/os/os_internal.h`): a flat block, a save and a load. There are four: heaps, time and alarms, ARAM, the mixer. The sound banks are shared by the copies that have the same.
- **The renderer isn't copied.** It's told, and looks at its textures again.
- **Two copies:** the quick save's, and the last checkpoint's. A quick save remembers its checkpoint and brings it back.
- **They go with the level,** at the reboot that ends each one.

`platform/src/os/rewind.cpp` knows how, `game/core/Rewind.cpp` when.

## Writing new code

- **What changes while a level is played** belongs in the game's memory: statics and `new` in `game/`. Then it goes back by itself.
- **If the platform has to keep it,** give it a `RewindPart`. A table read once as a level starts, and the same until it ends, needs nothing.
- **Never keep the system's memory in the game** (`malloc`, or a pointer to something the platform may free). The game image keeps its C++ library functions to itself for this reason (`game/CMakeLists.txt`).
- **What shouldn't go back,** like the options and the taunts he's heard, is read onto the stack before the load and put back after it (`GoBack`).
- **Time:** `OSGetTime` goes back with the game. Use `RunTime()` for what follows the real world.
- **Another place worth a checkpoint:** call `checkpoint::Ask()`. It waits for a good moment itself.

## Checking it

`python3 tools/smoke.py --rewind --seconds 60` saves, loads, dies and goes on in every stage, and compares the memory each time. Try the debug build too: it found what the release build hid.

## Rejected

- **A save by name,** as the campaign's ([0007](0007-saves.md)): it would survive quitting, but needs every kind of object, script and effect described. Still open, for checkpoints on disk.
- **The same copy, written to disk:** its addresses mean nothing in another run, or after an update.
- **Copy-on-write pages:** a plain copy takes a frame.

## Not covered

- **Quitting:** both are lost, by the user's choice.
- **Split screen** has neither.
