# GP4: iron sights

Hand-maintained. **Done 2026-12-13 (approved 2026-12-12; milestones S0–S5).** This is the final design as built. The history of each milestone, with what was measured, is in [phase2-status.md](phase2-status.md) under "Iron sights".

In Rewritten, aiming raises the gun to the eye so the player looks down its real front and rear sights. The original instead zooms the view and leaves the gun at the hip, with the crosshair kept.

## The user's decisions (2026-12-12)

- **Stand-and-lean is kept.** Aiming roots the player, and the stick leans and peeks, as in the original. Only the picture and the feel change. *(Replaced by GP23 on 2026-12-24: the player walks while aiming, see [Walking while aiming](#walking-while-aiming-gp23).)*
- **Zoom:** each gun's original magnification, applied to the player's own field of view.
- **A live "Iron sights" setting,** on by default in Rewritten. Off gives the original zoom; Classic always zooms.
- **Scoped rifles** rise to the eye, then cut to the original overlay. The Bazooka keeps the original's instant overlay (the user's call after trying the raise, 2026-12-13).
- **No hip-fire spread.** Accuracy is unchanged; revisit with GP12/GP13.
- **Single player only.** Multiplayer and split screen keep the zoom.

## The guns

| Gun | Mode | Joint | Relief (m) | Raise (s) | Notes |
|---|---|---|---|---|---|
| Colt .45 | iron sight | `Weapon_01` | 0.30 | 0.15 | rear notch and front blade on the slide |
| Walther P38 | iron sight | `Weapon_01` | 0.20 | 0.15 | 0.08 m near clip while raised |
| Silenced Pistol | iron sight | `Weapon_01` | 0.23 | 0.15 | front sight sits before the suppressor |
| M1 Garand | iron sight | `Weapon` | 0.26 | 0.22 | solid rear disk; front wings |
| Thompson | iron sight | `Weapon` | 0.18 | 0.20 | |
| MP-40 | iron sight | `Weapon` | 0.18 | 0.20 | front post inside its hood |
| StG 44 | iron sight | `Weapon` | 0.20 | 0.22 | front post inside its hood |
| Shotgun | iron sight | `Weapon` | 0.26 | 0.22 | no bead: barrel top |
| B.A.R. | iron sight | `Weapon` | 0.20 | 0.28 | no rear aperture modelled |
| Springfield '03 | raise, then overlay | `Weapon` | 0.20 | 0.25 | scope axis, eyepiece to objective |
| Gewehr 43 | raise, then overlay | `Weapon` | 0.20 | 0.25 | scope 1.8 cm right of the bore |
| Bazooka | original | `Weapon_02` | (0.25) | (0.30) | measured, but kept as the original |

Pistols follow with a 0.07 s lag and hold half the animation still; long guns 0.09 s and 0.6. Stage versions (`*Dday`, `*Dsgs`) share the gun bodies and sight points. The Panzerschreck can't aim in the original, so it isn't listed.

## Facts the design rests on

**Gun data:** `RES_PLAYER_WEAPON` (0x13) in `levelfile.lfc`, read in `CAnimObjectFactory::AllocateObject`.
- Field 20 is `m_hideMode`: 0 can't aim, 2 zoom, 3 scope. The Bazooka is mode 2 with an overlay sprite (`m_pSprite0`).
- Field 25 is the zoom half-angle (`field_0x3184`), field 26 the look speed.

**Models:**
- Mesh vertices are joint-local, in metres (s16 with 14 fractional bits). A display list's matrix slots name skin clusters, and each cluster names a joint.
- Rifles' barrels run along their `Weapon` joint's +y with +z up. Pistols' run along `Weapon_01`'s +z with −y up.
- The pistols' rear sights are on their slides (joint `Bolt_02`). All three pistols hold one slide pose while raised.
- The Bazooka's tube is on `Weapon_02`, slanted in that joint's space. Its `Fire` point is at the flared end, but the game holds that end back over the shoulder, with the grip down (−z).

**Placement:** `CPlayerWeaponObject::UpdateWeaponTransforms` builds `m_tm = local × eye × playerWorld` (row vectors). Eye space is +x right, +y forward, +z up. The motion on foot comes from the gun's animation.

**Drawing:** the gun has its own projection, with FOV `m_fovScale × min(m_fov, 35°)` and a near plane at 0.05 × the camera's. While zoomed, the original hides the gun for mode 3, or for a gun with an overlay sprite.

**Aiming:** `CPlayerObject::BeginUpdate` sets `m_zoomed` from the aim button. It is off while switching guns, on a mounted gun, and when attached. The original transitions the FOV at 140°/s and drops the zoom while reloading. `CPlayerObject::Draw` sets `m_scopeView` and draws the overlay. Scripts read aiming through `m_zoomed`, whose meaning is unchanged.

## How it works

### The setting
- `platform/src/settings.cpp`: `g_ironSights`, on by default, with `FRONTLINE_IRON_SIGHTS=0|1`. `NativeIronSights()` is 0 in Classic, in multiplayer, and when off.
- `FrontlineSetIronSights` in the bridge; the `ironSights` key in `SettingsKeys.swift`, sent live. Toggles in the Mac Settings window and the iOS/tvOS setup screen.
- A change mid-aim takes effect on the next frame. Turned off, the gun goes straight back to the hip and the original zoom carries on; turned on, the gun starts to rise.

### The sight table (`game/weapons/IronSights.cpp`)
- It is keyed by weapon type. Each entry holds the joint, the rear and front sight points and the gun's up (in the joint's space), the eye relief, the raise time, the follow lag, how much animation is held still, a near clip while raised, and the mode (iron sight, raise then overlay, or original).
- A gun acts only when its mode agrees with the resource: an iron sight needs mode 2; raise-then-overlay needs mode 3, or mode 2 with an overlay sprite. The scope cheat (every gun a scope) keeps the original's.
- The editor's Viewmodel panel can override an entry live (until the stage restarts).

### Lining up the sights (`game/weapons/SightMath.h`)
- Each frame the bones are posed, and the sight points are taken through the joint and `local` into the eye's space.
- `SolveAlignment(rear, front, up, relief)` gives the rigid correction that turns the rear-to-front line onto the eye's forward axis, with the gun's up kept up, and puts the rear point `relief` metres in front of the eye.
- `NativeSightLocal` inserts the correction into `local`, so the muzzle particles, shell casings and flash all use the aimed placement.
- The correction follows the pose with the gun's lag. A share of the animation (`animDamp`) is held still, so the fire kick and idle sway show, damped, before the sights settle.
- **Breathing:** the raised gun turns slightly about its rear sight (0.0015 rad pitch, 0.0010 rad yaw, a 3.6 s cycle).
- **The raise** blends from the identity to the correction with smoothstep easing (quaternion slerp plus a lerp of the translation). Lowering is 1.25 times quicker.

### The view, crosshair and flash
- **Zoom (`NativeAimView`):** the aimed half-angle is `atan(tan(base) / mag)`, with `mag = tan(35°) / tan(field 25)`, blended by the raise. At FOV 70 that's the original angles; at 110 the Colt goes to 46.1° and the M1 to 33.5°. The mouse follows the zoom as before.
- **The gun's own FOV** stays as at the hip while raised (`NativeSightWeaponFov`), so the gun doesn't balloon with the zoom.
- **Near clip:** blended toward the gun's `nearClip` while raised (`NativeSightWeaponNear`); only the P38 uses one.
- **Crosshair (`NativeSightCrosshair`):** none while raised. The hip crosshair shows only with the gun all the way down, and only if the setting is on.
- **Flash:** projected with the gun's own view while raised, and shrunk to 0.55 of its size (`NativeSightFlashScale`).

### Raise, then overlay (`NativeSightOverlay`)
- The original's overlay and its hiding of the gun both key on `m_zoomed`. The hook answers "not yet" for a raise-then-overlay gun until it is fully up.
- While the gun rises the view stays at the normal view. Once up it cuts to the scope's own zoom (`m_scopeFov`), which the original's wheel or D-pad zoom then steers.
- On release the overlay and the view drop at once, and the gun lowers.
- A reload lowers the gun; on an empty gun with no spare ammo the overlay still shows, as in the original.

### Interruptions
- **Reload, switching guns, a mounted gun, ladders, death:** `m_zoomed` or the reload state goes off, and the gun lowers. An empty gun counts as reloading for good, so it stays at the hip, as the original's zoom does.
- **Cutscenes:** the gun isn't drawn.
- **Leaning and crouch-peeking** (multiplayer only since GP23) move the eye; the gun follows, since it's placed in eye space. A lean drifts the sights 4–6 px for a moment.

### Hooks in the shared source
All are wholly inside `#ifdef FRONTLINE_NATIVE`, declared in `game/weapons/IronSights.h`:
- **`player_weapon_object.cpp`:** `NativeSightUpdate` in `BeginUpdate`; `NativeSightLocal` in `UpdateWeaponTransforms`; in `Draw`, the gun FOV, near clip, flash projection and size, `NativeSightDrawCheck`, and the overlay wait for hiding the gun.
- **`player.cpp`:** `NativeAimView` after the FOV choice in `BeginUpdate`; in `Draw`, the overlay wait and the crosshair condition.
- **`hooks.h`:** `NativeIronSights()`.

An expression outside the `#ifdef` changes the GameCube code: `regress.py` once dropped `CPlayerObject::Draw` over one.

## Walking while aiming (GP23)

Built 2026-12-24, single player only. Multiplayer keeps the lean.

- **What the original does:** `CPlayerObject::BeginUpdate` has a branch of its own for aiming, which stops the player. Left and right lean up to a metre from where the aim began (`PeekLeftRight`), and forward and back raise or duck the head.
- **Now** aiming goes through the walking code (`AimWalks()` in `PlayerObject.cpp`), so slopes, walls, ladders, footsteps, the noise enemies hear and the gun's walking animation all follow. Looking keeps the aimed, slower rate (`AimLook`).
- **Pace:** half the usual (`AIM_WALK_SCALE`), forward, back and sideways, for every gun, scopes included. It eases in and out over 0.2 s (`AIM_WALK_FRAMES`). Crouched, the pace is the usual crouched one, already a quarter.
- **Gone in single player:** leaning, and raising or ducking the head with the stick. The crouch button works while aiming, as before. Still no jumping while aiming, as in the original.
- **Controller layout 2** aims up and down with the stick that walks. While aiming, its right stick, up and down, walks instead; the triggers strafe as they do on foot.
- **The Flying mod** flies at half speed while aiming. It used to hover.
- **Measured headless on 1_1:** 0.045 units a frame forward and sideways against 0.091 unaimed, 0.033 back against 0.066, and 0.023 crouched either way.
- **The sights sway as the player walks:** the front sight stays within about 12 px of the middle at 1080p (18 px for the P38 on 5_1), against about 10 px standing still. Every iron-sight gun was measured.
- **Not tried by hand yet:** the feel of the pace, and scopes while walking.

## Development tools

- **`tools/viewmodel.py`:** `list` (every player gun per stage), `views` (side, top and rear pictures of a gun's joint, with a 1 cm grid), `sight` (the picture from the eye), `suggest` (exact sight points from the outlines: an aperture's centre or a notch, a post's tip). `--attach JOINT=<16 numbers>` merges another joint posed as the game holds it (the pistols' slides). Scopes need `--rear` and `--front` given.
- **Editor Viewmodel panel** (developer builds): hold the gun raised, edit the entry live, see the sight markers, copy the table line.
- **Switches:**
  - `FRONTLINE_SIGHT_CHECK=<n>` logs the sights' screen offsets while raised (every n frames; 1 is once a second).
  - `FRONTLINE_SIGHT_LAG=<s>` sets every gun's lag; 0 locks the sights on the axis (no lag, damping or breathing), for checking alignment.
  - `FRONTLINE_SIGHT_RELIEF=<m>` and `FRONTLINE_SIGHT_NEAR=<m>` set every gun's relief or near clip.
  - `FRONTLINE_SIGHT_NO_OVERLAY=1` keeps a raise-then-overlay gun up with no overlay.
  - `FRONTLINE_SIGHT_JOINTS=1` logs joint poses for `--attach`.
  - `FRONTLINE_GIVE_GUNS=1` gives every gun the stage defines, with full ammo.
- **`tests/sighttest`:** the math (round trips, alignment, blending, pivot turns, zoom).

## Checking a change

- **Native:** `ninja -C build/ninja`, then `build/ninja/tests/sighttest/frontline_sighttest`.
- **Alignment:** headless with `FRONTLINE_SIGHT_LAG=0 FRONTLINE_SIGHT_CHECK=1` and the input script holding `@AIM`. It should read about 0 px. `SIGHT_CHECK` measures the chosen points themselves, so it can't catch wrong points: check 1080p centre crops by eye.
- **Stages with each gun:** 1_1 (Colt, M1), 1_2 (MP-40), 1_3 (Springfield), 2_1 (Thompson), 2_3 (StG 44, Shotgun, P38, Silenced Pistol), 3_1 (G43), 3_3 (B.A.R.), 5_1 (Bazooka).
- **Frame dumps** run several seconds behind the script's clock under load, so pick frames by eye.
- **The user tests everything in the app and on devices.** Headless only proves the numbers and the pictures.

## Possible follow-ups

- On 5_1 the B.A.R.'s right hand fills the bottom of the view while raised (the sights stay clear).
- Hip-fire spread, with GP12/GP13.
