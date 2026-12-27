# GR11: muzzle flashes and explosions, drawn by the GPU

Hand-maintained. **Approved and complete 2026-12-23** (decision: [0012](../architecture/0012-effects.md)). The disc draws flashes and explosions with pictures of 64 x 64 or less: one flash for every gun, spun at random and never more than 67% solid, and nearly all smoke from one gray blob. Shaders replace them.

## The user's decisions (2026-12-23)

- **Flashes are realistic** (changed 2026-12-23, after playing with N2's first, "punchy but believable" ones: too dramatic). Small, gone in two frames, pale by day and strong at night, uneven from shot to shot, more smoke than fire. N3's follow the same rule.
- **Explosions are flash, dirt and smoke:** a split-second white flash, then thrown dirt and dark smoke. Big fireballs only where the disc has fire.
- **Flash lighting stays a setting of its own.**
- **Effects is a setting** beside Sky and Water: Original or Realistic.

Smoke hides about as much as the disc's (within 20%), so fights aren't easier or harder to see in. Glass, splinters, leaves, feathers, bullet-hit puffs and sparks, steam, drinks and the cheat's explosions stay the disc's.

## Steps

The user commits after each, and looks at N2 to N5 before the next.

| Step | What | State |
|---|---|---|
| N1 | The setting, `effects.json`, each effect's identity in the renderer; nothing looks different | done 2026-12-23 |
| N2 | The player's own flash, with a look per kind of gun, and its puff of smoke | done 2026-12-23; made realistic after the user played with it, who approved it |
| N3 | Flashes of enemies, tanks, planes and mounted guns | done 2026-12-23; approved |
| N4 | Grenades and the fire explosions | done 2026-12-23; approved |
| N5 | Dirt, sand, water, concrete, mine and flak blasts, strafing, D-Day's bangers and bunker fire, burning wrecks, splinters | done 2026-12-23; approved |
| N6 | The editor's Effects section, `tools/effects_survey.py`, speed, all checks, an ADR, ROADMAP | done 2026-12-23 |

## The disc's effects

- **Flashes are drawn three ways.** The player's is a sprite under the gun (`CPlayerWeaponObject::Draw`) and the particle `MuzzlePuff`. Soldiers, tanks and mounted guns draw a mesh, soldiers and tanks one frame in four (`DrawMuzzleFlash`, `CTankObject::Draw`, `PlayerObject.cpp`). Planes and scripted guns use the particles `muzzle_flash` and `muzzle_flash_plane`.
- **Explosions are particle effects,** 243 of them, the same in every stage. A blast is several, each started on its own by a script, or by `CreateExplosionEffect` for a grenade.
- **An effect's id is its name's CRC-32,** for all 243, so files and switches use names.
- **The curl in the flash** the user circled was the upscaler's: a faint smudge it carved into a crescent. That one picture was moved from `build/textures_up` to `build/textures_rejected`, so Original has the disc's own.
- **Those standing in a level aren't among them.** The 464 placed ones (chimneys, wrecks, furnaces) were each set by hand, are named things like `Particle01`, and all have the id 0. They're known by their picture: 200 show the one gray smoke, 36 a flame.

## How it works

- **Settings:** `content/levels/effects.json` (format in `platform/src/effects_file.h`, fields in `platform/src/render/effect_looks.h`), read as a stage loads (`NativeLevelLightingFor`). An effect that isn't in it, or the setting on Original, gives the disc's picture.
- **The player's flash** (`flashes.*`, `flash_shader.cpp`): one square on the screen, worked out from noise each frame. A small white-hot core in thin burning gas with a few uneven tongues, seen through except where it's hottest, so it pales against a bright sky. `CFlashBin` (`PlayerWeaponObject.cpp`) puts it where the disc's sprite goes: over the scene, under the gun, smaller with the sights raised, none through a scope.
- **Where it is:** a little ahead of the muzzle (`ahead`), or the gun hides its middle, and placed with the gun's own view. The disc's is placed with the scene's, so with a wide field of view it's beside the muzzle, which only a big one hides. (In split screen, ours too.)
- **Each shot has its own shape, strength and time** (`CWeapon::StartFlash`): its number is the last frame's cosmetic spin, so no random number more is taken, and its age starts over with every shot. `frames` is how long a gun's lasts (the disc's: five), `vary` how much weaker some are.
- **Everyone else's, and mounted guns'** (`NativeShot`, `PlaceShot`, `shot_vertex`/`shot_fragment`): the same shape at the muzzle in the scene. Seen from the side it's longer along the barrel (`jet`), narrow at the muzzle, and doesn't burn back past it. `CWeapon::DrawShot` hands it over where the disc's mesh was drawn, with the shot's own age, so it shows for its whole two frames, not one in four.
- **They're drawn with the particles,** sorted among them by distance, so smoke in front covers one. Hence `CParticleSystemManager::IsUsed`: with no particles in view the pass was left out, and the flashes piled up until there were some.
- **How large:** `world`, half the width in meters (0.17 for a pistol, 0.28 a rifle, 0.3 an MG42, 0.9 a tank's gun), but never under 0.0035 of the distance, or a bunker 140 m off couldn't be seen firing. Fog takes at most 55% of the light, for the same reason: on D-Day it takes all of the disc's.
- **The scripts' and planes'** (`muzzle_flash`, `muzzle_flash_plane`): the look `flash` puts one of ours in place of the effect's 19 particles. D-Day's bunkers are these, not soldiers' guns. They're a frame old when first drawn.
- **Enemies' guns have types of their own** (their MP40 is 19, the player's 21), all listed in `effects.json`; `tools/weapon_survey.py --table 1_1` has them all.
- **By gun:** `flashes` in `effects.json`, by weapon type. `size` is over the disc's own for the gun (0.75 for the Colt, 1.8 for the BAR, 1 for the others, none for the launchers).
- **Colors are paler in the shader than on the screen:** the Vivid grade comes after, and turned the first ones red.
- **Particles with a look** (`look_shader.cpp`): the game still makes and moves them; the look says what's drawn where one is. `puff` (a gun's) is worked out live and keeps the disc's colors.
- **Fireballs and smoke come from sheets** (`effect_sheets.*`, `sheet_shader.cpp`): 3 fireballs of 36 frames and 4 puffs of smoke of 24, each a ball of folded noise marched through. They hold heat, light and thickness, not color, so one kind serves every blast. Two lives of a column of earth or water and two of a loose spray share a third sheet, and flames the fireballs' spare channel. Made once as the program starts, on a queue of their own: 86 MB, 0.45 to 0.49 s on the M5 with nothing else running. Until they're there, or if they can't be made, the disc's pictures are drawn.
- **Few and large, not hundreds:** the disc stacks up to 300 of one picture. `share` leaves some out by their seeds, always keeping the first 0.04 s' or a blast would start in pieces. For a gun's puff it leaves the first of each shot's, as thick as all of them (2026-12-26: a mounted machine gun's filled the screen 53 times over).
- **A blast is one thing:** `burst` has its parts fly out of the middle at once and slow down, ending where the disc's do; one that comes out late is as far burnt as the blast is by then; and it's white-hot for a tenth of a second whatever its size.
- **At the ground:** `ground` fades a look out over that height. The ground is looked for once, as the effect is placed (`CInstancedParticleSystem::m_floor`), so a blast in the air isn't cut. 
- **At a wall or a hedge:** while a blast of ours covers more than 0.08 of the screen (and until it's under 0.7 of that), the particles go through the particle buffer whatever the smoke setting (`HeldParticles::soft`), where the scene's depth can be read, and it fades out where it meets something solid. Before, its straight cuts showed as pale shards. The pass costs about 1.3 ms at 1440 lines.
- **Light:** smoke and soot take the light volume the weapon in hand is in (`NativeSmokeLight`), so they're dim and blue at night. The disc's are as pale anywhere.
- **Earth and water** (`dirt`, `splash`): streaks that thin out into clods or drops, each patch turned to fly out of the blast. `spray` has the loose bits only. Bits right at the camera fade, or they'd be as large as snowballs.
- **Flames** (`flame`) stay on what's burning and lick up about as far as the disc's particles rise; those go up over one another, which with ours looked like stacked roofs.
- **What goes on and on:** the disc has over a thousand flames in a campfire at a time. `most` is how many of ours there are, whatever its rate, and smoke then is as much thicker.
- **Splinters** (`chunks`) are worked out live: a few straight edges, and a facet along each.
- **`flash`** gives a blast of earth the flash the disc's lacks, two to five frames.
- **Those standing in a level** are `"picture <hash>"` in `effects.json`, the hash as in `build/textures/index.json`. `own` keeps the color the level gave each. Those that only add light are the disc's: a glow, not smoke.
- **Identity:** `NativeEmitter::effect`, from `CParticleSystem::Describe`; `LookOf` gives its look.

## N1: what was checked (2026-12-23)

- **Nothing looks different:** frozen frames of 1_1, 3_1 and 6_1 match the build before (`build/effects-reference`) to the last pixel.
- **The game:** `tools/smoke.py --draw-check` passes on the boot and all 19 stages, and drawing changes nothing. In those runs 43 of the named effects were drawn, and the placed ones in 15 stages.
- **The setting** reaches the renderer: with a file that has two effects, they're ours on Realistic and the disc's on Original. The setup screen's picker is built but nobody has clicked it.
- **The debug build** plays effects in 1_1, 3_1 and 6_1 at 1440 lines with everything on and Metal's checks.
- **Tests:** `frontline_scenetest` has the file both ways and the ids. (It hadn't compiled since GR10's last change to `water.mm`: a comma in a macro. Fixed.)

## N2: the player's flash (2026-12-23)

- **First version:** as large as the disc's, five frames, tearing into bits of flame. The user played with it: too dramatic. All eleven guns were looked at with it.
- **Now:** 0.2 to 0.65 of the disc's size, two frames (one for the silenced pistol), thicker smoke. Looked at frame by frame in the game with the Colt, Garand, Thompson, MP40, BAR and shotgun, by day and night; the others share their looks.
- **Sights and scopes:** raised sights have a smaller flash that leaves the target clear, a scope none, as the disc's.
- **Original is as before:** frozen frames of 1_1 and 6_1 match the build before GR11 to the last pixel; 3_1 is within 10 of 255, with no clusters, as its runs differ among themselves.
- **The game:** the test programs; `tools/smoke.py --draw-check` on the boot and all 19 stages (`g_FlashBin`, a queue of the renderer's, was added to the check's list); the debug build firing in 1_1 at 1440 lines with everything on and Metal's checks.
- **Cost:** the first version's shader took 0.8 to 1.2 ms per million pixels by itself on the M5. By the sizes now, that's under 0.4 ms at 1440 lines for any gun, for two frames a shot (reckoned, not timed in the game).
- **Not tried:** split screen.
- **To see every frame,** run slower and dump at the same rate: `FRONTLINE_RETRACE_RATE=30 FRONTLINE_DISPLAY_RATE=30 FRONTLINE_DISPLAY_DUMP_RATE=30`. At 60 a second the dump skips some. `FRONTLINE_GIVE_GUNS=1` with `@WHEELDOWN` in `FRONTLINE_INPUT` goes through a stage's guns (a grenade in between sticks: scroll past it).

## N3: everyone else's flashes (2026-12-23)

- **Looked at in the game:** soldiers with the P38, Kar98, MP40 and StG 44 at 1.5 to 24 m, the armored train cars in 4_2 (they draw as tanks do), the player's mounted MG42 at night beside the disc's, D-Day's bunkers from the water, and both effects beside the disc's. The disc's mounted flash is a solid blob that never goes out; ours flickers, and can be aimed past.
- **Seen only with `FRONTLINE_FLASH_AT`:** a tank's cannon and an MG42 nest's. The nests do fire theirs (traced in 6_2), but not where the camera looked. The Browning in 1_1, planes in flight and split screen weren't seen.
- **Original is as before:** frozen frames of 1_1, 3_1 and 6_1 match the build before GR11 to the last pixel.
- **The game:** the ten test programs; `tools/smoke.py --draw-check` on the boot and all 19 stages; the debug build in 1_1, 3_1 and 6_1 at 1440 lines with everything on and Metal's checks.
- **Heavy smoke:** in the particle buffer the flashes are within 8 of 255 of those drawn straight into the picture.
- **Cost:** not timed. A flash covers less of the screen than the player's own, for two frames.

## N4: grenades and fire explosions (2026-12-23)

- **What's ours:** `GrenadeExplosion`, `GrenadeBlast`, `GrenadeSmoke`; the fire and smoke of `ExpSmFire`, `ExpMdFire` and `ExpLgFire`; `Fireball` and `Fireball02`. A grenade is a flash of three frames, dirt and smoke, without a fireball. The splinters (`..._Shrap`) are the disc's until N5.
- **Hides about as much:** measured over a blast's life by how much of the background's detail is left (1_1, `FRONTLINE_EFFECT_AT`). Each run differs, as the particles are random; ours against the disc's over two or three runs: grenade 1.5 to 1.6 against 1.1 to 1.9, small 2.6 to 2.8 against 2.2 to 2.8, medium 1.7 to 1.9 against 1.7 to 2.0, large 11 to 15 against 11 to 14. Ours are thickest sooner. `Fireball` hides less, being nearly all fire.
- **Looked at in the game:** each blast in 1_1 by day and in 3_1 at night, a grenade and a large one from 3 m, and a live grenade (`FRONTLINE_GRENADE_DROP`). Not seen: the ones the scripts set off, in their places, and split screen.
- **Original is as before:** frozen frames of 1_1, 3_1 and 6_1 match the build before GR11 to the last pixel.
- **The game:** the ten test programs; `tools/smoke.py --draw-check` on the boot and all 19 stages; the debug build with Metal's checks setting blasts off in 1_1, 3_1 and 6_1 at 1440 lines, and in 4_3 at 720 without MSAA, with the smoke setting both ways.
- **Speed** (M5, 1440 lines, 4x MSAA, a large blast every second 7 m away): 6.1 ms a frame on the GPU against the disc's 9.6, and 4.6 with none. The disc's blends the screen over 34 times, ours 11.
## N5: earth, water, fire and wrecks (2026-12-23)

- **What's ours:** 118 of the 243 effects by name now, and the smoke and flames standing in the levels by picture. Left to the disc besides what was agreed: trains' and exhausts' smoke, dust off ceilings and crates, 5_1's jets and rocket smoke, the landing craft's spray, D-Day's red smoke, small sparks, and `ExpCave*`, which no script names.
- **Looked at in the game:** nearly every blast in 2_1's open field beside the disc's, four at night in 1_4, D-Day from the boat and in the surf as the scripts set it off, and the campfire in 2_1, the burning car in 1_1, the furnaces in 5_1, the shipyard's fires in 1_4 and the AA gun in 6_2 where they stand.
- **Not seen:** the bangers, mines and the bunker going up in their places on D-Day, tanks burning in play, flak over 3_1 and 4_1, planes' strafing on land, split screen.
- **Hides about as much,** by the most of the background gone in a run each: concrete 0.80 against the disc's 0.90, sand 0.55 against 0.62, water 0.27 against 0.26, bunker 0.20 against 0.27, banger 0.27 against 0.28, medium dirt 0.16 against 0.10, mine 0.34 against 0.26. Over the 20% that was agreed: dirt, mine (each a tenth of the view or less), and the U-boat's splash early on.
- **Original is as before:** frozen frames of 1_1, 3_1 and 6_1 match the build before GR11 to the last pixel.
- **The game:** the ten test programs; `tools/smoke.py --draw-check` on the boot and all 19 stages (after it, only the sheets' shader and numbers in `effects.json` changed); the debug build with Metal's checks setting off about a hundred effects each in 1_1, 2_1 and 5_1, with the smoke setting both ways and without MSAA in 5_1. (`build/release`'s `frontline_datacheck` isn't built by default and was out of date: use `build/ninja`'s.)
- **Speed** (M5, 1440 lines, 4x MSAA, one a second; 2.2 ms a frame on the GPU with none): water 9 m away 6.1 ms against the disc's 6.0, dirt at 7 m 5.9 against 5.9, sand at 9 m 4.8 against 4.4 (before its dust was made thicker), fires piling up 5 m away 6.5 against 8.0.
## N6: the editor, the survey and speed (2026-12-23)

- **The editor's Effects section** (Level window): every effect by name, those on the screen first; its look and sliders; **Play** before the camera, the whole blast or one part, with the game frozen too; the muzzle flashes, and firing them; the disc's to compare; Save. Tried headless with a scripted mouse (a slider, Save, Compare, Fire), not by hand in the app.
- **`tools/effects_survey.py`** stops the game, sets each blast off with the same random numbers and draws one moment with ours, the disc's and neither (`game/world/EffectsTour.*`), so nothing else differs. 30 blasts and fires, and 116 effects one by one, in under a minute. Tried on a broken file: it caught all three mistakes put in it.
- **It's stricter than N4 and N5 could measure,** and found more to put right. Measured over each blast's life, medium and large fires hid 72 and 56% more than the disc's, mines twice as much, flak over three times, a crashed plane nearly five, and standing fires 25 to 50% less. Those had their `cover`, `share` and `most` changed: all are now within a fifth, but for planes' strafing on land and water, a sandbag and fire on water, which hide under 0.4% of the picture whichever draws them. At night the disc's smoke glows, which the measure takes for detail, so the limit only holds in 2_1's field; 1_4 was looked at instead. The numbers under N4 and N5 are from before.
- **Speed on D-Day** (M5, 1440 lines, 4x MSAA, from the boat to the surf, two runs each): the worst second takes 3.8 to 4.5 ms a frame on the GPU against the disc's 6.0 to 6.4; the ride's mean 2.4 to 2.7 against 2.6 to 3.2.
- **Speed blast by blast** (`--cost`, at its thickest 7 m away): from 2.6 ms less than the disc's (a bangalore) to 1 more (a mine: 0.6 and 1.0 in two runs, before a last trim). Large dirt was 1.7 more, and has fewer, thicker puffs now: 0.5. A small one costs about 0.5 more, for the particle buffer's pass.
- **The sheets:** 86 MB, 0.45 to 0.49 s in the background as the program starts.
- **Original is as before:** frozen frames of 1_1, 3_1 and 6_1 match the build before GR11 to the last pixel.
- **The game:** the ten test programs; `tools/smoke.py --draw-check` on the boot and all 19 stages; the debug build with Metal's checks setting off about 90 effects each in 3_1, 6_2 and 4_3. (After these only two numbers of large dirt's and two of the mine's changed in `effects.json`.)
- **Still not tried:** split screen, multiplayer's maps, iPhone and Apple TV.

- **To compare pictures,** at most three games at a time, and four tries: the moment a freeze falls on wanders.

## Flicker (2026-12-26)

Fires and smoke that go on and on flickered: every time an emission died, about half of the particles left out and kept changed places, and the kept ones changed shape.

- **Why:** the disc's `UpdateSystem` moves a system's seed on, but kept only the last random number, the low 15 bits of the generator's state. The disc's particles need no more. `Thin` and the shader's `own` read the higher bits too. The whole state is kept now, and the disc's particles are the same as before.
- **Blinking,** the mean of |frame - half of (the one before + the one after)| from a still camera: the campfire in 2_1 0.73 before, 0.21 after, 0.32 with the disc's; the burning car in 1_1 0.076 before, 0.040 after.
- **Also:** a fire covering about 0.08 of the screen went back and forth between the picture and the particle buffer (28 to 79% of the frames in it, 58 m from the campfire). It changes once now, and stays.
- **The survey can't see flicker:** it compares single moments. Film every frame with `FRONTLINE_RETRACE_RATE=30`, `FRONTLINE_DISPLAY_RATE=30`, `FRONTLINE_DISPLAY_DUMP_RATE=30` and a still `FRONTLINE_LOOK_FROM`.
- **The survey's refinery is past its guard since:** 26 to 28% less than the disc's, from 17 to 18. Over six seeds it hides as much as before (21% less, 20 before): the look was always about a fifth thin, and the survey's one seed had been a lucky one. Its look is as it was. (With `refinery_smoke_1_3`'s `cover` at 1.9, not 1.5, it hides 6 to 17% less over four seeds.)
- **The game:** the nine test programs in `build/release`; `tools/smoke.py --draw-check` on the boot and all 19 stages.

## Switches (development)

| Switch | What it does |
|---|---|
| `FRONTLINE_EFFECTS=original\|realistic` | Over the setting |
| `FRONTLINE_SHEETS=off` | No sheets are made, so the blasts are the disc's |
| `FRONTLINE_EFFECT_AT=<name>[+<name>...],<right>,<ahead>,<up>[,<seconds>]` | Plays effects by name, that far from the player, every four seconds or that many. The game goes on otherwise than without it: each takes a random number |
| `FRONTLINE_EFFECT_AT=placed:<name>[+<name>...]` | Lights those standing in the level by their names (`tools/bpd.py`), where they are, a second in. Scripts light many only as the player comes near |
| `FRONTLINE_LOOK_FROM=<x>,<y>,<z>,<degrees>[;...]` | The picture is drawn from there while the game goes on where the player is |
| `FRONTLINE_EFFECTS_TOUR=<folder>` and the rest | What the survey uses: `game/world/EffectsTour.h` |
| `FRONTLINE_EDITOR_EFFECT=<name>` | With `FRONTLINE_EDITOR_SHOW=1` and `FRONTLINE_EDITOR_LEVEL=1`, the Effects section with that one chosen and playing, for dumps |
| `FRONTLINE_FLASH_AT=<gun>[+<gun>...],<right>,<ahead>,<up>,<degrees>[,<seconds>]` | Flashes of guns, by weapon type, in front of the camera and turned that far from pointing away, every second or that many (0: held still). Only drawn: the game goes on as without it |
| `FRONTLINE_EFFECTS_TRACE=1` | A line for each effect as it's first drawn, for each shot's flash (gun, distance, place on the screen from -1 to 1), and for each picture dumped, to find them by |
