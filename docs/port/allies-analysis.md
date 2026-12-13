# Allies in more missions (GP14): analysis

Written 2026-12-12. It came from static analysis of the disc data and the decomp; nothing is built yet. The question was what it would take to give the player allies who follow them through more missions, especially D-Day stage 2 (`6_2`), into the bunker.

## Where allies are today

Allied soldiers (type 3, team 1) appear in 8 of the 19 single-player stages. Disc folder numbers aren't mission order; D-Day is folder 6.

| Stage | Allies | Their behaviour scripts |
|---|---|---|
| 1_1 | 22 | `AlliedSoldier_A` ×15, `SoldierB_Roamer` ×4, a jeep crew |
| 2_1 | 3 | `BuddyBarnes`, `Langteau`, `Buddy_Intro1` |
| 2_3 | 1 | `Prisoner_Buddy` |
| 3_1 | 2 | Captain Tarver (intro and idle) |
| 3_2 | 1 | `Civilian_LadyAtWindow` |
| 3_3 | 19 | `AlliedBuddy` ×14, `Kelso`, Nellans scene, `SoldierB_Roamer` ×2 |
| 6_1 | 38 | the landing craft, waders, stragglers, the captain |
| 6_2 | 3 | `DDay_Captain_Mission2Open`, `DDay_Warning_UnluckyFellow`, `DDay_Warning_CornerSoldier` |

None at all: 1_2–1_4, 2_2, 4_1–4_3, 5_1–5_4.

**How the counts were made:**
- `tools/bpd.py <stage> --type soldier` lists a stage's soldiers.
- A soldier's behaviour script is the name at record offset 0x4C (`ChildScript` in `objcreate.cpp`). The name at 0x40 is only the starter (`StartOnInitialize` and so on).

6_2's three allies are scripted set pieces, not fighters. Cloning them (as E3's stress test did) copies their scripts, dialogue included.

## The retail buddy system

`FrontlineDecompiled/src/game/buddy.cpp` is checkpoint-based, not a real follow:

1. `BuddyManager` calls `CreateBuddyDataStructures(slots, ready)`, then `SetBuddyPathGroup(slot, base)` for each slot.
2. Each buddy calls `AddBuddy(checkpoint)`. A buddy that doesn't get a slot waits on a ready list and replaces a slot buddy that dies.
3. Checkpoint volumes (`BuddyCheckpointAdvance`, `BuddyCheckpointStop`, `BuddyCheckpointSetCharge`) call `UpdateBuddyCheckpoints(n)` when the player enters them.
4. Each buddy behind the player is sent event 0xD3 with the path `pathBase + its next checkpoint`, and walks that hand-authored AI path.

Only 2_1 and 3_3 use it. Its classes (`BuddyManager`, `AlliedBuddy`, `AlliedSoldier_A`, `BuddyCheckpoint*`) aren't in the other stages' archives. Using it elsewhere needs three things:
- the classes borrowed from another stage
- checkpoint volumes placed in the level
- AI paths authored per checkpoint

## The engine's unused follow

`CAIObject::StartAStarPathWalk(CAIObject*)` in `AIObject.cpp` walks an A* path to another AI object and keeps re-planning as it moves (`m_pFollowObject`). The player is an AI object (`CAIPlayerObject`), so the player can be followed. The built-ins `AIStartAStarPathWalk` and `AIStartAStarPathWalkWithCurrentTarget` call it, but no script on the disc does. Scripts use only `AIStartAStarPathWalkToMovePoint`, in the Roamers.

How the scan was done: every class of every stage through `tools/bsdis.py <viv> <class> --thread N --summary`, looking for the buddy and A* built-ins.

## D-Day stage 2

**The A* graph is in pockets.** 6_2 has 475 path nodes, in 13 pieces with no links between them:

| Piece | Nodes | Where | z |
|---|---|---|---|
| 2 | 16 | the start trench (player start, the allies) | −6.3 to −4.6 |
| 4 | 17 | the MG nest | −6.3 |
| 3 | 55 | the trench system | −6.3 |
| 7, 9, 8 | 72, 58, 7 | the first bunker's floors | 0.2 to 1.0 |
| 0 | 67 | the first bunker's roof | 12.6 |
| 1 | 67 | the second bunker's roof (demo charge) | 12.6 |
| 10, 11, 12, 6, 5 | 27–35 | other levels inside | 5.8 to 6.4 |

The objective (`MObjective_6_2`, around (−44, −18, 4)) and the guns around (−50, −18) have no nodes within 24 m.

**Getting in.** The player enters the bunkers through scripted hatches; the stage has "hatch locked" and "will not open" prompts at (63, −9) and (−20, −14). Soldiers can't use them.

So neither the A* follow nor the buddy system can take an ally from the start trench to the bunker on this stage without new navigation data.

## Assets are per level

Each `level.viv` carries everything for its soldiers:
- bodies (`bmNN.dmf`)
- profiles (`soldier_*.cls`)
- skeletons (`.skl`)
- heads and headgear (`.msh`)
- AI weapons

Script classes are per archive too. A script's built-in calls are indices into the level's own `bsbifunc.dat`, so a class borrowed from another level needs its built-in calls renumbered.

- 6_2 already has GI models and the plain `SoldierA_Roamer` and `SoldierB_Roamer` scripts.
- Stages with no allies have no GI models.

## Voices

Allies inherit the Roamer voice thread (thread 2; see `enemy-voice-lines` in memory). It plays categories from the level's own voice bank, which on most levels is German. An ally on such a level would probably shout German lines.

## Recommendation: a native escort

A Rewritten-only escort in `game/native/ai/`, next to `director.cpp`:

**Following:**
- Record the player's position every metre or so as a breadcrumb trail.
- Escorts walk the trail and stop a few metres behind.
- The player's own path is walkable, so this needs no A* nodes.

**Combat:**
- While an escort has a target, its script fights as usual.
- `cover.cpp` could score cover close to the player for escorts.
- The escort takes over again when the escort is idle.

**Catching up:** if an escort is far behind and out of view (for example, after the player drops through a hatch), move it onto the trail behind the player, out of sight.

**Voice:** mute the Roamer voice for escorts, or send them to English lines where a level has them.

**Overlay additions:**
- An `escort: true` flag on a soldier.
- A behaviour script override for clones, so a clone of a scripted ally runs `SoldierB_Roamer`. The overlay loader refuses pointer writes today, so this needs a new edit kind that points 0x4C at a string the loader owns.

**Order of work:**
1. 6_2. Place 3–4 escorts in the start trench and test headless as in E3.
2. The other stages that already have GI models: 1_1, 2_1, 3_1, 3_3, 6_1.
3. Stages with no allies. These need GI assets borrowed from another level's archive (a loader fallback) and only make sense in combat stages. Many of them are solo stealth or disguise missions.

**Risks:**
- Allies' kills trigger the same group and kill events as the player's. That should be fine, but some set pieces could become too easy.
