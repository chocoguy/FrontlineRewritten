# GP12: regenerating health

Hand-maintained. **Done 2026-12-13 (approved and built the same day; milestones H0–H5).** This is the final design as built. The history of each milestone, with what was measured, is in [phase2-status.md](phase2-status.md) under "Regenerating health".

**Not in 1999 mode,** which has the disc's health and packs ([0024](../architecture/0024-1999-mode.md)).

In Rewritten, health comes back on its own: after a few seconds without damage it climbs back to full. There are no health pickups, and a red vignette at the screen's edges shows how hurt the player is. In the original, health only goes up through pickups.

## The user's decisions (2026-12-13)

- **Full refill:** after a delay without damage, health climbs all the way back to the maximum (World at War style), not to a segment or a cap.
- **No health pickups:** neither the packs placed in the levels nor the health that enemies and crates drop. Weapon and ammo pickups are unchanged.
- **Feedback:** the compass health meter stays (it visibly refills), plus a red edge vignette that deepens as health drops. The low-health pulse and heartbeat rumble are kept.
- **Difficulty:** enemy damage is unchanged ("Enemies become more dangerous" was cut from the ROADMAP line). The regen's delay and rate are set per difficulty.
- **Kept as first set:** after playing, the user kept the starting delays, rates and vignette.
- As with GP4: a live "Regenerating health" setting, on by default in Rewritten; single player only. Classic and multiplayer keep the original.

## The numbers

| Difficulty | Delay without damage (s) | Refill (health/s) | 0 → 100 takes |
|---|---|---|---|
| Easy | 3.5 | 50 | 2 s |
| Medium | 5.0 | 35 | 2.9 s |
| Hard | 6.5 | 25 | 4 s |
| Unfair (Hard with Unfair AI, since 2026-12-24) | 10.0 | 12.5 | 8 s |

Every single-player stage's maximum health is 100. Any hit restarts the delay, so under steady fire the refill never begins.

## Facts the design rests on

**Health:**
- It is the player's script data word 0 (`*(int*)m_pScriptObject->m_gameObject->GetScriptData()`). The maximum is the player trigger's `field_0x70`.
- `CreatePlayer` sets it. On Medium and Hard it used to carry over what the previous stage ended with (`GetPlayersFinishedLevelHealth`).

**Damage is taken off by the level's `Player` script, not C++:**
- Events 0x2B (bullets and thrown objects, from `CPlayerObject::HandleBulletCollision`) and 0xE8 (falls) call the script function at `t0:0x33`: `health -= damage`, dead below 1.
- Explosions and melee reach the same function.
- So a hit is best seen as the health having dropped since the last frame, whatever caused it.

**Placed packs:**
- **The classes:** `Health10`, `Health25 : Health10`, `Health50` and `Health10Bread : Health10`. On touch (event 0x71) each adds its amount with `SetObjInfo(2)`, sends its parent 0x73, and destroys itself.
- **How many:** 320 over the 19 single-player stages, 4 to 30 each.
- **Who makes them:**
  - Each pack is a powerup record. Its own script is `StartPowerup` (or one of its variants `StartPowerUpOnInit`, `StartPowerUpSeperatePU`, `StartPowerUpBroken`), and its child script (record word 0x4C) is the Health class.
  - The parent makes the pack with `CreateChild(-1)` in state 2. On 0x73 (taken) it moves to state 3, which does nothing.
  - `CreateChild` reads its result's script word, so `CreateObject` can't simply return NULL.

**Drops:**
- 168 soldiers (dump ID at word 0x90) and 7 crates on 3_1 (word 0x74) drop health.
- **The IDs:** they use the four health pack IDs `CPlayerObject::OnCollision` heals for: `0x598E4105` and `0x72441AA1` (10), `0x10EFEBA2` (25), `0xF7BADDB9` (50).
- All of them go through `CreateDumpObject`: the script's drop, Rewritten's early drop (`game/ai/enhanced/Drops.cpp`) and crates. Its callers cope with NULL.

**The HUD:**
- `UserInterface::Update` shows the meter for 4.5 s after any change.
- `DrawCompass` pulses it below 25 health and stops once health is back up, so a refill needs no change there.
- Player `dt` counts frames (`0.016683351 × dt` seconds), and doesn't run while paused.

## How it works

### The setting
- **The flag:** `platform/src/settings.cpp` holds `g_regenHealth`, on by default, with `FRONTLINE_REGEN_HEALTH=0|1`. `NativeRegenHealth()` is 0 in Classic and when off; the game also keeps it out of multiplayer.
- **The apps:** it's sent live through `FrontlineSetRegenHealth` (bridge) and the `regenHealth` key (`SettingsKeys.swift`). The Mac Settings window has a Health section, and the iOS/tvOS setup screen's Game section has a toggle.
- **When it applies:** regen and the vignette follow the setting live. The pickups follow it as each stage loads: `NativeHealthLevelStart` latches `g_nativeNoHealthPickups`.

### The regen (`game/player/RegenHealth.cpp`)
- `NativeHealthUpdate`, at the top of `CPlayerObject::BeginUpdate`, compares the health word with last frame's. A drop is a hit: it restarts the delay and lights the vignette's flash.
- Once the delay has passed, health rises at the rate. Fractions of a point carry from frame to frame, and it never goes past the maximum.
- Health raised by anything else (a restart, a script) is taken as the new value.
- **No regen while:** the player is dead (`m_dead`, or health below 1), the game is paused, it's multiplayer, or the setting is off.
- A new player object (a stage start) resets the state. An in-place restart after a death reuses it, and simply shows as health rising to 100.
- **Stage start:** with regen on, `NativeStartHealth` in `CreatePlayer` starts every stage at full health.

### No pickups
- **Placed packs:** `NativeSkipHealthChild` runs at the top of `BIFunc_CreateChild`.
  - It acts only for a powerup (type 4) whose child script is one of the four Health classes, on a stage latched without pickups.
  - It makes nothing and returns 0, and sends the parent event 0x73, so the parent goes idle as after a pickup.
  - Ammo and weapon powerups share those parents with other child scripts, so they're unaffected.
- **Drops:** `NativeSkipDumpObject` at the top of `CreateDumpObject` refuses the four health pack IDs.
- `AddHealth`, `SetObjInfo(2)` and `EnableDumpCollisionsByType(0)` are untouched; with no packs, they're simply unused.

### The damage vignette
- **When it draws:** `NativeDamageVignette` is called from `UserInterface::Draw`'s single-player branch, which runs only while the HUD shows. So nothing appears in letterboxed cutscenes, or with the weapon hidden.
- **The texture:** made once per level in memory, 128×128 (`NativeMakeShapeFile`, `game/render/MakeShapeFile.h`, shared with `hint_icons.cpp`).
  - Its color is dark red (110, 4, 4).
  - Its alpha is smoothstep(0.62, 1.38) of the distance from the middle (1 at the edges' middles), so the middle stays clear and the corners are solid.
- **Drawing:** a `CSprite` at render priority 0x6D, drawn as one quad over the whole screen, widescreen margins included. It sits over the world, the gun and the scope overlays (0xA), under the pause menu (0x6E) and the HUD (0x6F).
- **Strength** (the vertex alpha):
  - The base is 0.8 × smoothstep(0.2, 1.0, the share of health missing): about 0.12 at 60 health, 0.64 at 25 and 0.79 at 5.
  - Below 25 it pulses ±12% at 1 Hz, with the meter.
  - Each hit adds 0.35 × f², with f falling from 1 to 0 over 0.4 s.
- **Not shown** in Classic, with the setting off, or in multiplayer.
- `CSprite::DrawPolyNoTex` can't be used for this: its bin's `Link` is empty, so it draws nothing.

### Hiding the compass (added after GP12, 2026-12-13)
- **Gone since 2026-12-24** ([menu-plan.md](menu-plan.md), UI3): single player has no compass, and the hit markers below always show. What follows is how it was.
- **What it does:** a separate Rewritten setting, "Compass and health meter" (on by default), at the user's request. Off hides the compass with the health meter and the hit-direction markers around it. The hit markers sit on the compass, so they go with it, and the screen-space hit markers below replace them.
- **What's left:** the red vignette is the only health display. The low-health heartbeat rumble (`UserInterface::Update`) still runs.
- **Wiring:** `g_showCompass` and `NativeShowCompass()` in `platform/src/settings.cpp`, always 1 in Classic. `FRONTLINE_COMPASS=0|1` overrides it.
  - It goes through `FrontlineSetShowCompass` and the `showCompass` key, sent live.
  - Toggles: in the Mac Settings window's Health section, and in the iOS/tvOS setup screen's Game section.
- **The hook:** in `UserInterface::Draw`'s single-player branch, `DrawCompass` and `DrawHitStatus` run only when `NativeShowCompass()` is on. The original calls stay in the `#else`, for the GameCube build.

### Hit markers (added 2026-12-13, the user's request)
- **What it does:** with the compass hidden, its four-way hit markers go too, so screen-space ones take their place. Each hit leaves a red arc on a ring around the crosshair (132 of the 448-high 2D units out, outside the grenade markers' ring), pointing where the hit came from. The angle is clockwise from where the player looks, ahead at the top.
- **Tracking the source:** it's kept as a point in the world, so the arc swings round as the player turns.
- **Timing:** an arc holds for 0.6 s, then fades over 1.4 s. A hit within 0.35 rad (20°) of an arc's direction refreshes that arc, and there are at most 8.
- **Where hits come from:** a hook next to each of the original's `AddHitDirection` calls.
  - Bullets and thrown objects (`HandleBulletCollision`): from the shooter's position, else 20 units back along the bullet's path. D-Day's beach guns have no shooter, so they take the path.
  - Blasts (`CExplosion::Visit`): from the blast's centre.
  - Blows (`CImpact::DamageClosestObject`): from the striker, else the blow's centre.
  - The scripts' `PlayerAddHitDirection`: from that side.
  - Falls mark every side in the original, so they get no arc; the vignette's flash shows them.
- **Drawing:** `NativeHitMarkers` is called from `UserInterface::Draw`, before the grenade indicator. The arc is a 128×32 texture made in memory (a tapered ring segment matching the ring's curve, red with a dark edge), drawn as rotated quads at priority 0x6E, like the grenade markers.
- **When it's on:** Rewritten, single player, compass hidden (`game/ui/HitMarkers.cpp`, `include/native/hit_markers.h`). With the compass shown, the original's markers draw as before.

### Hooks in the shared source
All are wholly inside `#ifdef FRONTLINE_NATIVE`, declared in `game/player/RegenHealth.h`:
- **`player.cpp`:** `NativeHealthUpdate` at the top of `BeginUpdate`.
- **`objcreate.cpp`:** `NativeStartHealth` in `CreatePlayer`, and `NativeSkipDumpObject` at the top of `CreateDumpObject`.
- **`bsbifunc.cpp`:** `NativeSkipHealthChild` at the top of `BIFunc_CreateChild`.
- **`mainloop.cpp`:** `NativeHealthLevelStart` in `Gameloop_Init`, beside the corpses' hook.
- **`UserInterface.cpp`:** `NativeDamageVignette` in `Draw`, before the single-player HUD; the `NativeShowCompass()` check around `DrawCompass` and `DrawHitStatus`.
- **`hooks.h`:** `NativeRegenHealth()`, `NativeShowCompass()`.
- **Hit markers** (`include/native/hit_markers.h`):
  - `NativeHitFromTravel` in `CPlayerObject::HandleBulletCollision`.
  - `NativeHitFromPoint` in `CExplosion::Visit` and `CImpact::DamageClosestObject`.
  - `NativeHitFromSide` in `BIFunc_PlayerAddHitDirection`.
  - `NativeHitMarkers` in `UserInterface::Draw`.

## Development tools

- **`tools/health_survey.py`:** each stage's placed packs (by class and parent) and health drops (soldiers and crates), from its `.bpd`.
- **Switches:**
  - `FRONTLINE_REGEN_HEALTH=0|1`: the setting.
  - `FRONTLINE_COMPASS=0|1`: the compass setting (Rewritten only).
  - `FRONTLINE_HIT_TRACE=1`: `[hits]` lines for each hit marker's source and angle.
  - `FRONTLINE_HIT_TEST=<s>:<degrees>,...`: a hit `s` seconds in, from `degrees` clockwise of the view (with the compass hidden).
  - `FRONTLINE_REGEN_TRACE=1`: `[regen]` lines for the stage's latch, the player, each hit, each refill, health rising for other reasons, and each pack or drop skipped or made.
  - `FRONTLINE_REGEN_DELAY=<s>`, `FRONTLINE_REGEN_RATE=<health/s>`: every difficulty's delay or rate. A very long delay holds health still, for pictures.
  - `FRONTLINE_REGEN_HURT=<s>:<amount>,...`: takes health off at set times after the player appears (never below 1), as a hit would.
  - `FRONTLINE_REGEN_DROP=<s>`: drops a 10-health pack 1 m ahead of the player, as an enemy would.

## Checking a change

- **Native:** `ninja -C build/ninja`.
- **Regen timing:** headless `FRONTLINE_WARP=1_1:hard FRONTLINE_MODE=rewritten FRONTLINE_REGEN_TRACE=1 FRONTLINE_REGEN_HURT=20:60,23:20`. The refill should start the difficulty's delay after the last hit and take 80 ÷ rate.
- **Real fire:** a warped player standing still is rarely shot. On `6_1:hard`, walk up the beach with `FRONTLINE_INPUT="75:SUP+70"`; on `5_4:hard`, standing still gets the player killed.
- **Pickups:** compare the trace's skips with `tools/health_survey.py`.
  - Packs made at stage start (`StartPowerUpOnInit`) all show at once. `StartPowerup`'s appear as the player gets near.
  - Each in-place restart remakes them, so expect (restarts + 1) × the count.
  - Classic should make the same number.
- **The vignette:** frame dumps (the headless dump folder) with health held at 100, 60, 25 and 5: `FRONTLINE_REGEN_DELAY=1000 FRONTLINE_REGEN_HURT=20:40,27:35,34:20`, at 16:9 and 4:3. Frame numbers drift from the game clock, so pick frames by eye.
- **The user tests everything in the app and on devices.** Headless only proves the numbers and the pictures.

## Possible follow-ups

- Hip-fire spread, carried over from GP4, could be revisited with GP13.
- Untested headless, though the user found it plays as expected: a real enemy or crate drop being refused (it goes through the same code as `FRONTLINE_REGEN_DROP`), and the full-health start after finishing a stage on Medium or Hard.
