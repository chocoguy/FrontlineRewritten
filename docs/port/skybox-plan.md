# GR9: a realistic sky, drawn by the GPU

Hand-maintained. **Approved 2026-12-23; S0 and S1 done the same day.** The disc's sky is a cube with one 128 or 256 pixel picture a side, whose sides don't match at their edges. Now the GPU draws a stage's sky as the stage loads: clouds marched through in three dimensions, the sun or moon, and stars. It stands still, and the disc's horizon and what's below it stay.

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
| S1 | Better clouds: sharper overhead, darker undersides, bright edges, moon and stars, real cover on 2_2 | done 2026-12-23, for the user to look at |
| S2 | The editor's Sky section, and `tools/sky_survey.py`: a before/after sheet of every stage | next |
| S3 | Settings for the other stages | |
| S4 | The setup screen's picker, an ADR, ROADMAP | |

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

**Trying a look quickly:** the shader and `sky.json` can be run off the game in a small Metal program (seconds a try); S2's editor section replaces that.

## Switches (development)

| Switch | What it does |
|---|---|
| `FRONTLINE_SKY=original\|realistic` | Over the setting |
| `FRONTLINE_SKY_DUMP=<folder>` | Writes each sky drawn, unrolled, and the disc's: `<stage>_new.ppm`, `<stage>_original.ppm` |
