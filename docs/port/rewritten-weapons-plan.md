# GPM1–7: Rewritten weapons

Hand-maintained. **Done 2026-12-14** (approved and built the same day; milestones W0–W5, then these docs). You retuned two rates after W2 and approved the partial-reload cuts without changes. This is the final design as built. The history of each milestone, with what was measured, is in [phase2-status.md](phase2-status.md) under "Rewritten weapons".

With the "Rewritten weapons" switch on, the guns move closer to the real ones.
- **Magazines:** the Thompson holds 30, the silenced pistol 10 and the shotgun 5.
- **A round in the chamber:** a closed-bolt gun reloaded with rounds left holds one more.
- **Fire rates:** the MP40 fires slower. The MG42s fire faster, while the Browning and the tanks' machine guns fire slower.
- **Names:** the silenced pistol is the High Standard HDM, and the shotgun the Winchester 1897.
- **The shotgun:** its hammer no longer bobs as you walk, and it hits at range.
- **Partial reloads:** reloading with rounds left skips the bolt or slide step.
- **Slam fire (GPM7, 2026-12-21):** a setting, off by default. Held, the Winchester fires each time its pump closes, about twice as fast. On the Mac, O turns it on and off in play.

The switch also covers Rewritten's older gun changes: the faster guns, the semi-automatics that fire once a trigger pull, and the M1 Garand reloading any time. Off gives the original guns.

## Your decisions (2026-12-14)

- **One switch** for all of it, the older gun changes included. Full Auto Springfield and the scoped rifles' crosshair keep working whatever it says.
- **N+1 on closed-bolt guns only:** the Colt, P38, High Standard, Springfield, Gewehr 43, StG 44 and Winchester. The Thompson, MP40 and BAR fire from an open bolt, and the Garand's en-bloc clip can't be topped off.
- **Partial reloads** keep the gun's own reload animation and cut its bolt step. You reviewed every gun's cut from frame strips and kept them.
- **Rates, as retuned after W2:**
  - the MP40 **100 rpm slower** than the original;
  - the MG42s **200 rpm faster** than their originals;
  - the Browning about 600 rpm;
  - the tank machine guns about 900 rpm.
- **Not asked, as with GP4/GP9/GP12/GP13:** a live setting, on by default in Rewritten, single player only. Classic and multiplayer keep the original.

## The numbers

| Gun | Original | Rewritten |
|---|---|---|
| Thompson (player 20, allies 18) | 20 rounds | 30 |
| High Standard HDM (8) | 7 rounds, "Silenced Pistol" | 10 (+1) |
| Winchester 1897 (player 29, enemies 28) | 8 shells, "Shotgun" | 5 (+1 for the player's) |
| Closed-bolt guns reloaded with rounds left | N | N+1 |
| MP40 (21) | 519 rpm (wait 5) | 420 rpm (wait 6.5) |
| Player's mounted MG42 (27) | about 900 rpm (wait 3; 4_2's mount 2, 1200 rpm) | 200 rpm faster: about 1100 (1400 on 4_2) |
| Browning .30 cal mount (43, 1_1 only) | about 900 rpm (wait 3) | about 600 rpm (wait 5) |
| Enemy MG42 nests (26) | 801–804 rpm in bursts | about 1000 rpm (the firing animation ×1.215) |
| Tank machine guns | 1–3 frames between shots (about 1800 rpm) | 3–5 frames (about 900 rpm) |
| Winchester spread | 0.1309 rad (about 1.3 m wide at 10 m) | 0.065 rad (about 0.65 m) |
| Winchester pellet damage (Easy/Medium/Hard) | 4 / 3 / 2 (12 pellets) | 6 / 4.5 / 3 |
| Winchester held (GPM7) | wait 55 (not measured) | 41 frames (88 rpm); slam fire 22 frames (163 rpm), measured |

**A gun's refire value isn't the gap between its shots.**
- `CWeapon::Update` counts the wait down only on frames that don't fire, and the Player script's firing animation adds its own rhythm. So the rates above were measured, not worked out from the values. A mounted gun has no firing animation; it fires every wait + 1 frames.
- Measured gaps at 60 a second: the Thompson's 3 every 4 frames (900 rpm); the MP40's 4, 5, 6 and 7 every 6, 6.9, 8.1 and 8.9 frames (600, 519, 446, 403 rpm), and 6.5 every 8.6 (420 rpm).
- The rest of the faster player guns (from before GPM, kept) are in `kRates`.

**Partial reloads**, in the animation's ticks (60 a second). The cut passes 8 times as fast, silently:

| Gun | Cut | Finish (the refill) | Full reload | With rounds left |
|---|---|---|---|---|
| Colt | 99–152 | 156 | 2.75 s | about 2.0 s |
| P38 | 75–140 | 144 | 2.57 s | about 1.6 s |
| High Standard | 88–152 | 156 | 2.75 s | about 1.8 s |
| Gewehr 43 | 101–192 | 196 | 3.42 s | about 2.1 s |
| Thompson | 158–222 | 228 | 3.95 s | about 3.0 s |
| MP40 | 158–222 | 227 | 3.95 s | about 3.0 s |
| StG 44 | 113–204 | 208 | 3.62 s | about 2.3 s |
| BAR | 158–228 | 232 | 4.02 s | about 3.0 s |

The Thompson's is cut after an empty magazine too (2026-12-26): it fires from an open bolt, which an empty magazine holds back, so there's nothing to cock.

The M1 Garand and the Springfield keep their whole reload. The Winchester has no bolt step; see below.

## Facts the design rests on

- **The weapon table** (`weapbul_easy/medium/hard/mp.dat` in each level) gives each weapon type one `WeaponProperties_struct`, shared by everyone holding that type.
  - The type numbers and name CRCs are the same in all 81 tables (`tools/weapon_survey.py`).
  - Clip sizes and refire values are the same at every difficulty; spread and damage change with it.
  - The player's guns and the AI's are different types (Thompson 20 and 18, MP40 21 and 19, shotgun 29 and 28).
- **Mounted guns:**
  - **The player's** (`CPlayerObject::SetUsingMountedMachineGun`): an MG42 (type 27, mounts `MGGun0`/`MGGun2`) or, on the `MGGun1` mount (only on 1_1, with `mg30_cal.msh`), the Browning (type 43). A mount's trigger byte 0x71 can set its own wait into the table while it's manned (2 on 4_2).
  - **Soldiers' nests:** type 26 (`CSoldierObject::m_pMMGWeapon`), fired by their scripts (`SoldierA_MachineGunNest`, `DDayStandingMMG`) through `AIFireMMGAtCurrentTarget` on the firing animation's 0x7D.
    - The nest's rate is that animation's rhythm, with gaps of 1, 4 and 8 frames in turn inside bursts. A 1-frame gap is a real second bullet.
    - Each shot often calls `FireMMG` several times in one frame, which is still one bullet.
- **Tank machine guns:** `GunVehicle` (every tank script's base) thread 3 fires `HierObjectFire(4)` in bursts of 3–8. Each next shot is `RegisterTimerEvent(GetRandomInteger(1, 3))` frames later, at t3:0x0148 and t3:0x0160, the same on all five tank stages.
- **Reloads:** the Player script's state 10 plays the gun's reload, animation state 8002. It's one animation per gun, the same whether the gun is empty or not.
  - **Events:** reload sounds (`0xC806`), then the finish (`0xC900`), which ends the state with event 0x1A, `PlayerFinishedReloading` → `CWeapon::DoneReloading`, the refill. The finish comes 9 ticks before the end.
  - **The reload button** reloads when there's reserve and `GetPlayerAmmo` 0x1000 ("full") is false.
  - **The shotgun** refills all at once like the others. Its event A7 (at 56) toggles the Player script's global 15, which makes the next draw of the gun pump it (state 12 plays 8017 instead of 8001).
- **The animation system:** `AnimChanProcess` advances each channel with `AnimSeqGrow`, which runs the animation program's user opcodes (sounds, script events, the finish). `_ParseForFrame` has a skip mode, in which user opcodes go to a callback that does nothing with them.
- **Names:** the message tables (`chars.bum`, `shell.viv`) hold "Silenced Pistol", "Shotgun", their "… Found" pickup lines and "Silenced Pistol Bullets Found". The HUD's name as you switch guns comes from the gun's `levelfile.lfc` entry (`CPlayerWeaponObject::m_name`). No texture or other file names them on screen.
- **The shotgun's hammer** (joint `Hammer_01`, its x angle in 1/65536 turn, in `m_anim.m_frame.jointData`):
  - Idle (8005): about 6478 (36°, cocked), wobbling down to 5181.
  - The walks (8003 forward, 8006 back) and the draw (8000): 0, down.
  - Firing (8004): it falls to 0 at the shot and stays down through the pump.
  - So it flipped about 30° each time the player started or stopped walking. The mesh skins it to that joint correctly.

## How it works

### The switch
- **The flag:** `platform/src/settings.cpp` holds `g_rewrittenWeapons`, on by default, with `FRONTLINE_REWRITTEN_WEAPONS=0|1`. `NativeRewrittenWeapons()` (`frontline/hooks.h`) is 0 in Classic; the game side also keeps it out of multiplayer (`WeaponsOn()` in `game/weapons/RewrittenWeapons.cpp`).
- **The apps:** it's sent live through `FrontlineSetRewrittenWeapons` (bridge) and the `rewrittenWeapons` key (`SettingsKeys.swift`). The Mac Settings window's Weapons section and the iOS/tvOS setup screen's Game section have the toggle.
- **When it applies:** everything follows it live, except the Garand's reload rule (`script_patches.cpp`, a patch to the Player script as it loads), which follows it from the next stage.
- **The older gun changes** (faster rates, semi-automatics) are in `RateOf()` / `NativeTriggerInput`. `NativeRefireRate` gives Full Auto Springfield its rate even with the switch off. It returns a float, so waits can be fractional.

### Magazines and N+1
- **`NativeClipSize`** gives each type its clip size (`kClips`).
- **`NativeClipLimit`** is that size, plus one when the player's gun is one of `kChambered` and still holds rounds.
- **In `CWeapon`:**
  - `DoneReloading` and `ReloadSingle` fill to the limit.
  - `Init` and the ONCE path's free reload fill to the plain size. The weapon pool reuses weapons, so `Init` could otherwise see a past owner's rounds.
- **Full:** `GetPlayerAmmo` 0x1000 is `clip >= limit`. So N+1 counts as full (no reload loop), and a gun at exactly N (just reloaded from empty) can be topped off.
- **The HUD** prints the clip as a number, so 31 or 6 needs no change.

### Fire rates
- **The MP40 and the player's mounts** are in `kRates`, through `NativeRefireRate`.
  - **The mounted MG42:** `MG42MountRate` works its wait out from the mount's own: wait = 3596.4 / (rpm + 200) − 1, where the original rpm = 3596.4 / (original wait + 1). That covers 4_2's faster mount.
  - **The Browning:** a fixed 5.
- **Nests:** `NativeMMGFired`, at the end of `CSoldierObject::FireMMG`, notes the soldier and the animation state playing at its shot.
  - For up to 1 s after a shot, `NativeAnimChannelSpeed` (in `AnimChanProcess`) runs that state's channels `kNestSpeed` (1.215) times faster, unless the soldier is fading. So bursts keep their rhythm and the rate rises about 200 rpm.
  - Rejected first: fill shots between the script's. The last fill of each burst trailed after it and stretched the burst, so it couldn't reach +200.
- **Tanks:** `NativeWeaponScriptRandom` (in `BIFunc_GetRandomInteger`, after the AI's and grenades' hooks) adds 2 to the two `GunVehicle` rolls in `kScriptSites`. They're found through `nai::CallSite`, which names the class whose code is running (the base class for inherited code).

### Names
- **The rule:** `NativeWeaponRename` swaps the names (`kRenames`) in any text, except "Shotgun Shells", which names the ammo.
- **The tables:** `game/ui/Prompts.cpp` gives each message that changes up to four versions in its slot: original or renamed names, each for a controller or the keyboard. `NativePromptsUpdate` copies in the right one whenever the last device or the switch changes.
- **The HUD:** `NativeWeaponName` renames the gun's name as `UserInterface` draws it (single player).

### The Winchester
- **The hammer:** `NativeWeaponPose`, in `CPlayerWeaponObject::BeginUpdate` right after the gun's animation, sets `Hammer_01`'s angle:
  - cocked (6478) while the gun holds a round;
  - down (0) when it's empty;
  - the animation's own fall during the shot, up to the pump at 28 ticks into 8004.
- **Range:** `NativeWeaponSpread` (in `FireBullet`) gives the player's shotgun `kShotgunSpread`. `NativeBulletDamage` (in `CProjectileBullet::GetDamage`) multiplies bullet type 17, which only the player's shotgun fires, by `kPelletDamage`.
  - Damage still doesn't fall off with distance, as in the original.
  - The enemies' shotgun keeps its spread and damage.

### Slam fire (GPM7)
- **What it is:** a real Model 1897 has no trigger disconnector, so with the trigger held it fires the moment the pump closes. Rewritten's held shotgun already refires on its own, so slam fire is the faster version of that: the pump is worked quickly and every closing fires.
- **The setting:** `g_slamFire` in `platform/src/settings.cpp`, `NativeSlamFire()` (`frontline/hooks.h`), `FRONTLINE_SLAM_FIRE=0|1`, `FrontlineSetSlamFire` (bridge) and the `slamFire` key, sent every frame by `Settings.applyLive`. Off by default, single player only, live.
- **The Mac:** a "Winchester slam fire" toggle in the Settings window's Weapons section, and the O key in `GameView.keyDown` flips the same default (not while the level editor shows, nor with Command, Control or Option). It isn't a rebindable action. The iOS/tvOS apps send the setting but have no toggle yet.
- **The firing animation** (8004: the shot at 0, the pump sound at 28, the end at 44 ticks) plays `kSlamFireSpeed` (2) times as fast, through `NativeAnimChannelSpeed`, for the player's shotgun only.
- **The wait** is `kSlamFireWait` = 44 / 2 − 1 = 21 frames, so the 0x15 that restarts the animation comes just as the pump closes. Measured: a shot every 22 frames. At each shot the previous animation stands at 45 ticks (the pump done); without slam fire it's cut at 42.
- **The HUD:** `NativeWeaponName` names the gun "Winchester 1897 (Slam Fire)" while it's on, and `NativeWeaponNameChanged` (in `UserInterface::Update`) shows the name again for 4.5 s when the setting flips with the shotgun in hand, as a weapon switch does.
- **Unchanged:** a tap still fires one shot; the spread, damage, hammer and reloads are as above.
- **GPM8's carrot rifle** (2026-12-23) goes by the Springfield's lines in these tables: they're looked up by the gun a type acts as (`Kind`, [0014](../architecture/0014-new-models.md)).

### Partial reloads
- **The hook:** `NativeAnimChannelSkip`, in `AnimChanProcess` before a channel grows, acts on the player's gun's reload (8002) when the gun still holds rounds.
- **The skip:** it advances up to the gun's segment normally, then through it with `AnimSeqSkip`, a native copy of `AnimSeqGrow` that parses in skip mode, so the bolt sound and anything else there don't happen. Then the rest plays normally.
- **The segments:** each starts as the gun dips for the bolt or slide, after the new magazine seats. It ends a few ticks before the finish, which must still happen, since it's the refill. They pass at `kSkipSpeed` (8; 0 would be a hard cut).
- **The Winchester:** its entry passes the 2 ticks around event A7 at once, so a chambered shotgun isn't pumped when it's next drawn. Neither the original nor Rewritten pumps right after a reload.

## Hooks in the shared source

All are wholly inside `#ifdef FRONTLINE_NATIVE`. Declared in `game/weapons/RewrittenWeapons.h` unless noted:
- **`weapon.cpp`:**
  - `Refill` takes the size;
  - `NativeClipSize` in `Init` and the ONCE path;
  - `NativeClipLimit` in `DoneReloading` and `ReloadSingle`;
  - `NativeWeaponReloaded` (trace) in `DoneReloading`;
  - `NativeWeaponSpread` in `FireBullet`.
  - `NativeRefireRate` and `NativeWeaponFired` were already there.
- **`bsbifunc.cpp`:** `NativeClipLimit` in `GetPlayerAmmo` (0x1000), `NativeWeaponScriptRandom` in `GetRandomInteger`. `PlayerGetWeaponRefireRate` casts the now-float rate.
- **`Soldier_object.cpp`:** `NativeMMGFired` in `FireMMG`.
- **`animchan.cpp`:** `NativeAnimChannelSpeed` and `NativeAnimChannelSkip` in `AnimChanProcess`.
- **`animseq.cpp`:** `AnimSeqSkip` (declared in `anim/AnimSequence.h`).
- **`player_weapon_object.cpp`:** `NativeWeaponPose` in `BeginUpdate`.
- **`projectilebullet.cpp`:** `NativeBulletDamage` in `GetDamage`.
- **`UserInterface.cpp`:** `NativeWeaponName` in `Draw` (single player), `NativeWeaponNameChanged` in `Update` (GPM7).
- **`hooks.h`:** `NativeRewrittenWeapons()`, `NativeSlamFire()` (GPM7).
- **Native only:** `game/weapons/RewrittenWeapons.cpp` (all of the above), `game/ui/Prompts.cpp` (the names) and `game/script/ScriptPatches.cpp` (the Garand patch follows the switch).

## Development tools

- **`tools/weapon_survey.py`:**
  - with no arguments, checks every table against the types and values Rewritten keys on;
  - `--table <stage>` lists one table;
  - `--names` lists the message strings naming the renamed guns.
- **`tools/bsdis.py <level.viv> --check-sites game/weapons/RewrittenWeapons.cpp`:** checks the tank sites (they match on 1_1, 2_1, 3_2, 3_3 and 4_2).
- **Switches:**
  - `FRONTLINE_REWRITTEN_WEAPONS=0|1`: the setting.
  - `FRONTLINE_WEAPON_TRACE=1`: `[weapons]` lines for each of the player's shots (clip, wait to the next), each reload (clip, size), the reload's tick every 6, each nest bullet and shot, each tank gap changed, each pellet hit, and each renamed message as a table loads.
  - `FRONTLINE_RATE=<type>:<wait>`: one player gun's wait, mounts included.
  - `FRONTLINE_NEST_RATE=<x>`: the nests' animation speed.
  - `FRONTLINE_RELOAD_SPEED=<x>`: the player's reload animation x times as fast (0.1 for picking cuts from once-a-second dumps).
  - `FRONTLINE_GIVE_GUNS=1` (from GP4): every gun the stage defines.
  - `FRONTLINE_SLAM_FIRE=0|1`: slam fire, over the app's setting.

## Checking a change

- **Native:** `ninja -C build/ninja`.
- **Magazines and N+1:** headless `FRONTLINE_MODE=rewritten FRONTLINE_WEAPON_TRACE=1 FRONTLINE_GIVE_GUNS=1 FRONTLINE_WARP=2_3:easy`, with `NEXT_WEAPON`, `FIRE` and `RELOAD` presses in `FRONTLINE_INPUT`.
  - On 2_3 the guns come P38, High Standard, StG 44, Winchester, 4 s apart from 60 s.
  - Compare with `FRONTLINE_REWRITTEN_WEAPONS=0`.
- **A gun's rate:** hold `@FIRE+3` and average the `shot` lines' gaps. Measure, since the wait isn't the gap.
- **Slam fire:** on 2_3, three `@NEXT_WEAPON` presses (60, 64, 68 s) bring the Winchester; hold `@FIRE+4` at 72 with `FRONTLINE_SLAM_FIRE=1`, then 0, and compare the `shot` gaps (22 and 41 frames).
- **Nests:** `FRONTLINE_WARP=5_3:hard`, walking forward in bursts for 300 s. Count `nest bullet` lines inside bursts (gaps of 10 frames or less).
  - Different runs reach different fights, so compare long runs.
  - 1_1 and 6_1 don't reach a firing nest headless.
- **Pictures:** frame dumps (the headless third argument) come once a second, and their second count lags the game clock. The game time of a dump is its retrace count (in the `[headless]` line) ÷ 59.94. For reload pictures, slow the reload with `FRONTLINE_RELOAD_SPEED`.
- **You test everything in the app and on devices.** Headless only proves the numbers and the pictures.

## Not yet seen in play

- The player's mounted MG42 and Browning rates: mounting needs walking to the gun.
- A tank machine gun firing: tanks are made by triggers mid-stage. The sites check statically.
- A Winchester pellet hitting a soldier: the damage hook was checked statically.
- The "… Found" pickup lines and the stats screens with the new names.
- The 8× bolt-step skip at full speed (it was reviewed slowed down), and the hammer on screen (its pose was traced).
- The toggle in the app, and the iOS/tvOS build with it.
- Slam fire in the app: the O key, the Settings toggle, how the doubled pump looks and sounds at full speed (the pump sound is the same sample, played twice as often).
