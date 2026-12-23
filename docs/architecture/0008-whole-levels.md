# 0008: A level is loaded whole

**Status:** accepted (2026-12-22) · **Covers:** ROADMAP E4. How it was built and measured is in [load-levels-plan.md](../port/load-levels-plan.md).

## Problem

A stage's walls, floors and collision come in 4 to 24 **compartments**. The GameCube had room for four, so placed objects called **loaders** named the four wanted as the player walked into them, and the game read them during play.

Beyond those four there was nothing: no walls to see, no floor to stand on, nothing to stop a shot. Everything that reaches further than the player's own room had to work around that. The squad AI kept its own copy of the collision, and joined levels (GP6), a free camera (GP7), checkpoints (GP15) and more soldiers (GP2) would each have needed their own way out.

## Decision

**Every compartment is loaded before play and stays until the level ends. All of them are drawn and solid.**

- **`CWorldObject` holds them by number** (`game/world/WorldObject.h`). `Gameloop_Init` loads them, and nothing is read for the world during play.
- **Loaders still say where the player is.** `EnterSet` keeps the last four named. In nearly every stage that changes nothing.
- **Some can't be shown together:** 6_2 has a view of the beach from afar that runs through the real beach, and a cliff that runs through a tunnel. `kApart` in `WorldObject.cpp` lists such pairs, and the last loader's four decide which side shows.
- **Shown and solid go together,** always. What can't be seen can't be bumped into.
- **Collision tests skip compartments they can't reach,** so 24 cost about what 4 did.

## Writing new code

- **The whole level is there.** Test collision anywhere, at any time.
- **For the player's or a soldier's world,** use the scene's collision (`m_volume`), which leaves out what isn't shown.
- **From a worker thread,** use `CCDBObject::LineBlocked`, and only while the game thread waits: the game's own tests mark the collision as they go.
- **Per-level results worth keeping on disk** can use `m_collisionHash`, which is taken from the files before they're changed in memory.
- **A new pair that can't be shown together** goes in `kApart`; `tools/compartments.py check` finds pairs that share a place and have no rule.

## Checking it

- `tools/compartments.py check` and `frontline_datacheck` hold the disc to what this rests on.
- `FRONTLINE_WORLD=sets` shows only the last loader's four, as the GameCube did.
- `FRONTLINE_WORLD_TRACE=1` prints what loads and what shows.
- `FRONTLINE_WORLD_TOUR` compares the two all over a stage, in pictures and along the AI's paths.

## Rejected

- **A bigger cache with the loaders kept:** still holes in the distance, still reads during play, and still a list of what's there right now for everything else to ask about.
- **Drawing everything but keeping collision by loader:** walls one can see and walk through.
- **Loading on another thread:** half a second at the start of the biggest stage isn't worth it.

## Not covered

- **Speech banks** swapped during play until E5.5, which loads them with the level too ([native-audio-plan.md](../port/native-audio-plan.md)).
- **Joining stages** is GP6. This removes the swapping inside a stage, not the cut between two.
