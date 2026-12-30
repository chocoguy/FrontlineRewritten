# 0017: Two guns, taken, refilled and picked

**Status:** accepted and done 2026-12-24 · **Covers:** ROADMAP GPM9 (weapon slots, the grenade button, enemies' guns, ammo crates) and ME6 (loadouts). The steps, numbers and checks are in [weapon-slots-plan.md](../port/weapon-slots-plan.md).

## Problem

The player carried every gun a stage handed out. What enemies dropped was ammo the stage's designers had chosen, often for another gun than the one they held. Nobody could choose what to start with.

## Decision

**The player carries any two guns, and everything about which ones is ours: native code around the disc's scripts, which aren't patched, and one data file.** Single player only, always on.

| Part | Where | What it does |
|---|---|---|
| The data | `content/levels/guns.json`, read by `platform/src/guns.mm` (`sdk/frontline/guns.h`) | By stage: the guns it starts with, what finishing it unlocks, what it borrows, its crates. For all: what each enemy gun is to the player, the rounds in it, and who lends it |
| The slots | `game/weapons/Slots.*` | Which guns are carried, switching, the start of a stage, the grenade button |
| Guns on the ground | `game/weapons/GroundGuns.*` | Enemies' guns and the ones put down; offers and swaps |
| Crates | `game/weapons/AmmoCrates.*` | One refill of everything each |
| The loadout | `game/weapons/Loadout.*`, `game/ui/LoadoutScreen.*` | What's unlocked, what was picked, and the screen |

- **A carried gun is what it always was:** `m_selectable` in `CPlayerObject::m_weapons`. So the scripts, the saves and the rewind needed nothing. Grenades and the ID papers take no slot (`slots::IsGun`).
- **The Player script does the work.** Taking up a gun and throwing a grenade go through its own states. Native code only answers which gun is next (`slots::Wanted`) and what the trigger does (`slots::Fire`).
- **The disc's pickups keep their scripts.** One there's no room for is told the player has no such gun, so it stays, and is then offered for a swap.
- **What enemies leave isn't one of the disc's pickups:** those are a pool of 25 that drops the oldest. Ours is a list of its own, in the game's memory, and bodies stay beside their guns.
- **A gun the stage hasn't got** is an import ([imports-plan.md](../port/imports-plan.md)), textures, hands and sounds with it.
- **Stages with a story start** (6_1, 2_3, 4_1) keep the disc's guns and what was carried in. Every other stage gives a quarter of each gun's maximum.
- **Unlocks aren't saved.** They follow from the stages the save has finished, so older saves count and New Game locks them again. The last choice is an option, shared by all saves.
- **The loadout holds the mission back.** Whatever starts one sends `GM_LOAD_MISSION`; the screen opens there, and sends it again once the guns are picked. So 6_2, which has no briefing, needed no case of its own.

## Writing new code

- **A new gun** ([0014](0014-new-models.md)) also needs a line in `kLooks` (`GroundGuns.cpp`), one in `kGuns` (`Loadout.cpp`), its `rounds` and `most` in `guns.json`, and a stage that `unlocks` it, or a setting.
- **Ask `slots::IsGun(type)`** before treating a weapon type as something in a slot.
- **To hand the player a gun,** use the disc's ways (`BIFunc_AddPlayerAmmo`, `AddAmmoOrWeapon`): both make room for it. Never set `m_selectable` on a third.
- **Something new for Action** goes in `slots::Prompt` and `slots::Use`, which must agree. A door in reach comes first.
- **What's placed in a stage** belongs in `guns.json` and the editor, not in code.
- **A prop with a picture on it** is a place with `"joint": "prop"` in `stickers.json` ([0013](0013-stickers.md)).

**Watch for:**
- **A start record can do more than give a gun:** 2_2's pistol also starts the music (`slots::SkipChild`).
- **A gun can be in a stage without its textures** (2_3's P38 and Panzerschreck). It then draws with those of the part before it. `gun_survey.py check` finds these.
- **The game can be frozen:** the editor stops the update, so what it changes has to show without one.

## Checking it

- `python3 tools/gun_survey.py check` holds `guns.json` against the disc, and `survey [stage]` shows both side by side.
- `FRONTLINE_GUN_TRACE=1` logs every gun given, taken, swapped and refilled, and every throw.
- `FRONTLINE_LOADOUT=14,20` picks the guns. `FRONTLINE_KILL_ENEMIES`, `FRONTLINE_PLACE` and `FRONTLINE_CRATE_SPOTS` are in [development.md](../development.md).
- `tools/smoke.py --draw-check` and `--rewind`, with a loadout the stages don't have, exercise the borrowed guns.

## Rejected

- **Patching the scripts:** the grenade and the switching would have been simpler to read there, but every stage has its own copy.
- **The disc's pickups for enemies' guns:** the pool is too small, and their scripts know nothing of the rounds left in a gun.
- **A new save section for unlocks:** a second record of what the finished stages already say.
- **Crates that refill without end, or one gun at a time:** the user's choice was one refill of everything.

## Not covered

- **Multiplayer** has its own guns, and is as it was.
- **iPhone, iPad and Apple TV** have it too ([0026](0026-iphone-and-apple-tv.md)). The touch controls have a grenade button, and X for the loadout screen; nobody has reported on either.
- **4_1's sleeve:** a borrowed gun shows an American one there.
