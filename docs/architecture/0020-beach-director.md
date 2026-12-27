# 0020: D-Day's beach

**Status:** accepted and done 2026-12-26 · **Covers:** ROADMAP GP2 on D-Day (`6_1`). The steps, numbers and checks are in [dday-plan.md](../port/dday-plan.md).

## Problem

The disc's beach is empty, and more soldiers alone wouldn't fill it. Invisible volumes kill every man at the water's edge and again at the foot of the shingle, 14 spawners keep one man alive each, and the bunkers' bullets come from nobody.

## Decision

**A director runs the beach: native code that tells the disc's own men where to walk, when to get down and when they're hit, by numbers in one data file.** The scripts aren't patched. Single player only, always on.

| Part | Where | What it does |
|---|---|---|
| The data | `content/levels/beach.json`, read by `platform/src/beach.mm` (`sdk/frontline/beach.h`) | How many, what share makes it, the cover, the gunners' stretches, the boats' landing places |
| The director | `game/world/Beach.*` | The men's rushes, who falls and where, the six gunners |
| Landing craft | `game/world/Boats.*` | They come, unload, back off, or are hit and burn |
| What the dead leave | `game/world/Gear.*`, `game/world/Corpses.*` | Guns and helmets beside them, to look at only |
| Shells' marks | `game/render/ScorchMarks.*` | Dark sand, through the blob shadows' pass |

- **It only touches men its spawners made** (`SpawnerOf`). The captain, the pinned men and the bangalore keep the disc's volumes and scripts, so the objectives do too.
- **It speaks the scripts' language:** their own events and messages, and answers to their rolls by the place in the script that asks (`nai::CallSite`).
- **Who falls is drawn before he sets out,** against how many have fallen so far, so the share holds over any number of men. A gunner's burst then gets him there. Nobody else's bullets do.
- **Danger to the player is the disc's.** What fires at him is what did: the emitters shoot twice as fast and every other hit counts. The gunners leave him alone until he's inland, where the disc's triggers take over.
- **Everything is in the game's memory,** so quick saves and checkpoints bring it all back ([0015](0015-rewind.md)).
- **It lets go inland.** Past the shingle no boats set out, and the men behind go one by one while nobody looks.

## Writing new code

- **A number or a place** goes in `beach.json`, which says what each is. `tools/beach_survey.py check` looks at the places.
- **More of something scripted** brings its sounds as well: one line shouted by seventy men is a chorus (`MayPlay`).
- **A new hook** is a function in `Beach.h` that does nothing while the director's off, called from the disc's code with a comment that says so.
- **Something new that's solid** must stay level and reach the ground: a side that leans, or a bottom at head height, pushes the player into the ground for good. Walk him into it from every side and watch his height.
- **Men on something that moves** get their height from `beach::OnDeck`, and nothing touches them until they're off it.

**Watch for:**
- **An object being removed stays listed,** with `m_uniqueID` -1.
- **A message handler starts with** its message's data, sender, target and trigger.
- **The stage's invisible walls** cross the shore at both ends. What starts behind one stays there.

## Checking it

- `python3 tools/beach_survey.py`: four landings in a minute. It fails under 60 men alive or 15 on the sand a minute after the landing, or if the share who make it is past 45 to 55%. `--disc` plays the disc's beach.
- `FRONTLINE_BEACH=off` is the disc's beach, and `FRONTLINE_BEACH_TRACE=1` says each second who's where.
- `FRONTLINE_GEAR_LOOK` and `FRONTLINE_BOAT_LOOK` draw from beside what was dropped, or a boat.
- **Landings aren't repeatable,** so compare danger over several runs, moving in the open.

## Rejected

- **Raising the number of soldiers alone:** they'd all die in the same two lines of volumes.
- **New spline paths for the men:** they'd still walk in file. The engine's straight walk, from cover to cover, looks better and needs none.
- **Clones of the spawners:** telling a spawner early that its man is gone gives as many.
- **Soldiers of our own making:** theirs have the voices, the deaths, the uniforms and the ranks already.

## Not covered

- **Other stages:** they have as many soldiers as before (but for their overlays). The director knows only this beach.
- **The player standing for minutes with the shingle in view:** it fills to about 100 men, as nobody leaves while he's seen.
- **The boats have no engine sound.**
