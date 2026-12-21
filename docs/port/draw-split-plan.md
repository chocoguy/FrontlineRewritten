# E1: game logic out of drawing

Hand-maintained. **Done 2026-12-21: built, and the result approved by the user the same day.** The rule for new code is [architecture/0005](../architecture/0005-update-and-drawing.md); this is what was moved, what it changed and how it was checked.

In the original, drawing a frame moved the game on, mostly because soldiers were only posed when they were drawn. Now the update does all of it, for what's out of view too, and drawing only reads.

## The user's decisions (2026-12-21)

- **Unseen enemies shoot straight.** No aim penalty makes up for it. Kept after seeing the numbers below.
- **The HUD and on-screen text are part of E1.**

## What moved

| Was in drawing | Now in |
|---|---|
| Soldiers' bones and bounds (`CAnimObject::Draw`, `IsVisible`) | `CAnimObject::FinishUpdate` |
| Attached objects' and mounted guns' positions, the fade and its weapon drop, the "MG fired" flag (`CSoldierObject::Draw`) | `CSoldierObject::FinishUpdate` and `UpdateFade` (the kept bodies use `UpdateFade` too) |
| The first-person gun's pose, `m_hideFrames` | `CPlayerWeaponObject::FinishUpdate` |
| `m_scopeView` (drives the zoom, look speed and shell ejection) | `CPlayerObject::FinishUpdate` |
| Rolling of thrown objects | `CThrownObject::FinishUpdate` |
| The end of a muzzle flash, inside `CWeapon::GetMuzzleFlashStatus` | `CWeapon::Update` |
| A flash's random spin (soldiers, tanks), from the game's own random numbers | `CWeapon::m_flashSpin`, from `MathFunCosmeticReal` |
| The HUD's fades, health meter mode, rumble and hit markers' age | `UserInterface::Update` |
| Pop-up messages' rows and time | `PopUpMessageHandler::Update` |
| The location stamp's typing | `UpdateXFilesText`, drawn by `DrawXFilesText` |

**Skinning had to change first.** `DMClusterSynthesizeMatrices` read a shared buffer holding the last skeleton traversed, so with the posing moved every soldier would have been drawn with the last one's bones. It takes the character's own `m_bones` now.

## What plays differently

**Enemies out of view hit.** A gun can turn a shot at most 10° from its barrel, and an unseen enemy's barrel stayed where it was last drawn, so nearly every shot went wide. The same six scripted fights before and after (Hard, 60 s each, `FRONTLINE_SHOT_TRACE=2`):

| Enemies | | Shots at the player | Off by over 1° | Hits |
|---|---|---|---|---|
| Out of view | before | 998 | 956 | 17 (2%) |
| | after | 858 | 71 | 439 (51%) |
| In view | before | 57 | 8 | 42 (74%) |
| | after | 202 | 15 | 151 (75%) |

MG nests on 5_3, all out of view: 865 of 875 shots left off their aim before, 30 of 1,325 after. Few hit the player on that route either way (he ends up behind a bank).

If it's too hard, the levers are the profiles in `game/ai/enhanced/State.cpp` (`inaccuracy`, `tokens`, `missSpread`), or an aim penalty of its own for enemies out of view.

Also:
- Unseen enemies look, and can be hit, in their real pose. That can change stealth.
- Unseen soldiers moved by head-driven animations, or carried by vehicles, end up where they would on screen.
- Culling and blob shadows use this frame's bounds, not the last frame's.
- A pop-up message shows and goes a frame earlier, and the others no longer blink for a frame when one arrives.
- Thrown objects stop rolling while the game is paused.

## Checked (2026-12-21, release build on an M5)

- **Skinning:** both ways computed for every cluster drawn on all 19 stages, none differing, and no cluster without a joint.
- **`tools/smoke.py --draw-check`:** 19 stages, 60 s each, walking and firing: nothing in the game changed by drawing. Every drawn character was posed again and compared with the update's bones: about 110,000 poses, none different.
- **`FRONTLINE_DRAW_TIMES=0` and `2`** on 6_1, 5_4, 3_3 and 1_2: they play on, and on 5_4 enemies fight as usual with nothing drawn at all.
- **Speed:** D-Day for 60 s, both builds side by side: median CPU 3.09 ms a frame, from 3.04.
- **Pictures:** soldiers with helmets and guns, both scopes, the Bazooka's overlay, raised sights, hit markers, the damage vignette, cutscenes, subtitles, prompts, D-Day's opening, a death and the restart.
- **`tools/smoke.py`:** all 20 runs pass.
- **Tests:** aitest, datacheck, installertest, limitertest, ostest, sighttest, textest.

## Open

- **A nest firing in view** wasn't seen headless: its gun's position and flash moved with the rest, but no picture shows one.
- **Split screen** follows the same split but wasn't run: warping into mission 7 crashes, as before.

## Reaching a nest headless

5_3 on Hard, walking 5 s in every 7 from 10 s to 160 s, turned round at 141 s: `FRONTLINE_INPUT="10:SUP+5,17:SUP+5,...,141:@LOOKRIGHT+3.1"`. The nests fire from about 145 s. Without the turn they don't.

## Switches (development)

| Switch | What it does |
|---|---|
| `FRONTLINE_DRAW_CHECK=1` | Checks that drawing changes nothing (`game/core/DrawCheck.h`); `tools/drawcheck.py` names what did |
| `FRONTLINE_DRAW_TIMES=<n>` | Draws each frame of a level n times; 0 never |
| `FRONTLINE_SHOT_TRACE=1` | Every ten seconds: enemies' shots at the player, how many left off their aim, and hits, in view and out of it (`game/ai/ShotTrace.h`). `2` also keeps the player from being hurt |
