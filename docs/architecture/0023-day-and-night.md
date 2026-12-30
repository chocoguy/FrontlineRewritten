# 0023: Day and night

**Status:** accepted and done 2026-12-30 · **Covers:** ROADMAP ME7 (play in day or night)

## Problem

The player should be able to replay a finished stage at the other time of day. The level editor could already relight a stage (2026-12-12), but no stage had a second version, and a stage's light is painted into its walls: a night's lamps leave yellow pools on the ground that no amount of brightness makes into a day.

## Decision

**A stage's other time is one small file of light beside its overlay, and the menus offer it once the stage is finished.** Nothing else about the stage differs: its men, guns and objectives are the same.

| Part | Where | What it does |
|---|---|---|
| The screen | `game/ui/TimeScreen.*` | Day or Night, after the briefing and before the loadout |
| The light | `content/levels/<stage>.night.json` or `.day.json` (`platform/src/overlay.h`) | Fog, lights, tints, and the date the stage opens with |
| The sky | `"<stage>.night"` or `".day"` in `content/levels/sky.json` | The sky the GPU draws for it. `grade.json` and `water.json` take the same names; none needs them yet |
| The lift | `Tinted` in `platform/src/render/scene_shader.cpp` | `"worldLift"`: evens out baked light, so lamplight doesn't show by day |

- **The file being there is what offers it.** A stage by day on the disc has a `.night.json`, one by night a `.day.json` (`NativeOtherTime`). 17 stages have one. 1_2, aboard the U-boat, and 5_2, down the mine, never see the sky, so they don't ask.
- **Finished** is `savegame::Finished`, as for the loadout's guns: older saves count, and New Game locks it again.
- **The screen holds the mission back** just as the loadout does ([0017](0017-weapon-slots.md)). An unfinished stage goes on without it.
- **The pick lasts until the game reboots,** which it does after every stage (`NativeChooseTime`). So it holds through deaths, checkpoints and quick saves, and never reaches the next stage.
- **Only light is in the file.** Everything else is always the plain overlay's, so an edit to a stage counts for both.
- **The other time's sky is drawn with the Sky setting on Original too.** The disc has no such sky.
- **The setup screen's Time of day picker is gone.** It would have gone around the unlock.

## Writing new code

- **A color of the disc's that's drawn as it is** needs `Tinted` with the world's tint, or it glows at night. Smoke, spray and dust take `dim` in the particles' uniforms; what adds its color (lamps, fire) is left alone.
- **Fog a script sets** goes through `NativeRelitFog`.
- **Light on men and props stays under 1** once times its intensity (a half for ambient): it becomes 8 bits, and over that it comes round to dark, in the wrong colors. `TintLightVolumes` sees to it.
- **`"land"` in `sky.json`** colors the strip of the disc's own horizon under a drawn sky. On a nearly black one it's touchy: 3_1 has its `blend` below the horizon instead.
- **Saved levels** have `timeOfDay` in place of `night`.

## Checking

- `python3 tools/time_survey.py [stages]` puts each stage's two times side by side in `build/time_survey/index.html`, and fails if one is hardly darker or brighter, or too dark to play. `--reuse` is for tuning, `check` looks at the files only.
- `FRONTLINE_TIME_OF_DAY=night` or `day` starts any stage that way, finished or not, for `tools/smoke.py` too.
- The editor's Level window (**Version**) switches the time and tunes the light and the sky.

**Checked,** headless: the screen from a briefing, from Replay Level right after finishing a stage for the first time, on an unfinished stage, on 1_2, and before a stage without a loadout; going back and forth; a night kept through a quick save, a checkpoint and a death; all 17 with `--rewind` and with `--draw-check`; the original sky, and ray tracing; the scripted fog of 3_1 and 4_1.

**Not checked:** a stage played through at its other time, so whether anything on the way is too dark is open; the app's window and a real controller; the editor's changed Version switch; split screen, iPhone and Apple TV.
