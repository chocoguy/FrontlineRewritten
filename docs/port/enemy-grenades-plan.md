# GP13: enemy grenades

Hand-maintained. **Done 2026-12-13 (approved and built the same day; milestones G1–G4, a dud-throw fix, and these docs).** This is the final design as built. The history of each milestone, with what was measured, is in [phase2-status.md](phase2-status.md) under "Enemy grenades".

In Rewritten, every enemy soldier carries grenades and throws them often, World at War style: several can be out at once, more the higher the difficulty. Hand grenades blast 1.5 times wider, the player's included. A stick grenade marker around the crosshair points at any live grenade close enough to hurt. In the original, only the soldiers placed with a grenade throw them (221 of 1,381 enemies), one at a time in Rewritten's AI.

## The user's decisions (2026-12-13)

- **Every enemy armed:** all enemy soldiers carry grenades, not just the original grenadiers.
- **Spam:** World at War style, scaled by difficulty: several enemy grenades out at once, short cooldowns, more frequent throws.
- **Blast radius:** bigger for **all** hand grenades, the player's too (1.5x), with the original damage falloff.
- **Danger indicator:** added, with a **stick grenade glyph** (the user's request).
- **Supply:** unlimited; each soldier may throw again on the script's own timer, shortened by difficulty.
- **Kept as first set:** the user approved the build and asked for these docs without tuning changes.
- As with GP4 and GP12: a live "Enemy grenades" setting, on by default in Rewritten; single player only. Classic and multiplayer keep the original.

## The numbers

| | Easy | Medium | Hard | Unfair |
|---|---|---|---|---|
| Enemy grenades out at once | 1 | 2 | 3 | 4 |
| Cooldown between enemy throws | 6 s | 4 s | 2.5 s | 1.5 s |
| Throw chance (originally 10/25/40% by aggression) | x1.5 | x2 | x2.5 | always |
| Wait before a soldier may throw again (originally 11.7–20 s) | x0.75 | x0.6 | x0.45 | x0.35 |
| Closest target thrown at (originally 10) | 8 | 8 | 8 | 8 |
| Hand grenade blast radius | x1.5 | x1.5 | x1.5 | x1.5 |

- Unfair is Hard with the setup screen's Unfair AI, as for the AI's profiles.
- The stick grenade's radius is 4 in `weapbul_*.dat`, so 6 now. The closest target (8) stays outside it.
- Soldiers' grenade warnings reach 9 from the landing spot (6 originally), and they run at least 7.5 from it (5).
- The values are `kSpam` and `kRadiusScale` in `game/native/enemy_grenades.cpp`.

## Facts the design rests on

**Who throws grenades** is decided by weapons, not script data:
- `CreateGerman` (`objcreate.cpp`) fills weapon slots 0–2 from the placed record (words 0x98, 0x9C, 0xA0). Slot 0 is the gun the soldier holds (`ArmSoldier`).
- `SoldierA_Roamer`'s setup (Logic thread, state 1) calls `SetGrenadeSlot`. It stores the first slot holding weapon type 0x21, 0x22, 0x26 or 0x28 in the soldier's instance word 32 (script data +0x80), or −1.
- The script's start event is queued, not immediate, so a weapon added in `CreateGerman` is there when `SetGrenadeSlot` runs.
- **The grenades:** CRC `0x83674487` is the stick grenade (thrown type 4) and `0xA55DDA2D` the egg grenade (thrown type 3).
- **Slot 3** is where `GiveEnemyGrenadeWeapon` puts a grenade the soldier catches, so it must stay free.
- **The original grenadiers** carry theirs in slot 1 (one in slot 0). Stages 1_2, 2_1, 2_2, 2_3, 3_1 and 6_1 have none.

**When a Roamer throws** (Anim thread, function `t1:0x3C7`, called on event 0xAA and on entering states 228, 340, 497, 599 and similar). All of these must hold:
1. Its global 30 ("ready") is set. It starts at 1.
2. Word 32 is 0 or more (it has a grenade).
3. Either global 31 is set, or the roll passes: `GetRandomInteger(0, 99)` below 10, 25 or 40 by its aggression (word 13), at `t1:0x020C`.
4. `SetupGrenadeShot` finds an arc. It goes through `CAIObject::TestGrenadeShot`, which Rewritten's AI replaces with `NativeAITestGrenadeShot`.
- **After a throw:** global 30 is cleared, and `RegisterTimerEvent(GetRandomInteger(700, 1200), 93)` (the roll at `t1:0x03E4`) sets it again on event 0x5D. So the supply is unlimited, with a wait.
- **The throw itself:** the speed `SetupGrenadeShot` found is saved in script data word 46 (+0xB8). The throw animation passes it to `AIFireAtCurrentTarget`, and the grenade leaves with that "power" (strength = power / 512, `CThrownBullet::Init`).
- **The Roamer's 60 `AIFireAtCurrentTarget` calls:** 47 fire guns with 0 (guns ignore it), 4 throw with word 46, and 7 throw back caught grenades with 128.

**The blast:** `Detonate` (`thrownbullet.cpp`) builds a `CExplosion` from the thrown bullet's `m_radius`. `CExplosion::Visit` scales damage from full at the centre to half at the edge, and pushes within 80% of the radius.

## How it works

### The setting
- **The flag:** `platform/src/settings.cpp` holds `g_enemyGrenades`, on by default, with `FRONTLINE_ENEMY_GRENADES=0|1`. `NativeEnemyGrenades()` is 0 in Classic and when off; the game also keeps it out of multiplayer.
- **The apps:** it's sent live through `FrontlineSetEnemyGrenades` (bridge) and the `enemyGrenades` key (`SettingsKeys.swift`). The Mac Settings window has an Enemies section, and the iOS/tvOS setup screen's Game section has a toggle.
- **When it applies:** throwing, blasts and the marker follow the setting live. Arming follows it as each stage loads (`NativeGrenadesLevelStart` latches it).

### Arming (`game/native/enemy_grenades.cpp`)
- `NativeArmEnemyGrenade` runs in `CreateGerman` after the three placed weapons, for enemies (team 2) only. Queued soldiers come back through `CreateGerman`, so they're armed too.
- If no slot already holds a grenade, it adds one in the first empty slot of 2, 1, then 4–8. In practice that's slot 2, except one soldier on 4_2 (slot 4).
- **Which grenade:** the stick grenade, or the egg grenade on a stage whose weapon table lacks it. It's looked up at the first soldier, because `CWeaponFactory::Init` runs after the level-start hooks.
- **The weapon pool** is 150 + 4 × `NATIVE_MAX_ACTORS` natively (790), so one more weapon per enemy fits. The hook still checks for an empty pool, since `CWeaponFactory::TakeWeapon` doesn't.
- Scripts that never throw (machine-gun posts, snipers, balcony soldiers) carry a grenade but don't use it.

### The spam
- **The gate** (`NativeAITestGrenadeShot`, `game/native/ai/grenades.cpp`):
  - It caps the enemy grenades out: in flight or lying live, plus soldiers who passed the test and are winding up (each holds a place until it throws, or for 2.5 s).
  - It also keeps the cooldown between enemy throws and the closest target.
  - `NativeGrenadeSpam` gives these while the setting is on. Off, the AI keeps its own: one at a time, its profile's cooldown (12/9/7 s, 3 on Unfair), and 10.
- **The scripts' rolls:** `NativeGrenadeScriptRandom`, in `BIFunc_GetRandomInteger`, enemies only.
  - It pulls the throw roll (`t1:0x020C`) toward throwing.
  - It scales the wait before throwing again (`t1:0x03E4`).
  - The sites are `kSites` in `enemy_grenades.cpp`, apart from the AI's script bias, and work whatever its switches.
- **No duds** (`NativeAISkipDudThrow`, in `CAISoldierDoodad::FireAtCurrentTarget`, Rewritten's AI):
  - A gun's fire call (power 0) made while a soldier had its grenade out threw the grenade with no power, leaving it live at the soldier's feet. Arming everyone and throwing often made this common.
  - A fire call that would throw a hand grenade with a power under 16 is skipped. The throw's own call still comes, and throw-backs (128) are untouched.

### Bigger blasts
- **The blast:** `NativeGrenadeRadius` in `Detonate` multiplies the radius of thrown types 3 and 4 by 1.5, whoever threw them. Other thrown bullets are unchanged.
- **Soldiers keep up:** `NativeGrenadeRadiusScale()` also scales the AI's warning radius (`kWarnRadius`, 6) and the run-away distance near a grenade (`NativeAIFindRunAwayPoint` in `ai/cover.cpp`; the script asks 5).

### The danger indicator (`game/native/grenade_indicator.cpp`)
- **Tracking:** `NativeTrackGrenade`, in `CThrownBullet::CheckEnemies` (each frame of a thrown bullet's update, whether or not the AI is on), notes live hand grenades. The indicator draws the ones updated since its last call, so a grenade that went off drops out by itself.
- **When it draws:** `NativeGrenadeIndicator` is called from `UserInterface::Draw` after the damage vignette, so only while the HUD shows. A marker appears for a grenade within its scaled blast radius plus 1 of the player.
- **The glyph:** a stick grenade lying diagonally, cap at the bottom left and head at the top right. It has a can-shaped head with a darker ring near its top, a metal collar, a wooden handle and an end cap.
  - It's light-coloured with a 3-pixel dark outline, so it reads on any scene and takes the vertex color's red.
  - It's 64×64, made once in memory from distance fields (antialiased), with `NativeMakeShapeFile`.
- **The arrow:** a chevron (a triangle with a smaller one cut from its base), 32×32, made the same way.
- **Placement:**
  - The glyph sits on a ring of radius 74 (of the 2D's 448) around the crosshair, in the grenade's direction measured clockwise from where the player looks: ahead is at the top, behind at the bottom. The direction uses the camera's forward and right vectors, flattened.
  - The glyph is 44 high and stays upright. The arrow, 22 high, sits 37 further out, turned to point the same way.
  - Both are square on screen: 2D units are 0.933 as wide as tall, so widths are divided by that. They stay centred in widescreen.
- **Animation:**
  - It fades in over 0.15 s.
  - It pulses in brightness and size (up to 4% larger on a fresh grenade, 14% near the end) from about 1.3 to 4 times a second as the fuse runs down (`field_0x90` of the properties' lifetime).
  - It turns from white to red over the fuse.
- **Drawing:** `DrawPoly` quads at render priority 0x6E, over the vignette (0x6D) and under the HUD (0x6F). Each marker has its own vertex arrays, since the render list keeps the pointer until the frame is drawn. At most 8 markers.
- Any thrower's grenades are marked, the player's included.

### Hooks in the shared source
All are wholly inside `#ifdef FRONTLINE_NATIVE`. Declared in `FrontlineDecompiled/include/native/enemy_grenades.h` unless noted:
- **`objcreate.cpp`:** `NativeArmEnemyGrenade` in `CreateGerman`.
- **`mainloop.cpp`:** `NativeGrenadesLevelStart` in `Gameloop_Init`, beside the health hook.
- **`bsbifunc.cpp`:** `NativeGrenadeScriptRandom` in `BIFunc_GetRandomInteger`.
- **`thrownbullet.cpp`:** `NativeGrenadeRadius` in `Detonate`, and `NativeTrackGrenade` in `CheckEnemies`.
- **`UserInterface.cpp`:** `NativeGrenadeIndicator` in `Draw`, after `NativeDamageVignette`.
- **`AISoldierDoodad.cpp`:** `NativeAISkipDudThrow` in `FireAtCurrentTarget` (`native/ai.h`).
- **`hooks.h`:** `NativeEnemyGrenades()`.
- The AI's own files changed too: `game/native/ai/grenades.cpp` (the gate, the warning radius, the dud check) and `ai/cover.cpp` (the run-away distance).

## Development tools

- **`tools/grenade_survey.py`:** per stage, the enemies that already have a grenade and the slot Rewritten arms for the rest, from its `.bpd`.
- **`tools/bsdis.py <level.viv> --check-sites game/native/enemy_grenades.cpp`:** checks the two script sites. They match in all 27 level folders.
- **Switches:**
  - `FRONTLINE_ENEMY_GRENADES=0|1`: the setting.
  - `FRONTLINE_GRENADE_TRACE=1`: `[grenades]` lines for the stage's latch and values, each enemy armed, each script roll changed, each blast's radius, each grenade tracked, each marker's first showing, and how close each grenade came.
  - `FRONTLINE_GRENADE_TUNE=cap=3,cooldown=2.5,throw=0.4,rearm=0.45,range=8,radius=1.5`: this stage's values, by name.
  - `FRONTLINE_GRENADE_KIND=egg`: arms with the egg grenade instead.
  - `FRONTLINE_GRENADE_INDICATOR_TEST=1`: four still markers (ahead, right, behind, left, at fuse 100/70/40/10%).
  - `FRONTLINE_GRENADE_DROP=<s>[:<degrees>]`: drops a live stick grenade 6.5 from the player (inside the marker's reach, outside the blast), `s` seconds in, `degrees` clockwise from the view (45 if left out).
  - `FRONTLINE_AI_TRACE=1` adds the AI's side: each throw test (passed, held by the gate, too close, no clear arc), each throw with its speed, aim and velocity, the warnings, the run-aways, and each dud call skipped.

## Checking a change

- **GameCube:** `ninja` in `FrontlineDecompiled`, then `tools/regress.py` (0 dropped) after any shared-source change.
- **Native:** `ninja -C build/ninja`. After adding or removing a file, regenerate the tvOS project (`cmake build/tvos-sim`).
- **A fight:** headless `FRONTLINE_WARP=1_1:hard FRONTLINE_MODE=rewritten FRONTLINE_GRENADE_TRACE=1 FRONTLINE_AI_TRACE=1 FRONTLINE_INPUT="20:SUP+30,60:SUP+30"`. 1_1 reaches a fight quickly: 2_3 opens in disguise, 3_1 with an intro, and 2_1, 3_2 and 4_1 didn't reach one by walking.
- **The cap and duds:** add `FRONTLINE_GRENADE_TUNE=cooldown=0.2,throw=0,rearm=0.1`.
  - With `cap=3`, throws should leave with 1 to 3 out and never more; with `cap=1`, never more than 1.
  - No grenade should leave with zero velocity.
- **Markers:** enemies throw where they last saw the player, so a walking headless player rarely gets one. Use `FRONTLINE_GRENADE_DROP` with window dumps: `FRONTLINE_HFR_RATE=60 FRONTLINE_WIDESCREEN=16:9 FRONTLINE_RESOLUTION=1080 FRONTLINE_DISPLAY_DUMP=<folder>`.
  - `FRONTLINE_WIDESCREEN` takes a ratio such as `16:9`.
  - The frame dumps (`frameNNN.ppm`) are always 640:448; the window dumps (`displayNNN.ppm`) show the real picture.
  - Dump numbers drift from the game clock, so pick frames by eye.
- **In zsh**, write a stage with braces in loops (`"${st}:hard"`): `$st:h` is a path modifier.
- **The user tests everything in the app and on devices.** Headless only proves the numbers and the pictures.

## Possible follow-ups

- **Not yet seen in play:**
  - several soldiers throwing together in a big fight;
  - a marker for an enemy grenade landing near the player;
  - the player's own and the egg grenade's wider blasts (the same code as the stick grenade's, which was measured).
- With `FRONTLINE_AI=off` (a test switch), the original's gate has no cap; only arming, the script sites, the radius and the marker apply.
- Hip-fire spread, carried over from GP4 and GP12, is still not done.
