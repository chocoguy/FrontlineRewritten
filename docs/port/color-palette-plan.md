# GR7: A brighter, more colorful palette (outside D-Day)

Hand-maintained. **Built 2026-12-14** (approved and built the same day). Not yet seen by you in the app. What was measured while building it is in [phase2-status.md](phase2-status.md) under "Color palette".

The game reads as very gray. With the **Color palette** setting on **Vivid**, Rewritten grades the 3D picture:
- greener grass, bluer skies, less gray haze;
- more color overall, and a little brighter.

The plan said "warmer light", but a warm grade turned the art's olive grays sepia. The white balance is a touch cool instead (see "How it was picked").

D-Day (disc folder 6: `6_1`, `6_2`, and their night versions) keeps the original's gray, as do Classic and the setting's **Original**.

## Your decisions (2026-12-14)

- **A setting, Vivid by default.** It's live: macOS Settings → View → Color palette; iPhone, iPad and Apple TV in the setup screen's Picture section (Rewritten only). Classic never changes.
- **Remaster-subtle,** not bold: still a 1940s war game.
- **One shared default plus optional per-stage changes,** with D-Day set to "original".

## What's graded

The finished 3D picture, once a frame: the world, props, characters, particles and the weapon in hand, in play and in cutscenes. Not graded:
- the HUD, text, fades, the scope overlay and the damage vignette;
- menus, loading screens and movies.

Both renderers (GX and Modern) and the high frame rate have it.

## The grade

`content/levels/grade.json`. Its format is in `platform/src/grade.h`. The default, after the first tuning pass:

| Field | Value | What it does |
|---|---|---|
| temperature | −0.03 | white balance: a touch cool, against the art's olive cast |
| tint | +0.015 | white balance: a touch greener |
| exposure | 1.12 | brighter |
| contrast | 1.05 | around a dark mid gray (0.3), since the game is dark |
| saturation | 1.2 | more color everywhere |
| vibrance | 0.4 | more color still for the grayest pixels |
| shadows, highlights | 0 | split toning, unused so far |

The order and math, in the game's gamma space, are in `gx_shader.cpp` `grade_fragment`:
1. white balance and exposure;
2. contrast;
3. saturation with vibrance;
4. shadow and highlight tints;
5. a clamp.

**How it was picked:** three candidates on 2_1 (field), 5_3 (bunker) and 3_2 (town) by `tools/grade_survey.py`:
- neutral white balance: the olive art went yellow and sepia;
- −0.03: picked;
- −0.05: drifted teal.

The first try (warm, +0.04) darkened every stage, because contrast pivoted at 0.45 while the stages average 0.10–0.22 luma, and it gave the same sepia cast.

**Stage entries:** only D-Day's, as "original". Night versions use their stage's entry unless they have their own (`"6_2.night"`).

## Tuning it

- **In the Mac app** (developer builds), press F1 to open the Level window's **Color grade** section:
  - sliders for this stage or for the default;
  - "Original (no grade, as D-Day)";
  - "Use default";
  - "Compare (left half original)".
  
  Changes preview at once. **Save grade.json** writes `content/levels/grade.json`; the app bundles it with the level overlays.
- **Headless:** `tools/grade_survey.py` warps into every single-player stage with the grade off and on, and writes a before/after sheet with stats to `build/grade_survey/index.html`. `--preview` grades the "off" frames in Python from `grade.json`, without the game, to try values quickly; it grades the HUD too, which the game doesn't.
- **Switches:** `FRONTLINE_GRADE=0|1|split|alternate`. With `split`, only the right half is graded; with `alternate`, only every other second of `FRONTLINE_PERF`'s. `FRONTLINE_PERF` prints a `[perf] grade:` line: frames graded, 3D drawn after the grade (left ungraded), and frames with 3D that missed it.

## How it works

`platform/src/gx/gx_grade.h` holds the current grade. `gx_metal.mm` `GradeScene` draws one triangle over the EFB in its open pass; its shader reads the EFB's color in place (framebuffer fetch, each sample with MSAA), with no pass break and no extra texture. When it runs:
- **at the frame's first 2D draw after its 3D,** so the 2D stays as it was;
- or, if nothing 2D came, **at the frame's copy.** A cutscene's frames have no 2D.

The frame ends at `GXDrawDone` after a copy.

**The weapon's copy:** the game copies the frame mid-way to clear the depth before the weapon in hand (`CDMRenderBin::Link`). That copy looks like the frame's own (both keep the color and clear the depth). The game's existing `NativeDrawClass(NATIVE_DRAW_VIEWMODEL)` hook now comes just before it instead of just after, so `CopyDisp` knows which copy it is. This was a one-line move in the shared source, inside `#ifdef FRONTLINE_NATIVE`.

**Fast smoke:** with that knowledge, the particle buffer's "pass stop" is taken only at the weapon's copy. Before, a cutscene frame's own copy could count as one, and its smoke would then have been laid over the EFB only after the copy, missing that frame. In the runs checked, the buffer wasn't in use at those copies, so this was never seen.

**High frame rate:** the grade is recorded with the frame (`gx_record.h` `RecordGrade`) and replayed in place.

**Per stage:** `grade.mm` `ApplyForStage` reads `grade.json` as each stage's settings load (`NativeLevelLightingFor`).

## Checks (2026-12-14)

- **Survey** (`tools/grade_survey.py`, real graded runs of every single-player stage at 80 s):
  - graded stages' mean luma up 1–10% (1_1: 0.170 → 0.184);
  - chroma about 1.6–2.1×;
  - clipped pixels unchanged;
  - night stages (1_4, 4_2) turn a deeper blue: the first candidates for a gentler stage entry.
- **Every frame graded, none missed:** Seaside Stowaway (1_1) in play, and D-Day's landing cutscene and play under a scratch `grade.json` that grades it. 0 late 3D draws.
- **D-Day and Classic:** the grade pass ran in 0% of frames (D-Day in Rewritten; Classic on 1_1).
- **HUD untouched:** in split frames, the compass, ammo and the top objectives bar match across the halves.
- **High frame rate:** `FRONTLINE_HFR_VERIFY`, 1,800 frames on 1_1 and 1,800 through D-Day's cutscene, none differing from the frames drawn directly.
- **Modern renderer** with 4x MSAA at 1080p (3_2): graded every frame, no errors.
- **Cost:** about 0.15 ms of GPU at 4K with 4x MSAA. Measured paused on 3_2 with `FRONTLINE_GRADE=alternate`: 6.66 ms graded, 6.51 ms not, over 33 seconds.
- **GameCube build unchanged:** `regress.py` reports 0 dropped.
- **Not checked:**
  - by you in the app;
  - on iPhone, iPad or Apple TV;
  - whether `FRONTLINE_GX_HASH` sets are unchanged in Classic. Instead, the pass's counter shows it never ran there, and nothing else in the drawing changed.
- **Folder 7** (the multiplayer arenas) crashes when warped into as a single-player stage, with the grade off too. The survey skips it.
