# Two guns, enemy guns, ammo crates and loadouts (GPM9, ME6)

Hand-maintained. Plan approved and complete 2026-12-24. How it works, and what to know for new code, is in [0017](../architecture/0017-weapon-slots.md). The player carries two guns, throws grenades with a button of their own, takes the guns enemies carried, and refills at ammo crates. Last comes the loadout screen: two guns picked before each stage from those unlocked.

## The user's decisions (2026-12-24)

- **Two slots, for any two guns.** Grenades and the ID papers take none.
- **The Kar98k is a new gun of ours,** with the Springfield's hands and bolt, no scope, and the enemies' own model.
- **A crate refills everything once,** both guns and grenades, and is then used up.
- **A crate is one of the disc's wooden crates with a plain white AMMO stencil** on it as a sticker, the same in every stage.
- **Finishing a stage unlocks its guns.** Saves from before count.
- **The loadout screen comes after every briefing,** with the last choice picked already.
- **A stage starts with a quarter of each gun's maximum ammo** (said before G1, in place of the plan's full ammo).
- **6_1, 2_3 and 4_1 keep their own start,** without the screen.
- **Bodies stay for the whole stage** (said before G2), so the guns beside them do too.
- **The middle mouse button throws grenades as well as G** (said before G2). It was melee's second button; melee keeps V.
- With the plan: always on in single player; G or the left shoulder throws; Action swaps guns and opens crates; the Carrot Rifle is in the loadout list while its setting is on.

## Steps

The user commits after each step.

| Step | What | State |
|---|---|---|
| G0 | The survey and `guns.json` | done 2026-12-24 |
| G1 | Two slots, the grenade button | done 2026-12-24, tried by the user |
| G2 | Guns on the ground; bodies stay | done 2026-12-24, tried by the user |
| G3 | The Kar98k | done 2026-12-24, tried by the user |
| G4 | Ammo crates | done 2026-12-24, tried by the user |
| G5 | The loadout screen and unlocks (ME6) | done 2026-12-24, tried by the user |
| G6 | Docs and full checks | done 2026-12-24 |

## G0: the survey and the data (2026-12-24)

The game reads it from G1 on.

- **`content/levels/guns.json`** is the data for all steps: which gun each enemy gun gives, the rounds in a dropped one, the stage each gun is borrowed from, and for each stage its pair, what it unlocks and its crates.
- **`tools/gun_survey.py`** shows what the disc has beside it (`survey`), and `check` holds the file against the disc.

**What a pickup gives is its child's script** (`Colt45Weapon`, `GewehrSniperAmmo`), not the record's kind: some ammo looks like the gun. The silenced pistol has no ammo script, so 3_1's eleven small ones are all "guns".

**The starting guns were checked in the game:** all 19 stages headless, with `FRONTLINE_LEVEL_SAVE` at 4 and at 45 seconds. 6_1 was still in its opening scene, where nothing is carried. The player isn't at his start marker in 3_1, 4_1 and 5_4, so the tool has his real place there.

**The pairs, until the loadout screen:**

| Stage | The disc gives | Pair |
|---|---|---|
| 1_1 | M1 Garand, Colt | both |
| 1_2, 3_1, 4_2, 5_1 | one pistol | the same, and a free slot |
| 1_3 | MP-40, Colt | both |
| 1_4 | Colt, MP-40, Springfield | MP-40, Springfield |
| 2_1 | Thompson, Colt, Springfield | Thompson, Springfield |
| 2_2 | Thompson, High Standard, Springfield | Thompson, High Standard |
| 3_2 | Gewehr 43, High Standard, MP-40 | MP-40, Gewehr 43 |
| 3_3 | High Standard, Winchester, Gewehr 43 | Gewehr 43, Winchester (the B.A.R. lies 16 m off) |
| 4_3 | StG 44, P38, Panzerschreck | StG 44, Panzerschreck |
| 5_2, 5_3 | P38, B.A.R., Gewehr 43, Bazooka | B.A.R., Bazooka |
| 5_4 | the same | B.A.R., Gewehr 43 (a Bazooka lies 14 m off) |
| 6_2 | Colt, M1 Garand, Thompson | M1 Garand, Thompson |

- **5_2 and 5_3 start with the Bazooka** because none lies about there, and 5_3 has rockets lying around. `check` keeps to that: where the disc has rockets, a launcher is sure to be had. 2_1's and 3_2's tanks are dealt with otherwise: the disc has no launcher there.
- **2_3 starts with the ammo carried out of 2_2,** which is none if the pistol was swapped there. `least` gives it 28 rounds.
- **From G1 a pair starts with ammo of its own,** as it will with the loadout. Many stages hand out empty guns and count on what was carried over, which two slots don't promise.

**Borrowed guns:** the enemies' guns a stage lacks come from three other stages at most (2_1, 2_3, 3_2, and 1_1 for 2_2's Garand). `check` doesn't measure what that costs; G2 does.

**Crates:** two to four a stage by how many enemies it has, none in 6_1. They're where ammo lies or health packs lay, picked as far from the start and each other as can be (`suggest`). Nobody has looked at the places yet, nor at what they stand on: that's G4.

## G1: two slots and the grenade button (2026-12-24)

`game/weapons/Slots.*`; the data comes through `sdk/frontline/guns.h` (`platform/src/guns.mm`). Single player only.

- **Which guns he carries** is what it was: `m_selectable` in `CPlayerObject::m_weapons`. So saves and quick saves needed nothing. Switching passes over grenades.
- **The start:** the disc's start records (`"skip"` in `guns.json`) aren't made, and the pair is given with a quarter of the most each can have in reserve, rounded up: 100 for the Thompson and MP-40, 75 for the M1 Garand, 65 B.A.R., 63 for the pistols, 60 StG 44, 38 Gewehr 43, 25 for the Springfield and the Winchester, 3 rockets. The magazine is filled from it. Guns carry nothing over between stages any more; grenades do.
- **The story starts** (6_1, 2_3, 4_1) keep the disc's guns and what was carried.
- **Full hands:** a gun on the ground, or ammo for one he doesn't carry, stays there, with nothing said. (G2 offers a swap.)
- **A gun a script hands over** takes the place of the one in hand.
- **The Carrot Rifle** was the second gun while its setting is on, until there was a loadout to pick it in (G5). On a story start it comes only if there's room.

**The grenade button** (G; the left shoulder, which used to reload as the right one does) runs the Player script through its own states: it asks for a switch to the grenade, is the trigger while it's in hand, and asks for the gun again. No script is patched.
- **In hand after about half a second,** thrown when the button is let go. A tap is the disc's soft underhand throw. Holding throws farther, for up to two seconds, counted from the press.
- **The gun is back 1.1 s after the throw** (1.8 at the disc's speed). The hands' speeds are at the top of `Slots.cpp`.
- **Grenade Cook** works as before: with it on, Reload starts the fuse while the button is held, and holding too long blows up in hand.
- **Bindings:** `NATIVE_ACTION_GRENADE`, the last free bit. In the menus the left shoulder is still the GameCube's Z, and in multiplayer it reloads. The touch controls have a button too, not tried.
- **HUD:** the grenades' number and picture, left of the ammo.

**Found on the way:** 2_2's start pistol also starts the music, so skipping it sends that cue. Loading a level's save gave the start again on top of the saved guns, fixed before anyone saw it.

`FRONTLINE_GUN_TRACE=1` logs guns given, taken and left, and each throw. `@GRENADE` is the button in `FRONTLINE_INPUT`.

**Checked,** headless: what each of the 18 stages with a start gives, against the table; tap, hold, the last grenade, none left; switching; a free slot taking the MP-40 in 1_2; the B.A.R. staying put in 3_3 with full hands; a gun handed over with full hands, through a temporary hook (1_3's own case wasn't reached); dying, and a quick save in the middle of a throw; a grenade cooked too long; the carrot rifle; all 19 stages with `--draw-check` and with `--rewind`; the ten native tests.

**Not checked:** the app's window, a real controller, mounted guns and ladders around a throw, multiplayer, iPhone and Apple TV.

## G2: guns on the ground (2026-12-24)

`game/weapons/GroundGuns.*`, single player only.

- **An enemy's gun falls from his hands as he dies,** the very model he held, and lies there for the rest of the stage. It holds between half a magazine and a whole one (`rounds` in `guns.json`), or one rocket.
- **Taking it:**
  - Walking over a gun he carries takes its rounds, and the empty gun stays.
  - With a slot free, walking over one takes it.
  - With both full, "Press F to Take MP-40" shows from 1.6 m, and Action swaps. The old gun lands in front of him with its own rounds, so he can swap back.
- **A door or a lever in reach comes first,** unless he's looking at the gun.
- **What the designers placed keeps the disc's scripts.** One there's no room for is offered the same way, and then handed over by its own script. One that comes empty (5_1's) has a magazine in it.
- **The disc's own drops** come where an enemy's gun isn't one the player can have. Grenades drop as they did.
- **Borrowed guns:** `borrow` in `guns.json` lists the enemies' guns a stage hasn't got for the player. They come from 1_1, 3_2 and 4_2 as imports, about 5 MB a stage.
- **2_3's own P38 and Panzerschreck have no textures** in its pack on the disc, and a part without one draws with the part before it, so they came out in the arm's skin and sleeve, there and wherever they were borrowed from 2_3 (fixed 2026-12-24). They're borrowed from 4_2 now, and 2_3 draws its own as 4_2's (`looks` in `guns.json`, `imports::DrawGunAs`). `gun_survey.py check` looks for both.
- **How they look lying there:** the soldiers' models. Nobody carries a silenced pistol, a Springfield or a carrot, so those lie as a Colt and a Kar98k.
- **At most 384;** then the oldest an enemy dropped goes. Placed guns and the player's never do.

**Bodies stay** (`game/world/Corpses.cpp`, ROADMAP GP3's second half) for the whole stage, at most 256. They faded after 90 seconds because they lagged badly once (2026-10-30), before the renderer was rebuilt. Now 100 living soldiers in view, which cost more than bodies, hold 60 fps on an M5 at 1080 lines: 4.5 ms of the game's thread and 4 to 5 of the GPU.

**The dying are left to finish:** when a new soldier needed room, the game removed the farthest one, and in 5_4 that was a dozen dying men in under a minute. Now it picks among the living only (`NativeCorpsePending`), and a stage that spawns soldiers without end has a body for every gun.

**Middle click:** bindings saved before there was a grenade button keep what the player changed. Only melee's old default gives the button up.

**Switches:** `FRONTLINE_KILL_ENEMIES=8,12` gives every enemy there is a lethal hit at those seconds. `FRONTLINE_PLACE=<seconds>:<x>,<y>,<z>,<yaw>[,<pitch>][;...]` puts the player somewhere, looking down for a pitch over 0.

**Checked,** headless: swapping for enemies' guns and back, each keeping its rounds; a borrowed MP-40 on 4_3 firing, with the stage's sleeve; a placed B.A.R. on 3_3; rounds off the ground; all 19 stages with every enemy killed as he comes, with `--draw-check` and with `--rewind`; bodies and guns still there after 100 seconds; the ten native tests.

**Not checked:** the app's window and a real fight, guns falling on stairs, trains and slopes, the middle button on a real mouse, iPhone and Apple TV.

## G3: the Kar98k (2026-12-24)

Weapon type 46, beside the carrot rifle in `game/weapons/NewGuns.cpp` ([0014](../architecture/0014-new-models.md) is how those work). It's in every single-player stage, for whoever takes one: enemies leave it with 3 to 5 rounds.

- **It acts as the Springfield** (hands, animations, rate, damage, 5 rounds, at most 100), with the enemies' Kar98k shot, and aims as the M1 Garand does: no scope, the same zoom. "Full Auto Springfield" leaves it alone.
- **It looks like the enemies' own model,** `KAR98.MSH`, as it is on the disc. `CDMesh::HangProp` puts it in the hands 13.5 cm forward, where its bolt's handle, grip and muzzle are within a centimeter of the Springfield's.
- **Its bolt moves,** which the plan didn't expect. The model is one strip, but its parts share no corners, so those wholly inside a box go with the bolt's joint (`Hang` in `platform/src/render/geometry.cpp`).
- **The model has no sights,** so it has ours: `content/models/kar98k_sights.glb`, made by `tools/kar98k_sights.py`. Its line is in `IronSights.cpp`; change both together.
- **`content/models/kar98k.glb`, if there is one, is used instead of all that.** One that can't be read is passed over, and the log says why.
- **It brings the Springfield's hands from 2_1** (in 2_1, from 1_3), so `borrow` in `guns.json` doesn't name it.
- `tools/viewmodel.py` also reads a soldier's gun now (`views KAR98.MSH`).

**Checked,** headless: the same presses give the Springfield's timing to the frame; the bolt in pictures beside the Springfield's; taking one with a free slot (2_3) and by swapping (2_1), each keeping its rounds; the sights on the aim point to 0.01 pixel; with the carrot rifle on; a good and a broken `kar98k.glb`; a level save with one in hand; all 19 stages with `--draw-check` and with `--rewind`; the native tests (`frontline_scenetest` has the parts and boxes).

**Not checked:** how it looks and sounds in the app, up close and in motion.

## G4: ammo crates (2026-12-24)

`game/weapons/AmmoCrates.*`, single player only: 55 crates (one more in 5_2 since 2026-12-30), two to four in every stage but 6_1 (D-Day's beach).

- **Action opens one, once.** Both guns and the grenades go to their most, magazines too, and the paint wears off. With nothing to fill, "Ammo Is Full" shows and the crate stays as it was.
- **It's reached from 1.3 m** of its sides. The one he looks at, a crate or a gun, comes first (`slots::Use`, `slots::Prompt`), and a door in reach comes before both unless he's looking at them.
- **It's solid,** as the disc's props are.
- **The model** is the disc's `Crate_Wood_Train.msh`, a plain box from 1_3 and 4_2, imported where a stage lacks it.
- **The stencil** is `content/stickers/ammo.png`, on both long sides and the lid; `ammo-used.png` is what's left after. `tools/stickers/render.swift` draws them from the SVGs, as paint worn along the grain.
- **Stickers on props are new:** a place in `stickers.json` with `"joint": "prop"` is in a prop's own space, and `CStaticMesh::m_stickers` has what's on a mesh. They blend, but are drawn right after the props that don't: the level's own blended layers come later, and 2_1's dirt would lie under the paint.
- **Quick saves and checkpoints** have it all, since it's in the game's memory. A quick load makes a used crate new again.

**Where they stand:** the spots the survey tool first chose were where the disc kept its health packs, so some were on desks, bunks, rails and a bridge's girder. The game looked for better ones near them (`FRONTLINE_CRATE_SPOTS=1`): level floor, a flat wall behind, clear of props, room before it. Each one was then looked at in a picture. 5_2 is a cart ride, so two are at the end, where one walks, and one stands beside the start, to fill up at before the ride (the user, 2026-12-30).

**The heights in `guns.json` are kept** if they're within 20 cm of the floor, and else the crate goes to the floor: in 2_1 the dirt one sees is 10 cm over the floor one walks on.

**In the editor** (the Level window, "Ammo crates"): add one where you look, move it there, turn it, delete it, fly to it, and save. It shows at once, with the game frozen too. Only the stage's crates change in the file.

**Switches:** `FRONTLINE_CRATE_SPOTS=1` logs better places near each crate, five seconds in; `2` minds no props, for the train in 4_2. `FRONTLINE_GUN_TRACE=1` logs crates and what they fill.

**Checked,** headless: the refill, the full crate, and a used one after a quick load, in pictures; the editor's buttons by scripted clicks; all 19 stages with `--draw-check` and with `--rewind`; the native tests, with new ones for a prop's stickers and for changing the file.

**Not checked:** soldiers' paths around the crates in a real fight, how scarce ammo feels with them, a controller, and the frame rate (each is 12 triangles and three small pictures).

## G5: the loadout screen and unlocks (2026-12-24)

The rules are in `game/weapons/Loadout.*`, the screen in `game/ui/LoadoutScreen.*`.

- **It comes before every stage but 6_1, 2_3 and 4_1.** Whatever starts a mission sends `GM_LOAD_MISSION` and then `GM_KILL_SHELL`: a briefing's last page, Continue, Replay Level, or for 6_2, which has no briefing, the menu itself. The screen holds both back until the guns are picked, and then sends them itself.
- **The screen:** two guns on the briefings' paper, each with its ammo picture and the rounds it starts with. Up and down pick the slot, left and right change the gun. A or Start begins, X puts back the two guns the stage hands out ("Issued"), B goes back to the briefing, or to the main menu without one.
- **Locked guns** come after the others, greyed, with the stage to finish. The mission doesn't begin with one picked.
- **The same gun can't be in both slots,** so the other slot's is passed over.
- **Unlocks** are worked out from the stages the save has finished, by flag or by stars (the password for everything gives stars). A stage unlocks every gun it has for the player (`unlocks` in `guns.json`); 1_1 adds the Kar98k. The stage's own two can always be picked for it, and the Carrot Rifle while its setting is on.
- **The last choice is picked already.** It's kept in `settings.json` with the options, not in the campaign as planned: options are written as a stage loads, the campaign only once one is finished. If a gun of it is locked, the stage's own takes its place.
- **A gun the stage hasn't got** is borrowed as the enemies' guns are, from its stage in `donors`.
- **A stage started without the menus** (`FRONTLINE_WARP`, the editor's Apply) has its own pair. There the Carrot Rifle only takes a free slot.
- **Pictures by name:** the menus have no ammo pictures of the disc's to stand in for, so `NativePictureNamed` makes a texture that's drawn as one of `content/hud`'s.

`FRONTLINE_LOADOUT=14,20` gives those guns, by weapon type, to any stage but the three with a story start.

**Checked,** headless: the screen from a briefing, from the menu for 6_2, from Continue and Replay Level; going back to both; locked guns refused; the last choice kept over a stage and in the file, and one that's locked again; dying and starting over with the same guns; 2_3 going straight in; borrowed guns in hand in ten stages, in pictures; what's saved comes back (`FRONTLINE_SAVE_CHECK`); all 19 stages with other loadouts, with `--draw-check` and with `--rewind`; the native tests; `gun_survey.py check`, which now holds `most` against the disc too.

**Not checked:** the app's window, a real controller and keyboard, New Game played through to its first unlock, how the stages play with other guns, and iPhone and Apple TV. 5_2 and 5_3 hand out a Bazooka because none lies about there: whether anything in them is hard without one hasn't been tried.

## G6: docs and full checks (2026-12-24)

- **Docs:** [0017](../architecture/0017-weapon-slots.md), the ROADMAP, the readme's controls and features, and what [0014](../architecture/0014-new-models.md) says about handing a gun over.
- **`FRONTLINE_INPUT_TWO=1`** gives headless a controller 2 that does what controller 1 does, so a match can be started there for the first time. The buttons that lead to one are in [development.md](../development.md).

**Checked,** headless:
- **A two-player match:** firing, reloading, switching through every weapon with the grenades among them, ammo picked up, scores and pause. No slots, crates or prompts there.
- **Frame rate** at 1080 lines, 1_1 and 5_4 with and without their crates: 56 to 60 fps both ways, the GPU's time within 0.1 ms.
- **All 19 stages** with `--draw-check` and with `--rewind` as they come, and with `--rewind` on the debug build with a Springfield and a Bazooka.
- **The ten native tests,** and `gun_survey.py`, `stickers.py`, `assets.py` and `models.py check`.

**Still open:** 5_2 and 5_3 without a Bazooka, a real controller's left shoulder in a match (it should reload there), guns falling on stairs and trains, soldiers' paths around crates, whether ammo feels scarce enough, and iPhone and Apple TV, which haven't been built with any of this.
