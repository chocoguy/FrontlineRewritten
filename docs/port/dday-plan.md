# D-Day: a fuller beach, and what's historically wrong (GP2, GP21)

Plan approved 2026-12-26. The user commits after each step, and plays D1 to D4 before the next.

| Step | What | State |
|---|---|---|
| D0 | The easy fixes from `Inaccuracies.MD`, both stages | done 2026-12-26 |
| D1 | Men who cross the sand: about 70 alive, half of them reaching the shingle | done 2026-12-26 |
| D2 | Real gunners in the bunkers from the landing on | done 2026-12-26 |
| D3 | Landing craft that keep arriving, and the wrecks | done 2026-12-26 |
| D4 | Bodies, gear and scorched sand that build up | done 2026-12-26 (before D3, as the user asked). Its smoking wrecks came with D3 |
| D5 | Balance, speed, all checks, docs | done 2026-12-26 |

## The user's decisions

- About half the men survive to the shingle.
- A dead bunker gunner is replaced after about 10 s.
- No medics on the beach. A Ranger helps the wounded man instead: same scene, same voices.
- No planes over the beach. The bunker stage (`6_2`) keeps its plane scene.
- The naval bombardment stays during the ride, and is over before the landing.
- Ranger patches stay on the left sleeve.

## D0: the easy fixes (2026-12-26)

All data but two small changes. `content/levels/6_1.json` and `6_2.json` say why beside each edit.

- **Only Rangers:** seven men on the beach and two in the trench wore 29th or 1st Division helmets. Each has a composed type in `soldier-types.json` that changes only his helmet, so he keeps his face.
- **No medics:** three were (the boat, a runner, the man at the wounded soldier). They're Rangers now, by the same types, and the syringe is gone.
- **No planes:** the nine plane objects, the Stuka's strafing and the flak. Two guns that fired at the C-47s stay quiet, because only those woke them.
- **The bombardment needed nothing.** The fleet's script isn't a loop: it fires 19 salvos in the first part of the ride and ends, long before the landing.
- **Machine gunners carry pistols:** the beach's six and the bunker's three. `6_1` has no pistol animations, but a gunner never leaves his gun: seen firing position and death, both right.
- **Fewer MP40s:** ten of the bunker's men have a Kar98k (and the stick grenade their rank gives). 14 of 51 carry an MP40, from 26: nine NCOs and five men in the disc's own scenes.
- **Helmets:** `"helmets"` in `ranks.json` lists stages where every look handed out has one. NCOs and officers keep theirs and show their rank on their shoulders. Four men in caps are left, from 13: the ones at desks, and one in a scene. The beach's trench no longer borrows an SS overcoat for its NCO.
- **Stripes:** eight Rangers on the beach and one in the trench, by hand (`"insignia"`). BM35, the third Ranger body, has its own places for them.
- **The Thompson** is no longer cocked after an empty magazine: the bolt is still back.

**Checked:** the tools' own checks and comparisons with the game's choices (no differences); pictures of the ride, the medic scene, the trench and a gunner; the captain found and his checkpoint; the ten native tests; all 19 stages with `--draw-check`; `--rewind` on both.

**Not checked:** either stage played through.

## D1: men who cross (2026-12-26)

**The director** (`game/world/Beach.cpp`) runs the men from the boats, by the numbers and places in `content/levels/beach.json`. They're the disc's own men and scripts: it only says where they walk, which of their script's states they're in, and when they're hit.

- **A steady stream:** a boat's spawner is told its man is gone (event 0x73) once he's 3.5 m away, so it sends the next, up to 70 alive. That made the clones in the plan unnecessary. `6_1.json` allows 125 soldiers (110 until D5: with the boats up to 100 are the director's), so everyone else still has room.
- **From cover to cover:** each man picks something 8 to 20 m ahead to get behind (70 places at the hedgehogs, logs, crates and craters), or just drops on the sand. Every second or two, 3 to 6 who are near each other get up and run together. They walk straight there with the engine's own walk (`AIMOVE_ARBITRARY`), round what's in the way. The plan had 20 new spline paths: this looks less like a file, and needs none.
- **Two postures:** on one knee aiming inland (state 49), and huddled with his head down (21). The script gets a man up from both by itself, so the rolls that decide it are answered while he's meant to stay down. States 58, 72 and 82 (what the pinned men use) sink a foot into flat sand.
- **Few shout:** a man who huddles shouts, and the disc has one line for it (sound 40). All of them did, 79 times in 85 s against the disc's 1. Now one of them does every 30 to 60 s (`shoutEvery`), whoever it is.
- **Who falls:** the death volumes spare these men, and only these. The director draws who falls, and where, so half make it; shells take about one in eight of the rest, and it counts them in.
- **At the shingle** they stay, at 37 places along its foot. Past 25, the one there longest leaves while nobody looks. The way up through the wire stays free. When the player goes inland, all of them go, one by one, out of sight.
- **Off with** `FRONTLINE_BEACH=off`. `FRONTLINE_BEACH_TRACE=1` says each second who is where.

**Measured** (`tools/beach_survey.py`, a minute; four landings; `--disc` for the disc's):

| | Disc | Now |
|---|---|---|
| From the boats, alive a minute after the landing | 8 to 10 | 70 |
| On the sand then | 0 | 49 to 57 |
| Reached the shingle | none of 162 | 50% of 311 |
| Hits on the player in 60 s, three places added up | 14 | 12 |
| CPU a frame, the crowd in view | 1.2 ms | 1.7 ms |

**Also checked:** the captain, his checkpoint, "Fire on bunkers" and each pinned man, played side by side with the disc's beach; quick save, going back and dying with the crowd ashore (0 bytes differ, the same men in the same places); drawing changes nothing; the native tests; all 19 stages.

**Not checked:** the stage played through. The bangalore can't be reached headless.

**Known:** if the player stands still for minutes and looks at the shingle, it fills up (85 men) and fewer come, as nobody leaves while he's seen.

## D2: real gunners (2026-12-26)

The same director runs them (`"gunners"` in `beach.json`: each one's spawner and his stretch of the beach).

- **There from the landing on:** the six come up one after another, 1.5 s apart. They're woken one at a time, as their spawners share group 8 with the bangalore's blast. The mannequins (290) are gone.
- **They fire at men:** message 0x254 makes a gunner fire at the message's *target* (not its data). Each keeps firing at someone in or near his stretch. When a man is due to fall, the gunner there swings onto him and starts a burst, and he falls as the third round gets to him. Half of those running within 5 m of him get down.
- **Nobody else's bullets kill a man** before it's his turn, so the share who make it stays the director's.
- **Only the player can kill a gunner.** The men on the beach fire at the bunkers too, and had them all dead in seconds. While one is dead, nobody falls in his stretch, and the emitters at his window are silent.
- **His relief** is there 10 to 11 s after he falls (7 s from the spawner's p19, at 0x3A of the record, the rest from his death; the disc's outer four took over 40 s).
- **They leave the player alone** on the beach: no aiming at men within 9 m of the player. The disc's emitters still do that, from its own triggers. Past the shingle the director lets go, and the disc's triggers have the gunners fire at the player, as they did.
- **Rate:** a gunner fires bursts of about 13 at 650 to 900 rpm. The emitters fired 5 to 9 rounds a second; now it's twice that, with twice the rounds in a burst, and every other hit on the player counts.

**Measured:** 52% of 291 made it, 69 to 71 alive after a minute; 25 hits on the player running up the beach in the open in three lanes, and 25 on the disc's beach; 1.9 ms CPU a frame. An M1 from the high sand kills one.

**Not checked:** the bangalore's scene, which still sends the gunners' spawners their message: they've had it by then and ignore it.

## D3: landing craft that keep arriving (2026-12-26)

`game/world/Boats.cpp`, by the numbers in `"boats"` in `beach.json`. Built after D4.

- **They come out of the fog** 185 m off, full of men (`dday_higginsboat1`), at 6 m/s with spray at the bow, and slow down over the last 30 m. There are seven landing places between the disc's four empty boats, and up to six boats on the move at once. The boat with men in it is swapped for the player's own empty one, and its separate ramp, as it falls open.
- **The men run out of the hull** and down the ramp, 20 from each. They're the disc's spawners' men, as before. The director asks a spawner that has nobody out for one (event 0x4D, its own timer's) and moves its record to the boat's deck for that moment. `CAnimObject::DetectGround`, which keeps every soldier on the ground, gets the height of the deck or ramp under these men (`beach::OnDeck`).
- **The first 70 are ashore by themselves** as the player comes up, as before, in front of the four empty boats. All others come in a boat.
- **Then it backs off** into the fog. Boats set out as men are needed, about one every 20 s once the beach is full, and stop when the player passes the shingle.
- **One in four is hit** 3 to 24 m short of its place, never one of the first two, and at most three, 35 s apart or more. It lists, and burns and smokes for the rest of the stage (`uboat_burning_fire_1_3`, `Vehicle_Smoke` and `smoke_black`: every stage has all the disc's effects). Its place stays closed. The blast hurts nobody.
- **The player** can't walk through one, and it stops bullets (collision 19, which soldiers pass). One that would run into him waits 20 m off until he's out of the way. Three things pushed him into the sea floor for good until they were put right: the hull's box ends above the ground (now it goes down 5 m), it leaned as the boat rocked (now it stays level), and the men on the deck stood on his head (now nothing touches a man until he's off the ramp and 1.1 m from the player). `NativeMoveProp` also never moved a prop's collision box; only the editor's crates had used it.
- **The disc's invisible wall** crosses the shore at both ends (0, -137 to 17, -145; 79, -145 to 115, -128). Men who get out behind it can't get in: the survey's "stuck" shows it.
- **To look at it:** `FRONTLINE_BOAT_LOOK=9,70,30` draws from beside the last boat to land (meters, degrees round from its bow, and up), and `14,40,14,wreck` from beside a burning one.

**Measured:** 53% of 300 made it, 78 to 85 alive a minute after the landing, 61 to 85 over the next three minutes; nearly five minutes in, with three wrecks and nearly 100 bodies in view at 1440p, 220 to 240 fps and 2.5 ms of the game's CPU a frame. Hits on the player running up the beach, four times in three lanes: 66, and 85 on the disc's.

**Also checked:** walking into a hull from three sides, and on after it had left; quick save in the middle of an unloading, loading it twice and dying (0 bytes differ); the captain, his checkpoint and "Fire on bunkers"; all 19 stages with `--draw-check`; `--rewind` on both D-Day stages; the native tests; the debug build.

**Not checked:** the stage played through. The boats have no engine sound.

## D4: a beach that remembers (2026-12-26)

Built before D3, whose boats its wrecks are.

- **Guns and helmets** (`game/world/Gear.cpp`): on the disc an American's gun vanished as his body settled. Now it leaves his hands as he falls and lies beside him, and a third of the time his helmet does too (`"helmets"` in `beach.json`): on its rim, on its side or on its back. It's only for the eye: nobody can pick it up. It uses none of the game's pools, and the oldest of 384 makes room.
- **Marks where shells burst** (`game/render/ScorchMarks.cpp`): any blast on the dry sand leaves one (`"scorch"`, how far it reaches). It's drawn as the blob shadows are, by darkening the level's own triangles again, so it follows the ground and changes nothing but the picture. The shader draws the burnt middle and the streaks; there's no picture file. It works with the shadows set to off, too.
- **The disc's shells land on 16 fixed places,** nine of them on dry sand, one every two seconds or so. So a mark goes up to half its reach off the middle, and at most three overlap in one place: the patch grows, but doesn't turn black. 64 marks at most.
- **Bodies apart:** a man whose turn it is within 1.7 m of a body falls a little farther on, and nobody gets down on one. They stayed already (`game/world/Corpses.cpp`).
- **To look at it:** `FRONTLINE_GEAR_LOOK=2.6,35` draws from beside what was dropped, the newest first (`1.1,25,helmets` for those alone).

**Measured:** 53% of 307 made it, 70 alive after a minute. Nearly five minutes after the landing, with 119 fallen and all of the beach in view at 1440p: 240 fps, 3 ms of the game's CPU a frame (1.9 in D2, with few bodies) and 2.2 ms of the GPU's. Hits on the player running up the beach in three lanes, three times: 52, and 67 on the disc's.

**Also checked:** quick save, load and dying with the crowd, bodies and marks there (0 bytes differ); the captain, his checkpoint and "Fire on bunkers"; all 19 stages with `--draw-check`; `--rewind` on both D-Day stages; the native tests.

**Not checked:** the stage played through.

## D5: balance and speed (2026-12-26)

The user has played it to the trench and found it good, but for lag at the machine gun there.

- **The lag was the gun's own smoke,** and as bad with the disc's beach. `MuzzlePuff_MG` puts out six puffs a shot that grow to 2 m, less than a meter from the eye: 53 screens painted a frame, and 27 ms of the GPU's time at 1440p with ray tracing. Now a shot has the first of them, as thick as the six were by then (`"share"` for a puff, `ThinPuff` in `particles.mm`), and puffs within 1.6 m leave out their finest noise. About 7 ms, and the haze looks the same. Every mounted machine gun has it.
- **Speed with ray tracing, ambient occlusion and flash lights on at 1440p** (the earlier steps were measured without): 5 to 7 ms of the GPU's time and 4 to 5 ms of the game's a frame in the busiest views, with the wrecks, the bodies and the crowd. The worst single frame of a landing was 19 ms.
- **Balance:** 53% made it over all the surveys, and 55% in longer ones, so `survive` is 0.47: 52% of 755 over eight landings. 59 to 85 alive at any time from a minute after the landing on. 17 hits on the player running up the beach, 15 on the disc's.

**Checked at the end:** all 19 stages with `--draw-check`; `--rewind` and the survey on D-Day's again after the last edits; the native tests; the debug build; the tools' own checks. The effects survey flags the tank hit (it hides 26% more than the disc's, the limit is 20%), and did before this too.

## How the beach works on the disc

- **Who dies** is up to 91 volumes (`DDayDeathTrigger`). A man who walks into one is killed by a roll: 30, 50 or 100%, by the message it's sent (353, 354, 356). The 100% ones lie in two bands: the water's edge (y -110 to -120), switched off when the player finds the captain (message 5), and the foot of the shingle (y -61 to -68), always on. Message 590 only makes him dive.
- **Who comes:** 17 `StartByIdObjectEndlessParade` spawners, one living man each, held back when 15 soldiers are alive (`CanICreateChild`). They stop when the player leaves the captain (group 9) and passes the shingle (the rest).
- **Where they walk:** paths 1–10, from the boats (y -138) to the shingle (y -60). The path is the record's property 42.
- **The bunkers** fire from 19 `ProjectileGenerator`s. The six real gunners (306–313) come with the bangalore's blast: both listen to group 8.
- **A script's message handler** has its message's data, sender, target and trigger as its first four words (`LW 0` to `LW 3`).
