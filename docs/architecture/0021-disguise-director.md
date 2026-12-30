# 0021: Playing in disguise

**Status:** accepted and done 2026-12-30 · **Covers:** ROADMAP GP17 on On Track (`4_1`) and Operation Repunzel (`2_3`). The steps, numbers and checks are in [disguise-plan.md](../port/disguise-plan.md).

## Problem

Both stages start in disguise, and a script takes it away about a minute later. On the disc the disguise is one switch for the whole level: one man who sees through it ends it for everyone, some attack whatever the player wears, and hardly anyone asks him for papers.

## Decision

**A director decides for each soldier whether he's fooled or knows. It answers the scripts' own questions for him, and stops him when he has something to ask.** The scripts aren't patched. Single player only, always on.

| Part | Where | What it does |
|---|---|---|
| The data | `content/levels/disguise.json`, read by `platform/src/disguise.mm` (`sdk/frontline/disguise.h`) | Numbers by difficulty, lines, who's left alone, patrols |
| Who knows | `game/ai/enhanced/Disguise.*` | What gives the player away, when he's blown, when it works again |
| Questions | `game/ai/enhanced/Questions.cpp` | Enlisted men ask for papers; NCOs and officers study him |
| Holding a man | `game/ai/enhanced/Gestures.cpp` | Stops him, turns him, plays gestures, puts his gun away |
| Animations | `game/anim/AnimBorrow.*` | Single states from another stage's animation file |
| Ranks to go by | `ranks.json`'s `readable`, the stages' overlays | Headgear shows the rank; no leader blocks the way |

- **Few hooks, at the scripts' choke points:** their search for a target, their question whether the player is disguised, their messages, their animations. Each does nothing in other stages.
- **A held man's script isn't told.** What it wants him to play is remembered and played when he's let go, so nothing in it has to be undone. If it moves on by itself, it has him back.
- **Knowing is for good, blown isn't.** Blown means that someone who knows has the player, or had him a moment ago.
- **Patrols** are clones in the overlay, with a path and a spawn group of their own from `disguise.json`. They're made even with `FRONTLINE_DISGUISE=off`, since a soldier's script goes wrong without its path.

## Writing new code

- **A number** goes in `disguise.json`: one for all, or four for easy, medium, hard and unfair.
- **Another stage** needs an entry there, its ranks under `readable`, and the paper check's animations (`gestures`) unless it has them. Then look for what forces the disguise off or attacks whatever the player wears (`sleepers`).
- **After changing a leader, a rank or an overlay** run `tools/disguise_survey.py leaders`, with `--level unfair` too.
- **An added man** with a rank set by hand leaves the others' ranks as they were. Without one he joins the draw, and it changes theirs.
- **New gestures:** look at them with `FRONTLINE_DISGUISE_POSE`.

**Watch for:**
- **A soldier can go at any time.** Look him up again each frame, and don't write to his gun without.
- **Patrol paths** need open floor: the path nodes run closer to walls and benches than a man can walk.
- **Clones have their source's spawn group,** and stages remove groups behind the player.
- **A man who doesn't ask** usually has a wall before him, not a fault.

## Checking it

- `python3 tools/disguise_survey.py`: 27 situations in a minute and a half; `--level` for the other difficulties. `check` looks at the data only.
- `FRONTLINE_DISGUISE=off` plays the disc's rules, `FRONTLINE_DISGUISE_TRACE=1` says who learns what, and `FRONTLINE_DISGUISE_ASK` who asks.

## Rejected

- **Patching the scripts:** some twenty classes attack or ask in their own way.
- **Moving a man with his script's own states,** as the beach director does: the ordinary soldiers have none for this.
- **Making do with Repunzel's gestures:** it has one that fits.
- **A longer reach for leaders on Unfair:** at 7 m two passages can't be passed. They take less time instead.

## Not covered

- **The Golden Lion (`2_2`),** which has a disguise too.
- **Men in scenes of their own** (the drunk officers, the seated, those at desks) neither ask nor recognise him.
- **Bodies** aren't hidden or carried. One who finds a body asks for papers.
