# GR3: HDR

Hand-maintained. **Approved 2026-12-25, complete the same day** (decision: [0019](../architecture/0019-hdr.md)). Fire and the sun get brighter than white, on a screen that can show it. Everything else looks exactly as without HDR.

## The user's decisions (2026-12-25)

- **What's brighter than white:** gunfire, blasts and fire with what they light up close by, and the sun and moon. Not lamps or lit windows, and not reflections.
- **Restrained,** tuned on the Dell S2725QS: HDR10, 418 nits at most by its own word.

## Steps

The user commits after each, and looks at H0, H1 and H2 before the next.

| Step | What | State |
|---|---|---|
| H0 | The setting, the picture past white, fitting it to the screen, a test card. Nothing is brighter yet | done 2026-12-25, approved |
| H1 | Gunfire, blasts, fire, tracers, what they light up | done 2026-12-25, approved |
| H2 | The sun and the moon | done 2026-12-25, approved |
| H3 | The editor's sliders, `tools/hdr_survey.py`, speed, an ADR, ROADMAP, on by default | done 2026-12-25 |

**Budget** (M5, 1440 lines, 4x MSAA, ray tracing, the Dell at 6400 x 3600): 60 fps, at most 1 ms more on the GPU. About 390 MB more memory by calculation, 280 of it the window's own buffers. (Measured in H3: 0 to 0.9 ms, and 373 MB.)

## How it works

- **The picture** is RGBA16F with HDR on, in the game's gamma space as ever: 1 is white (`platform/src/render/hdr.h`). "Times white" is always light; in the picture that's `Coded(times)`.
- **What isn't meant to stops at white,** as 8 bits did by themselves. The game's materials always did. Particles that add their color do in their shader (`particle_added`), and so does the particle buffer over the picture (`particle_over`): up to white, or to what's there if that's brighter.
- **What burns keeps the color it has without HDR** and is made brighter by how hot it is (`Brighter`, `scene_shader.cpp`): `over` times white where it's hottest, with HDR on only. There it also hides what's behind it, or a bright sky would add to it.
- **`over`** is a field of the looks and flashes in `content/levels/effects.json` (**Times white** in the editor's Effects section). Without one a look has its kind's: 4 for a flash, 2.5 for a fireball, 1.6 for flames (`OverOf`). Tracers have 2 (`kTracerOver`, `flat.mm`).
- **What a shot or a blast lights up** can get to 1.6 times white (`LitOver`), with ray tracing on, since without it that light stops at white. Only theirs: lights carry a mark (`CLight::m_flash`), so a wall under a level's lamp stops at white.
- **The sun and the moon** (`SkyShone`, `scene_shader.cpp`) are made brighter as the sky is drawn, by the way to them and by how bright the sky is there, so a cloud before them dims them. Around the sun it's less and less, over some six degrees, where the air or a cloud's edge is bright. `over` in `content/levels/sky.json` (**Times white** in the editor's Sky section): a sun has 4 without it, a moon 1.3. The sky's cube isn't changed, so what mirrors it (water, windows, helmets) is as before. The disc's own skies have none of this.
- **The color grade** (`grade_fragment`) grades what's over white as the color it is, and leaves it as bright.
- **The HUD, menus and movies** go over that, up to white.
- **The display** (`display.mm`) leaves all up to white as it is. What's over that it fits into the screen's headroom, less and less of it the brighter it is, and never all the way (`RollOff`). The whole color goes with its brightest channel, so its hue stays, and without headroom it's the color it has without HDR.
- **Headroom:** how many times as bright as white the screen can get now. macOS changes it with the brightness, so the app passes it on each refresh (`Renderer.swift`).
- **The window's layer** is RGBA16F in extended sRGB (sRGB without HDR), and macOS does no tone mapping of its own (`GameView.swift` `show`).
- **What reads frames back** (tools, tests) gets 8 bits, as without HDR.

## H0: the screen (2026-12-25)

**Checked:**
- **The rule:** one stopped moment drawn with and without HDR in the same run (`FRONTLINE_HDR=alternate`), all 19 stages, 720 lines, 4x MSAA, ray tracing on: no clusters off, no pixel off by more than 5 of 255. The most there are is rounding: float doesn't round to 8 bits before the grade. The control, 10% brighter, is off in 208,850 pixels.
- **The same with blasts in view** in 2_1, ours and the disc's, into the picture and into the particle buffer: at most 9 of 255, in 19 pixels.
- **The card's values:** its first row comes out as 1.25 to 8 times white, its second as 1.22 to 1.998 with a headroom of 2.
- `frontline_scenetest`: the curve, the grade, the buffer over the picture. The other nine test programs.
- `smoke.py --draw-check` with ray tracing, and `--rewind`, all 19 stages with HDR on.
- **The debug build** with Metal's validation at 1440 lines: a fight in 5_4 and on into 2_2, a death in 1_1, the intro movie and the menus, the editor's overlay.
- **The setup screen's row,** drawn off screen, and the window's layer, without a window.

- **Off is as before,** against `build/hdr-reference`: ten stages to the last pixel, 1_2 off in 9 pixels and 5_1 no more than the old build is with itself. In the other seven no two runs stopped at the same moment.

**What it costs** (M5, 1440 lines, 4x MSAA, ray tracing, one stopped moment, medians of 4 to 7 seconds each way):

| | GPU, off | on |
|---|---|---|
| 5_4 | 6.5 ms | 6.6 ms |
| 2_1, the disc's blasts piled up 6 units ahead | 13.6 ms | 14.2 ms |

The picture takes 109 MB more. (The window's buffers: H3.)

**The user's look (2026-12-25):** the card is good. The Dell shows 2.09 times white at the brightness it's at, and 4.18 at most.

**The colors shifted** between HDR and without, and the ones without were too strong. The window's layer had no color space then, so its colors went to the screen as they were:

| The screen's own red, as sRGB has it | |
|---|---|
| The Dell in its normal mode | 1.03, -0.19, -0.13 |
| In macOS's HDR mode (BT.2020) | 1.25, -0.39, -0.14 |

The user chose the HDR look for both. **Without HDR the layer is sRGB too now,** so macOS fits its colors to the screen. That's the one thing that changes with HDR off: on the Dell in its normal mode by about 3 of 255 for skin, and on a MacBook's screen, which is wider, the game is less strong than it was.

**Mistakes on the way:**
- **The editor crashed the picture dump** with HDR on: its pipeline is made for the window's format, and the dump drew into 8 bits. Dumps are drawn in the window's format now.
- **Two `smoke.py` runs started in the same second** share a log folder and spoil each other's logs. Give each its own with `--out`.
- **Comparing two runs** says little, as they seldom stop at the same moment. Hence `alternate`.
- **`FRONTLINE_FREEZE_AT` counts drawn frames,** loading's too, at 60 a second: 3 is about 6 seconds into a run, and later if frames are slow. Compare a stopped run's frames with themselves first.

## H1: gunfire, blasts and fire (2026-12-25)

**How bright each comes out,** times white, before it's fitted to the screen (the brightest pixel, 640 x 360, headroom 100):

| | Meant | Measured |
|---|---|---|
| A muzzle flash: the player's, and others' | 4 | 3.9 |
| A fire explosion, its first tenth of a second | 4 | 4.7, where its flash and its fireball overlap |
| The fireball after that, about a quarter of a second | 2.5 | 2.2 down to 1.6 |
| A tracer | 2 | 2.0 |
| A fire standing in 1_1 | 1.6 | 1.4 |
| Walls by a blast; by a shot | 1.6 | 1.3; 1.24 |
| Walls by a lamp in the same place | 1 | 1 |

It's a small part of the picture: 0.1% for a shot, up to 0.9% for a blast 8 units ahead, 3% where a blast lights a wall close by.

**Checked:**
- **Nothing else changed:** one stopped moment with and without HDR, all 19 stages: no clusters off, at most 5 of 255.
- **Off is as before:** 2_1 and 3_2 with a blast's and a shot's light on them, to the last pixel against `build/hdr-reference`. The old and the new shaders of flashes, fireballs, flames and smoke, given the same 400,000 random inputs each: a ten-millionth apart at most.
- `tools/effects_survey.py`: passes, as before.
- The ten test programs. `smoke.py --draw-check` with ray tracing, and `--rewind`, all 19 stages with HDR on.
- **The debug build** at 1440 lines with Metal's validation: a fight in 5_4 and on into 2_2, a death in 1_1, large blasts with the editor's Effects section open.

**What it costs,** H0 included (M5, 1440 lines, 4x MSAA, ray tracing, one stopped moment, medians of 3 to 5 seconds each way):

| | GPU, off | on |
|---|---|---|
| 2_1, a pile of blasts 6 units ahead | 9.6 ms | 10.5 ms |
| 5_4, a blast's light held on the walls | 10.9 ms | 11.4 ms |

That's just within the 1 ms meant for it.

The user looked at it on the Dell and approved it.

**Mistakes on the way:**
- **The flash's core came out at 6.5:** what 8 bits cut off at white by themselves, a flash's halo and the sky behind it, added up. Hence the color is cut off first, and hot fire hides what's behind it.
- **Fireballs hardly got over white:** they're see-through, so their brightness was mostly lost in what's behind them.

## H2: the sun and the moon (2026-12-25)

The sun shows in 3_2 and 2_1, the moon in nine stages.

| Times white, before it's fitted to the screen | |
|---|---|
| The sun: 3_2, 2_1 | 3.95 |
| The moon in a clear sky: 2_2, 2_3, 4_2, 5_1 | 1.24 to 1.30 |
| The moon behind thin clouds: 1_3 | 1.01 |

From where they start, a roof or a wall hides it in 1_4 and 4_1, and 5_2 begins indoors. 5_3 wasn't looked at. Over white is 0.5% of the picture in 3_2, with the air around the sun, and 0.03% in 2_1, where clouds are before it.

**Checked:**
- **Only they change:** looking straight at them, one stopped moment with and without HDR. All that's off by more than 8 of 255 lies in the middle of the picture: 1.9% of it in 3_2, 0.12% in 2_1, 0.06% in 5_1. From where the stages start, all 19: no clusters off, at most 5 of 255.
- **Off is as before,** against `build/hdr-reference`: 2_1, 2_3, 3_2 and 5_3 to the last pixel, 5_1 but for 77 single ones.
- The ten test programs. `smoke.py --draw-check` with ray tracing, and `--rewind`, all 19 stages with HDR on. (2_1 and 2_2 failed to rewind at first: with 25 games at once they never got to their last load. By themselves they pass.)
- **The debug build** at 1440 lines with Metal's validation: at the sun in 3_2 and on into 5_1, and the editor's Sky section.
- **What it costs:** looking at the sun in 3_2 at 1440 lines with 4x MSAA, 2.20 ms of GPU with HDR and 2.17 without.
- **A stage's own `over`** is taken: 2 in `sky.json` gives a sun of 1.99.

**To look at it:** `FRONTLINE_LOOK_FROM` takes a sixth number now, how many degrees up. From the start, to the sun or moon: 3_2 `-54.29,-78.36,2.11,148.5,0,55`, 2_1 `3.79,-2.08,-41.05,-2,0,20`, 5_1 `-6.54,13.25,7.26,-25,0,48`.

The user looked at it on the Dell and approved it.

## H3: tuning, the survey, speed (2026-12-25)

- **On by default** where the screen shows HDR as the game starts (`defaultHdr`, `SettingsKeys.swift`). Whoever turned it off keeps it off.
- **In the editor** (F1, the Level window's Effects and Sky sections), with HDR on: **Times white** for a look, a gun's flash, the sun or the moon, and **Compare: the left half without HDR**.
- **`tools/hdr_survey.py`,** about a minute and a half: all stages with and without HDR in one stopped run, the sun or moon of each, and 28 blasts and fires frame by frame. What's over white is in false colors beside each picture (`build/hdr_survey/index.html`). It watches the game's log for when to look, so a slow start is no failure.
- **It fails when it should:** on a build with the mistake below, on a sun of 8 times white, and on a stage with a wall lit past white.

**A mistake it found:** the flash a sand explosion goes off with was 9.6 times white, not 4. Its color is tinted by up to 1.5, and the tint came after it was made brighter; without HDR it was cut off at white, so it had never shown. Those of dirt explosions are tinted as much, so they were too bright too. The user's look at H1 was with it. The tint comes first now, and without HDR the shader gives the same as before, tints and all, to a millionth.

**How bright each is now,** the most in its life: sun 3.95, moons 1.1 to 1.2 (as this looks, at 640 x 360), grenade 3.95, small, medium and large fire 2.1, 4.7 and 4.0, bangalore 4.8, bunker 2.5, dirt 1.9 to 3.8, sand 3.9, fires that burn on 1.4 to 1.6. Concrete, small splashes, strafing and smoke stay at white.

**What it costs** (M5, 1440 lines, 4x MSAA, ray tracing):

| | HDR off | on |
|---|---|---|
| GPU, stopped moments (H1, H2) | 2.2 to 10.9 ms | 0 to 0.9 ms more |
| GPU, a scripted fight in 2_2, on average | 4.7 ms | 5.1 ms |
| The same, its worst second (two runs, the second with more smoke) | 8.6 ms | 10.7 ms |
| Showing the picture at 6400 x 3600 | 1.2 ms | 1.1 ms |
| The window's three buffers at 6400 x 3600 | 267 MB | 530 MB |
| The picture | | 109 MB more |

It holds 60 fps at the Dell's size. Drawing the window at the panel's own 3840 x 2160 would take 191 MB with HDR, less than it has without now. It wasn't needed, and changes how the picture is scaled.

**Checked at the end:** the survey; `smoke.py --draw-check` with ray tracing, and `--rewind`, all 19 stages with HDR on; the ten test programs; the debug build with Metal's validation at 1440 lines (a fight in 5_4 and on into 3_2, a death in 1_1, sand explosions with the editor open, the menus without HDR). Without HDR, 1_1, 2_3, 3_2 and 5_3 against `build/hdr-reference`, to the last pixel.

## Switches (development)

| Switch | What it does |
|---|---|
| `FRONTLINE_HDR=0\|1` | Over the setting |
| `FRONTLINE_HDR=split` | Only the picture's right half goes over white |
| `FRONTLINE_HDR=show` | What's over white in false colors (blue just over it, green twice, yellow three times, red four and more), the rest in gray |
| `FRONTLINE_HDR=alternate` | With and without by turns, a second of `FRONTLINE_PERF`'s each |
| `FRONTLINE_HDR_HEADROOM=<times>` | Instead of the screen's, which headless has none of |
| `FRONTLINE_HDR_CARD=1` | A test card over the picture's upper half |
| `FRONTLINE_HDR_SWAP=<seconds>` | The Mac app: the window takes the picture in HDR and as without it by turns, and its title says which |
| `FRONTLINE_DISPLAY_DUMP=<folder>` | With HDR, each picture as a `.pfm` too, with what's over white |
