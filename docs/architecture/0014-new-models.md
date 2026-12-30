# 0014: Models and guns of our own

**Status:** accepted (2026-12-23) · **Covers:** ROADMAP GPM8, the carrot rifle. How it was built and what was found on the way is in [new-models-plan.md](../port/new-models-plan.md).

## Problem

Every model came from the disc, in the console's own format, and the game knew exactly 45 weapons. There was no way to add either.

## Decision

**A new gun is a standard model file hung on a disc gun's hands, and a 46th weapon type that acts as that gun.** Nothing of the disc's is edited or replaced.

| Part | Where | What it does |
|---|---|---|
| The model | `content/models/*.glb` | glTF 2.0 binary, as Blender saves it. What it has to be: `platform/src/model_file.h` |
| Reading it | `platform/src/model_format.mm`, `model_file.mm` | Checks everything, and refuses a wrong file with a reason |
| Drawing it | `sdk/frontline/models.h`, `NativeModelPieces` in `platform/src/render/objects.mm`, `CDMesh::HangModel` | Its pieces become ordinary skinned meshes, each on its joint's bone, in place of the disc gun's parts |
| The gun | `game/weapons/NewGuns.*` | One table: type, name, model, the disc gun it acts as, and the stage that one comes from |
| Its hands, animations, scope and sounds | `game/world/imports/` | An import of that disc gun under a CRC of its own (`alias`) |

- **Rigid pieces, no skinning.** Every node at the top of the file is a joint, by name. All 21 of the disc's guns and grenades are made that way too.
- **`ActsAs(type)` for what kind of gun it is, the type itself for which gun it is.** Animations, flash, scope, sights, rates and kill counts ask the first. Slots, ammo and saves use the second.
- **The shell's tables stay at 45.** Their layout is copied whole across the reboot between stages. So kills count for the gun ours acts as, and ammo isn't carried from stage to stage.
- **A real one is never touched.** Ours has its own copy of the hands' mesh, even when both guns come from the same stage.
- **It's picked in the loadout** ([0017](0017-weapon-slots.md)). In a stage with a story start it's handed over once the player holds a gun of the stage's own, if there's a slot free. Openings without a gun, and disguises, play as on the disc.
- **Off means off:** with its setting off, nothing is read, imported or added to the weapon table.

**The Kar98k** (GPM9, 2026-12-24) is the second one, and differs in three ways. It's always there, since enemies leave it (`wanted` is NULL). It looks like a soldier's gun from the disc, put in the hands by `CDMesh::HangProp`, unless there's a `kar98k.glb`. And its record is changed a little (`newguns::DressRecord`): no scope. See [weapon-slots-plan.md](../port/weapon-slots-plan.md).

## Adding a gun

1. **Make the model** in Blender, or with a script as `tools/carrot_rifle.py` does. Name the top objects after the joints it moves with. [content/models/README.md](../../content/models/README.md) has the steps.
2. **Check it:** `python3 tools/models.py check <file> --hands <the disc gun's mesh>`.
3. **Add a line to `kGuns`** in `game/weapons/NewGuns.cpp`. Types go up by one from 45, and `kSlots` has room for three in all. The CRC is `tools/assets.py crc <name>`, which also says if the disc uses it.
4. **Give it a setting,** as `NativeCarrotRifle` has.
5. **Its sights** are those of the gun it acts as. For its own, add its type to `kSights` in `game/weapons/IronSights.cpp`.
6. **For the ground and the loadout,** see "Writing new code" in [0017](0017-weapon-slots.md).

A gun that behaves differently needs its own numbers in `newguns::AddProperties`, or its type in the tables in `RewrittenWeapons.cpp`, which look guns up by `ActsAs` now.

**Watch for:**
- **The Player script names some guns by number** (`tools/bsdis.py`): 14, 15 and 29 have a last-shot animation of their own, and 20, 21, 24, 25, 30, 33, 34 and 37 have cases too. `newguns::FiringState` covers the first three.
- **Colors come out about twice as bright** as in the file: the game lights what the player holds that way, and the disc's pictures are dark for it.

## Checking it

- `frontline_scenetest` reads a good file and refuses 36 kinds of wrong ones, the good one cut short anywhere, and with any byte changed.
- `FRONTLINE_CARROT_RIFLE=0|1` is the setting, `FRONTLINE_GIVE_GUNS=1` hands over every gun, and `FRONTLINE_WEAPON_TRACE=1` logs shots, reloads and the animations each gun plays.
- `FRONTLINE_SIGHT_NO_OVERLAY=1` keeps the raised gun in view, and `FRONTLINE_RELOAD_SPEED=0.12` slows its reload for pictures.

## Rejected

- **Converting models to the disc's format first:** a second file to keep in step, for a format with fewer bits.
- **Exporting and editing the disc's guns:** planned at first, then dropped as too kludgy. Edited files would also hold the disc's art, so they couldn't be shared.
- **One of the disc's unused weapon numbers:** there are few, and scripts and tables treat some of them specially.

## Not covered

- **Models in the level or in soldiers' hands,** pickups, and new animations or sounds.
- **iPhone, iPad and Apple TV** have them too, with the Carrot Rifle's toggle ([0026](0026-iphone-and-apple-tv.md)). The Carrot Rifle hasn't been tried there.
- **Multiplayer** never has them.
