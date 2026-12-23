# GR9: a realistic sky, drawn by the GPU

Hand-maintained. **Approved 2026-12-23; S0 to S4 done the same day.** The decision in short is [0010](../architecture/0010-sky.md). The disc's sky is a cube with one 128 or 256 pixel picture a side, whose sides don't match at their edges. Now the GPU draws a stage's sky as the stage loads: clouds marched through in three dimensions, the sun or moon, and stars. It stands still, and the disc's horizon and what's below it stay.

## The user's decisions (2026-12-23)

- **Clouds and horizon stay still.**
- **Freer and more dramatic** than the disc's, at the same time of day.
- **D-Day (6_1, 6_2) gets a new sky with the same gloom.** Its colors stay ungraded.
- **3_1,** one flat color on the disc, gets faint night clouds.

## Steps

The user commits after each. S1 and S3 are theirs to look at.

| Step | What | State |
|---|---|---|
| S0 | The renderer, with the prototype's clouds on 3_2, 1_1 (and 1_2) and 2_2 | done 2026-12-23 |
| S1 | Better clouds: sharper overhead, darker undersides, bright edges, moon and stars, real cover on 2_2 | done 2026-12-23, approved |
| S2 | The editor's Sky section, and `tools/sky_survey.py`: a before/after sheet of every stage | done 2026-12-23 |
| S3 | Settings for the other stages | done 2026-12-23, approved |
| S4 | The setup screen's picker, an ADR, ROADMAP | done 2026-12-23 |

**Brightness guard:** a sky's average brightness stays within about 20% of the disc's, so it fits the baked levels, unless the user approves more.

## How it works

- **Settings:** `content/levels/sky.json` (format in `platform/src/sky_file.h`, fields in `platform/src/render/sky.h`). A stage without an entry keeps the disc's sky.
- **Loading:** the game hands over the disc's faces (`NativeSkyFaces`, from `CSkyBox::SetTextures`), then the stage's settings start the drawing (`NativeLevelLightingFor`).
- **Drawing:** `platform/src/render/sky.mm` fills a cube texture in tiles of 256 pixels, on a thread and GPU queue of its own, while the level loads. The first frame waits for what's left. 1024 a side up to 1080 lines, 2048 above.
- **The horizon:** the disc's faces are blended in below `blend`'s two heights, and mixed across their edges, which hides their seams.
- **A frame** draws a box around the eye that looks the cube up, with the fog, tint and grade the disc's had.
- **Kept** for a restart, and for the next stage if it has the same sky. A reboot gives up one that's half drawn.
- **If anything fails,** the disc's is drawn.

## S0: what was measured (2026-12-23, M5)

- **Loading,** 1440 lines, alone on the GPU: 1_1 takes 0.70 s to draw, of which the load waits 0.22 s; 3_2 takes 0.47 s and never waits. The target was 0.5 s added at most.
- **In play:** no dearer. 3_2 at 1440 lines, 4x MSAA, looking up: 5.4 to 5.9 ms of GPU a frame with it, 6.0 to 7.1 with the disc's.
- **Memory:** about 140 MB more at 1440 lines (2048 a side).
- **Seams:** the step across a cube edge against the steps beside it, at worst: 3_2 2.4 times on the disc and 1.1 now, 1_1 3.2 and 0.9, 2_2 1.9 and 1.2.
- **Stages without one are as before:** frozen frames of 3_2 and 2_2 with `FRONTLINE_SKY=original` match the build before to the last pixel. 6_2's differ by less than two runs of the same build do.
- **Not covered:** split screen, iPhone and Apple TV, and the app itself.

## S1: the clouds (2026-12-23)

- **Edges are hard and worn by finer noise,** so clouds overhead are sharp. Their undersides hang in lumps.
- **Steps are short only in cloud:** long strides through clear air, a step back at the first cloud, then as far as takes a third of the light.
- **Light:** the sun's through the cloud, straight and then thrown about three more times, each going farther and with less direction. The sky's from above is dimmed by the cloud overhead, which darkens thick undersides.
- **It's reckoned anew only when a tenth of what's seen has been added,** not at each step: about half the cost.
- **The moon** has its dark seas and hides the stars behind it. Stars are one or none to a cell of a grid, in two sizes. High cloud is streaked ice.
- **2048 a side takes one ray a pixel, 1024 two.** At 2048 a second one doubled the time and hardly showed.

Measured on the M5 at 1440 lines, alone on the GPU: 1_1 0.43 s, 2_2 0.51 s, 3_2 0.53 s, and no load waits for them. Average brightness against the disc's: 3_2 +4%, 1_1 about +10%, 2_2 +8%.

**Trying a look quickly:** the shader and `sky.json` can be run off the game in a small Metal program (seconds a try). The editor's Sky section does the same in the game (S2).

## S2: tuning (2026-12-23)

**In the editor** (developer builds, F1, the Level window's **Sky**, `platform/src/editor/editor_sky.mm`):
- A slider for every field. The sky is redrawn as one moves, small (512 a side, about 80 ms), and in full once it's let go. The one before stays up meanwhile.
- **Compare** shows the disc's for as long as it's ticked. **The disc's sky** is for good, and unticking it brings the stage's settings back.
- **Start from** copies another stage's sky. A stage that shares one (1_2) says so, and can be given its own.
- **Save sky.json** writes the file; until then edits are kept here, over restarts too. It has no undo; **Reload** forgets what isn't saved.

**The survey:** `python3 tools/sky_survey.py [stages]` writes `build/sky_survey/index.html`: each stage's whole sky and two views of play, the disc's beside the new one, with brightness and seams measured. It exits with 1 if a sky has a seam or is over 20% brighter or darker than the disc's. About 80 s for all 19 stages.

**Checked headless,** with scripted clicks (`FRONTLINE_EDITOR_LEVEL=1` opens the window): dragging, Compare, The disc's sky, Make it this stage's own, Save (into a copy: only what was changed differs, and it reads back), and an unsaved edit over a restart. Not tried in the app.

## S3: every stage (2026-12-23)

Each sky follows the hour in its stage's caption:

| Stage | Hour | Sky |
|---|---|---|
| 1_1, 1_2 | 0900, 0400 | Overcast, the sun pressing through (one sky, as on the disc) |
| 1_3 | 0500 | Big torn clouds, the moon behind their edge |
| 1_4 | 0600 | Paler, the moon lower |
| 2_1 | 1830 | Low warm sun under heavy broken cloud |
| 2_2, 2_3 | 2000, 2215 | Moonlit cumulus, then the darkest night, the moon in a gap |
| 3_1 | 0500 | Faint clouds, no moon |
| 3_2 | 1200 | Tall cumulus in deep blue |
| 3_3 | 1430 | Smoky overcast |
| 4_1 | 0100 | A storm around a bright moon |
| 4_2 | 0700 | Ragged blue cloud before sunrise, the moon low |
| 4_3 | 1000 | Heavy gray overcast |
| 5_1, 5_2, 5_3 | 0317, 0347, 0459 | One night: the moon goes from 48 degrees up to 43 and 32 |
| 5_4 | 0630 | Its sunrise: red undersides over the disc's pink horizon |
| 6_1, 6_2 | | Low dark overcast in the disc's haze, no sun |

The multiplayer maps have the sky of the stage whose faces they share.

**Where the light comes from.** The level's baked colors say, fitted against which way each outdoor vertex faces (its brightness by the angle to a light, over every direction):

| Stage | Baked light, bearing and height | Painted bright spot | The sky's sun |
|---|---|---|---|
| 1_1 | 120, 30 | 119, 23 | as painted |
| 2_1 | 80, 65 (weak) | 237, 40 | moved: 92, 20 |
| 3_1 | 230, 65 | none | 222, 50 |
| 3_2 | 220, 10 (weak) | 302, 55 | as painted, 80 degrees off: the user had approved it |
| 3_3 | 220, 45 (strong) | 201, 4 | moved: 221, 43 |
| 4_2 | 170, 5 (weak) | 115, 48 | moved to its key light: 168, 30 |
| 4_3 | 90, 5 (weak) | 97, 29 | as painted |
| 5_4 | 170, 20 | 160, 9 | 162, 5: a sunrise |
| 6_1 | 220, 50 (strong) | 204, 8 | 218, 36, behind the clouds |

The others, nights under lamps, have no one direction baked in, so their moons are where the painting has them.

**Fixed on the way:** far clouds faded into what was behind them, stars, moon and high streaks too, which showed as lines and as stars in front of clouds. They fade into plain air now.

**The survey's seam test** was too crude: it flagged three starry skies that have none. It now looks for a jump that a slope doesn't explain and that goes one way along the edge. The disc's skies show 3.4 to 8.3 times what's beside the edge, the new ones 1.2 to 2.5.

**Measured:** brightness within 14% of the disc's on every stage. At 1440 lines a sky takes 0.36 to 0.61 s; 6_1's load waits 0.12 s for it, 5_4's 0.03 s, and the other four timed not at all.

## S4: the setting (2026-12-23)

- **Sky: Realistic or Original** on the Mac's setup screen, beside Time of day; Realistic unless changed (`realisticSky` in `apps/shared/SettingsKeys.swift`). It holds for the whole run, as the others there do.
- **iPhone and Apple TV** get the realistic sky too, through the same shared code, with no picker yet.
- **Checked** with the real setup screen drawn off screen by a small test program: the row shows what's stored, and the game gets it, for unset, Original and Realistic. Choosing from the menu by hand, and pressing Play after it, weren't tried.

## Switches (development)

| Switch | What it does |
|---|---|
| `FRONTLINE_SKY=original\|realistic` | Over the setting |
| `FRONTLINE_SKY_DUMP=<folder>` | Writes each sky drawn, unrolled, and the disc's: `<stage>_new.ppm`, `<stage>_original.ppm` |
| `FRONTLINE_EDITOR_LEVEL=1` | Opens the editor's Level window from the start (with `FRONTLINE_EDITOR_SHOW=1`) |
