# GR1: ray tracing

Hand-maintained. **Approved 2026-12-24, complete 2026-12-25** (decision: [0018](../architecture/0018-ray-tracing.md)). A ray asks the GPU what a line from here meets first. That gives shadows and reflections of what's really there, on or off the screen.

## The user's decisions (2026-12-24)

- **Effects on top of the painted light.** The levels keep the light in their vertex colors; no relighting.
- **Two effects:** gunfire and blast light that casts shadows, and reflections. Not sun and moon shadows (GR4), and not contact shading (the Ambient occlusion setting stays).
- **Reflections on water, glass and metal,** restrained. No wet streets.
- **60 fps at 1440 lines with 4x MSAA** on the M5.

## Steps

The user commits after each, and looks at R1, R2, R3 and R5 before the next.

| Step | What | State |
|---|---|---|
| R0 | The setting, the scene for rays, the picture drawn by rays as a check, what it costs | done 2026-12-24 |
| R1 | Gunfire and blast light with shadows | done 2026-12-24; made stronger the same day at the user's wish, approved |
| R2 | Water reflects the level, in all nine stages with new water | done 2026-12-24, approved |
| R3 | Glass and metal in 4_1, helmets, the guns in hand | done 2026-12-24; made smooth and the guns less shiny at the user's wish, approved |
| R4 | The editor's Reflections section, `tools/rays_survey.py` | done 2026-12-24 |
| R5 | Glass and metal in the other 18 stages | done 2026-12-25, approved |
| R6 | Speed, all checks, an ADR, ROADMAP, the setting's default | done 2026-12-25 |

**Budget** (M5, 1440 lines, 4x MSAA): at most 4 ms more on the GPU and 1 ms more on the game thread, and under 13 ms of GPU in the worst second. If it's over, in this order: no rays for faint reflections, a shorter reach for soldiers and props, one ray for every two pixels of far water.

## How it works

- **The setting** (Ray tracing, off unless chosen) is there on chips that trace in hardware, M3 and later. It has Corrected lighting and Flash lighting on, since it needs every light by itself at each pixel.
- **The game draws props and soldiers once more,** as for the key light's view: `NativeDrawRayView` (`game/render/RayView.cpp`), 100 units each way around the player. `objects.mm` collects them instead of drawing. That view's eye space, the world's axes with the camera in the middle, is the rays' space.
- **The level** is handed over once, as it loads: `NativeStrip` says what each strip is drawn with. Only what texture swaps show is asked for each frame.
- **The structures** (`platform/src/render/rays.mm`): one for each kind of level surface (one-sided, with holes, see-through) over all compartments that show, one for each prop's mesh, one for each soldier, fitted to his pose each frame. One over all of them is made each frame.
- **The shaders** (`rays_shader.cpp`): `TraceSolid` finds what's met first, `RaySurfaceAt` gives its color as the picture has it, `OverBlended` lays the see-through things before it over that, and `RayFog` is the picture's own fog for that distance.
- **Lights** (`TraceLights`, `rays_lights`): as a frame begins, if any of the scene's lights show, a ray from the camera finds what's seen at every second pixel each way, and from there one goes to each light in reach. The answers are kept in a texture, evened out in blocks of four, and the shaders that light walls, props and soldiers look them up. The weapon in hand asks once for each light, from the eye.
- **A light has a size** (`CLight::m_size`): what's nearer to its middle than that doesn't shade it, like the lamp around it or the barrel that blew up. Blasts are big, so their shadows are soft.
- **Lights stay out of walls** (`BeforeWall`, `FlashLights.cpp`): a flash is put ahead of the gun, which close to a wall was behind it.
- **On the level a light now ends** at one and a half times its radius (`NATIVE_LIGHT_REACH`), and every chunk within that has it. Without rays it goes on as far as the chunks do that are within its radius.
- **Flashes are stronger than without rays** (`kTraced` and `kPlain`, `FlashLights.cpp`), where they'd shine through walls. They may be brighter than 1, which the lights on the disc can't: a lit surface goes up to 1.7 times its texture, keeping most of the light's color (`Outshone`, `scene_shader.cpp`).
- **What faces away from a light** by more than about 25 degrees is dark, whatever its smoothed normal says.
- **Water** (`BeginWaterMirror`, `rays_water`): before the picture, the water draws how its surface lies at every second pixel each way (`water_lies`, with the picture's own waves). From each place that shows, one ray goes the way it mirrors, and `Mirrored` (`water_shader.cpp`) looks the answers up. Where a ray meets nothing, the sky is mirrored as before.
- **Rough water smears** what's mirrored, up and down the most, and the more the farther away it is: read from smaller copies of the answers, so nothing is random and nothing needs cleaning up.
- **Lamps are mirrored 13 times as bright** as they're painted (`kLampsOver`), since a painted lamp is no brighter than a white wall. The disc's upside-down lamps under 2_2's canals are hidden with rays on.
- **Leaves count as solid** to rays for what's mirrored when over half opaque, and one search finds all: that's what made 1_1's woods affordable.
- **What may have holes** is asked about by functions of ours (`rays_hole`, `rays_leaf`) that an `intersector` calls, and each such triangle of the level has what they need with it (`RayLeaf`). See R6.
- **Glass and metal** (`ShinePass`, `rays_shine`): `content/levels/shine.json` names the textures that shine by what's in them, says what kind each is (glass, paint, steel, gun, ...), and where only a part does: panes in a brick wall, or what's gray and not the wood (`shine_file.h`). As the picture is drawn, each pass draws its shiny things into a half-size one too (`world_lies`, `object_lies`), and before the frame's commands go the rays are traced from there. The picture's shaders lay the answers over the color (`Shone`).
- **Guns, helmets and other small metal** (`MirrorAround`, `rays_around`) look it up instead: everything around each is traced once a frame into a small cube, 128 pixels a side for the gun in hand and 32 for the others, with smaller, blurrier copies. Each pixel of the picture then reads it by the way it faces (`ShoneAround`), so it's as fine as the picture. A rounded edge takes all of what it faces, not one point of it. At most 32 a frame, the ones that look largest; under about 10 pixels, none.
- **Metal only adds what it mirrors:** its shine is painted into the disc's textures already, and covering that dulled it. What's painted dark (the gaps in a gun) mirrors nothing.
- **On what's round** a pixel sees much farther round than on what's flat, so it's blurred over fewer pixels, and small lamps are spread over a few.
- **What's mirrored is lit by flashes too** (`RayLit`), without their shadows.
- **Rays read the disc's textures,** never the replacements: a stage's worth of those could be over a gigabyte.
- **Faces are at rest:** blending expressions a second time was 62% of what the view cost the game thread on D-Day.
- **Not in it:** the weapon in hand, stickers, particles, and the disc's water where ours is drawn.

## R0: what was found (2026-12-24)

**The whole picture by rays, against the normal one** (`FRONTLINE_RAYS_CHECK`), 720 lines, each stage's start:

| Agrees | Stages |
|---|---|
| over 99.9% | 3_2, 3_3, 5_1, 5_2, 5_3, and most of 6_1's crossing |
| over 99% | 1_2, 1_3, 1_4, 2_2, 2_3, 3_1, 4_1, 6_2 |
| 97.7 to 98.9% | 1_1, 2_1, 5_4 |
| 94 to 97% | 4_2, 4_3 |

What's left looks like leaves far off: the picture reads smaller copies of their textures, thickened so they don't vanish, and a ray reads the full one. In motion (walking, firing, enemies killed, six stages, 27 to 40 s each) the means are 98.0 to 99.97%. The worst seconds are off in color, not in place, and most fall when guns fire, whose light on the walls rays don't add yet.

**Mistakes the check found:**
- **One-sided walls were hidden from the wrong side.** It didn't show in 4_1, and left 3_1 with 3% agreeing.
- **The fog was too thick.** The game's fog goes by the depth on the screen, under a projection that reaches 100 times past the far plane, so it isn't the distance it's set by.
- **Rays saw things past the far plane,** where the picture has sky.

**What it costs** (GPU kept busy, one run each; milliseconds a frame):

| | GPU, off | on | Game thread, off | on |
|---|---|---|---|---|
| 4_1, 11 soldiers moving | 2.8 | 3.1 | 0.6 | 1.0 |
| 5_4, 15 moving | 3.4 | 3.5 | 0.45 | 0.8 |
| 1_1 | 4.0 | 4.0 | 0.3 | 0.4 |
| 2_2 | 2.2 | 2.3 | 0.8 | 0.9 |
| 6_1, the landing, 27 moving | 3.8 | 4.0 | 0.8 | 1.4 |

- **That's the scene alone:** nothing is traced yet with only the setting on. It holds 86 to 135 MB; the program's whole memory grows by 60 to 110.
- **Fitting soldiers' structures** to a new pose takes about 40% of the time of making them again. Each is made again after 120 times.

**What tracing costs:** a ray for every pixel at 1440 lines (3.7 million), colored, with what's see-through:

| | More than without, ms | A ray, ns |
|---|---|---|
| 4_1 | 8 to 9 | 2.3 |
| 5_4 | 10 | 2.8 |
| 1_1, looking into the woods | 25 | 6.7 |

- **Most of it is the first question.** Coloring adds about 1 ms of the above and the see-through things another.
- **The woods are dear** because 1_1's trees are see-through surfaces, many in a row, and each has to be asked about. Shadows skip them. For reflections in 1_1's canal it needs an answer in R2: fewer of them, or leaves taken as solid.
- **So the budget buys** about 1.2 to 1.5 million rays a frame, a third of the picture, and half that in woods. That should fit water and glass; it wouldn't fit a ray for everything.

**Checked:**
- `frontline_scenetest`: 20,000 rays at 300 triangles, half of them mirrored, against going through them one by one: none wrong. A soldier's vertices as the GPU poses them.
- **The check can fail:** without the compartment in view it says 0%.
- **Off is as before:** against `build/rays-reference`, stopped at one moment. Eight of the 19 stages have no cluster of pixels off, three of those to the last bit. In the other eleven no two runs stopped at the same moment, and the builds differ by about as much as runs of one build do. That includes D-Day's ride, so it's no proof there.
- `smoke.py --draw-check` with rays on, all stages: passes, and `--rewind` too. All test programs pass. Metal's validation on seven stages: silent.
- **The debug build** at 1440 lines with the replacement textures and all lighting on: a warp from 2_2 to 4_1, a death in 1_1 and D-Day's landing.
- **The setup screen,** drawn off screen: the row is there, and Lighting and Flash lighting go gray with it on. Nobody has clicked it in the app.

## R1: gunfire and blast light (2026-12-24)

Before and after: `build/rays-r1/before-after.png` (gitignored).

**Nothing shines through walls any more.** In all 19 stages a magenta lamp was put 1.5 units behind the wall ahead, and the game stopped (`FRONTLINE_LIGHT_AT=behind,...`, with and without shadows by turns). Up to 21% of the picture loses magenta it shouldn't have had (5_3's closed doors), and none gains any. What's left was looked at in four stages: 1_2's is in the room behind the slats, where the lamp is, and the other three have none.

**The first design was thrown out.** The shaders traced as they drew, which is for every surface at a pixel, the hidden ones too, up to four rays a light. One blast took hundreds of milliseconds, until the GPU gave up on the frame and refused all that followed: a frozen picture. It only showed at 1440 lines with MSAA. Frames now report GPU errors in the log.

**What it costs** (M5, 1440 lines, 4x MSAA, GPU kept busy):

| | More on the GPU, ms a frame |
|---|---|
| No lights in view | nothing but the scene (R0) |
| 5_4's four lamps | 2.1 |
| A blast 7 units ahead, held: 4_1, 2_2, 1_1 | 1.9, 3.0, 3.6 |
| The same in 5_4, with its lamps and pines | 6.4, to 10.3 in all |
| Seven more lights in 5_4 at once, more than its scripted fight had | 10.8, to 17 in all |

- **In scripted fights** (3_3 and 5_4, 28 s, firing and grenades) the lights take 0.1 to 2 ms a frame, averaged over each second, and 7 ms in the worst single frame. 5_4's heavy seconds, 13 to 21 ms, are smoke at the camera: without rays they were as heavy or heavier.
- **5_4's blast is over the 4 ms** meant for it, for the half second it burns. Its pines are leaves with holes, and a ray has to look at each. One ray a light instead of three made no difference.
- **The game thread** pays 0.1 to 0.5 ms more, the scene included.

**Checked:**
- `frontline_scenetest`: 24,492 places, lit and in shadow, against triangles gone through one by one: none wrong, and none of the 22,091 pixels told wrongly.
- **Off is as before:** with flash lighting on and a test light, no cluster of pixels off in 1_1, 3_2 and 3_3. In 2_2, 5_1 and 5_4 runs never stopped at quite the same moment.
- `smoke.py --draw-check` with rays on, all stages, and `--rewind`: 18 stages, and 4_1 again by itself, whose log had one line printed into another. The draw check caught one mistake: a light's number was kept on the light while drawing.
- **The debug build** at the user's settings: fights in 5_4 (with Metal's validation), 3_3 and on into 2_1, and 4_3 with a death.
- **Not played by hand,** and how strong the flash lights are is still a first guess from 2026-11-16.

### Stronger (2026-12-24)

The user liked R1 and asked for more. Before and after: `build/rays-r1/stronger.png` (gitignored).

| With ray tracing | Before | Now |
|---|---|---|
| A shot: reach, frames, brightest | 7 units, 4, 1.0 | 12, 6, 1.9 |
| A blast: reach, frames, brightest | 3 times how far it hurts (10 to 36), 26, 1.0 | 4.5 times (16 to 50), 40, 3.5 |
| The brightest a lit surface gets | its texture | 1.7 times that |

- **Why it was weak on walls:** the level's lights were bytes, so none could be brighter than white, and what's lit was cut off at its texture.
- **What it costs:** a blast 7 units ahead, held, takes 2.3 ms more in 4_1, 2.9 in 2_2, 4.2 in 1_1 and 6.5 in 5_4 (10.0 in all), at most 0.6 more than before. The lights of 5_4's scripted fight take 0.6 to 1.7 ms, averaged over each second.
- **Rays aren't asked for** where a light is too faint to tell (`WorthAsking`, `rays.mm`), which goes by how bright it is now.
- **In 2_1 the lamp behind the wall** still shows as a patch at 1.5 units, and not at 2.5: the ground that's drawn isn't quite the ground that's walked on, so it wasn't buried.
- **Checked:** the unit tests, `--draw-check` on all stages, `--rewind` on five, and the debug build at the user's settings (fights in 5_4 with Metal's validation, 3_3 and on into 2_1, a death in 4_3). With rays off, 3_2 is as before to the last bit; 1_1 and 3_3 differ no more than two runs of the old build do. Not played by hand.

## R2: water (2026-12-24)

Before and after: `build/rays-r2/before-after.png`, and an explosion by a canal in `build/rays-r2/blast.png` (gitignored). `around` in `content/levels/water.json` (**Surroundings** in the editor's Water section) says how bright what stands around the water is in it; 1.5 everywhere for now.

**What it costs** (M5, 1440 lines, 4x MSAA, GPU kept busy, the views with the most water; ms a frame):

| | GPU, off | on |
|---|---|---|
| 2_1 | 2.5 to 2.7 | 4.0 to 5.9 |
| 2_2 | 2.4 to 2.5 | 3.7 to 4.5 |
| 1_1 | 2.3 to 3.4 | 3.7 to 4.9 |
| 6_1 | 3.5 to 3.6 | 4.6 to 4.9 |
| 1_3 | not timed | 3.7 to 4.9 |

The mirroring itself is 0.7 to 2.8 of it. The game's instructions a frame go from 6.4 to 8.0 million in 6_1, the scene included.

**Checked:**
- `frontline_scenetest`: 11,591 places of wavy water against triangles gone through one by one: none wrong.
- **No shimmer:** 24 frames in a row from a still camera in 2_1 and 2_2 flicker no more than without rays. With the camera turning (`FRONTLINE_LOOK_FROM`'s fifth number) it's about the same either way in 1_1, 1_3, 2_1 and 2_2; that was before the last changes to the blur.
- **Off is as before:** 1_3 and 2_1 to the last pixel; 3_1 differs no more than two runs of the old build do.
- `smoke.py --draw-check` with rays on, all stages, and `--rewind` on five with water. The test programs.
- **The debug build** at 1440 lines with Metal's validation, all nine stages: silent. (6_2's view there had no water in it; the release build's did.)
- **Mistakes on the way:** the distance of what's mirrored was averaged with the sky's, which left a hard step across a lamp's streak.
- **Not played by hand.**

**What it doesn't do:** the sea in 3_1, 6_1 and 6_2 is too rough or too dark for much to show in it. Seen from below, the water is as before.

## R3: glass, metal, helmets and guns (2026-12-24)

Before and after: `build/rays-r3/before-after.png` (gitignored). 225 textures: 4_1's windows, doors, locomotive, truck, pipes and bar, the staff car, helmets without nets, and all 14 guns with their own look in hand (the carrot rifle has the Gewehr 43's). Guns, helmets, bottles and mugs shine in every stage; the other stages' walls come in R5.

**What it costs** (M5, 1440 lines, 4x MSAA, GPU kept busy; ms a frame, R2's build and now):

| | R2 | R3 |
|---|---|---|
| 4_1's station, two views | 3.3, 2.7 | 3.6, 2.9 |
| 4_1, beside the locomotive, two views | 3.5, 3.9 | 6.1, 5.8 |
| 4_1, a glass door filling the picture | 6.1 | 8.1 |
| 4_1, the office | 6.8 | 7.4 |
| 2_2, a scripted fight, its heaviest second | 9.1 | 11.1 |

**Checked:**
- `frontline_scenetest`: the file, what's wrong in it, the masks, and that `content/levels/shine.json` is right.
- **The water is as it was,** to the last pixel, in 2_1 and 1_3.
- `smoke.py --draw-check` with rays on, all stages, and `--rewind` on four. All test programs.
- **The debug build** at the user's settings: fights in 4_1 and from 3_3 into 4_1 with Metal's validation, and 2_2 with a death: no errors.
- **Off is as before,** to the last pixel, in 4_1 and 1_3.
- **No more shimmer:** 24 frames in a row beside the train, the camera turning, flicker a little less than R2's.
- **Not seen up close:** the staff car and the bar. **Not played by hand.**

**Then made smooth (2026-12-24).** The user liked R3, but in 5_2 the guns were rows of blurry dots, and helmets a little. One ray a pixel met one of the mine's lamps or missed it, where a gun's edge turns past the whole room in a few pixels; and that was at half the picture's size, blurred by its square smaller copies. Hence the cubes above. Before and after: `build/rays-r3/smooth.png`.
- **As strong as before,** and it stays put while walking: four moments 0.03 s apart in 5_2.
- **A little cheaper:** the rays for what shines went from 4.7 to 0.5 ms with a gun in 5_2, and from 2.1 to 0.7 on average in a 2_2 fight; they rose from 2.2 to 2.7 in 4_1's first scene. The whole frame's GPU time is about the same or slightly less (5.9 to 5.6 ms in 5_2, 8.4 to 7.9 on average in the 2_2 fight).
- **That fight's heaviest second is 16 to 17 ms,** before and after, over the 13 meant for it. It's 13.3 with ray tracing off: the smoke covers the picture twice over. For R6.
- **A helmet's cube starts outside the head,** or it mirrors the soldier's own face. Helmets and rifles are drawn as props.
- **Checked:** as for R3, but rewind on 4_1, 5_2, 2_2 and 3_3, and validation in 4_1, 5_2 and 2_2. With rays off, the pictures differ no more than two runs of one build do.

**Then the guns less shiny (2026-12-24),** at the user's wish: `gun` in `shine.json` went from a share of 0.28, rim 0.8 and blur 0.1 to 0.08, 0.3 and 0.22. Half the light (0.14) still looked polished. Helmets and the rest are as they were. What's left on a gun like the StG 44 is painted into its texture.

**Finding a texture's key:** `FRONTLINE_SHINE_TRACE=1` prints each as it's first drawn, and those of the gun in hand; `build/textures/index.json` has them all.

## R4: tuning it, and the survey (2026-12-24)

**In the editor** (developer builds, F1, the Level window's **Reflections**, below Water; `platform/src/editor/editor_shine.mm`), with Ray tracing on:
- **Pick in the picture:** point at a surface to see what it is, and click to choose it, whether it shines yet or not. The gun in hand is in the list: that and what's on the screen come first.
- **Kind:** glass, steel, gun, and so on, or that it doesn't shine. **Its picture** shows where it does: drag over it to mark a part (the panes of a window in a wall), right click to take a mark away. A red ring is where it was clicked.
- **All that's glass** changes every surface of its kind. **Only this one** gives it a number of its own; *as its kind* gives that up.
- **Hold to find it** makes it a plain mirror. **Compare** has nothing shine.
- A change shows in the next frame, with the game frozen too. **Save** writes `content/levels/shine.json` as it was laid out: only what was changed differs.

**How:** the pointer's ray meets a triangle, whose texture's key says what it is (`rays_seen`, `render/shine.h`). The editor hands the game a whole new file (`shine::Preview`), taken over between frames; each texture looks itself up again, and a mask is made again only if where it shines changed.

**`tools/rays_survey.py`:**
- **Before and after,** all 19 stages in about 2 minutes: `build/rays_survey/index.html`. `--of rays` compares ray tracing as a whole, `--at` goes to a place.
- **`--cost`** times the views that showed most. **`--sheets`** lists a stage's textures, those that cover the most first, each beside a view with it, for R5.
- **The guard is 20 of 255,** not the 15% that was planned: what shines is nearly black at night, where 10 more is half as much again and hardly seen. The most now is +15 (1_1's windows, 4_3's).

**Checked:** the file's own test (it's written back to the letter; kinds, own numbers, places, names with quotes); the section by scripted clicks headless (`FRONTLINE_EDITOR_SCRIPT`, which has right clicks now), most of it in the debug build with Metal's validation too; `smoke.py --draw-check` on all stages, `--rewind` on 4_1 and 2_2. The picture is as R3's. **Not tried by hand.** The weapon in hand can't be picked in the picture, only in the list, and water isn't here but in its own section.

## R5: the other 18 stages (2026-12-25)

**264 more surfaces, 489 in all:** some 225 are windows, doors and house fronts, each with its panes marked, so frames, bars and sills stay as they were. The rest is a few cars, kitchens, pipes, a grand piano, a gramophone and the like. Before and after: `build/rays_survey/index.html`, and a selection in `build/rays-r5/` (both gitignored).

**How they were picked:** `rays_survey.py --sheets` from 40 path nodes a stage, then from 130 (11,000 views): 3,300 textures, all looked at by eye, beside a view of each. Only what's clearly glass or polished is in: not rusty or painted iron, wet stone, or floors.
- **3_1 and 6_1 have next to nothing** to add: a bridge at night, and the beach.
- **Left out after a look:** 5_1's green girders and tanks (a haze over them) and 2_3's lion shields.
- **Some textures aren't in the dump** (`build/textures`), like 1_3's and 5_1's big factory windows: `--sheets` has the game write those itself.

**What it brought to light:**
- **A slab of a window with no reflection,** beside a wall one stands against: the rays from the camera met the wall's corner, nearer than the picture begins (`NearOf`). The water's and the lights' had the same.
- **A lamp's halo was a pale disc with a hard edge** in clear glass, being made as bright as the bulb. There it's now as bright as it is dense. Water, helmets, guns and paint are as they were. The lamps in 4_1's hotel door are fainter for it.
- **4_1's station windows** mirror by their panes too now, not over the bars.

**What it costs** (`--cost`, 1440 lines, 4x MSAA, the two or three views of each stage that show most): +0.4 to +3.5 ms in most. **Past the 4 ms:** 1_1 +5.8 (8.5 in all) and 4_3 +4.3 (8.4 in all), where windows mirror trees, whose leaves a ray has to look at one by one. A scripted fight is as it was: 6.5 ms on average in 3_3 (6.7 before), 7.8 in 2_2, whose worst second is still 16. For R6.

**Checked:** the guard on all 19 stages (at most +16 of 255); all test programs; `--draw-check` on all stages, `--rewind` on 1_1, 2_2 and 3_3; fights in the debug build with Metal's validation in 1_1, 2_3 and 3_3. **Not played by hand,** and not every one of the 264 was seen in place.

## R6: speed, and wrapping up (2026-12-25)

**The times given for R1 to R5 left something out.** `FRONTLINE_PERF`'s `gpu` counted the picture's command buffer, not those that trace. It counts all of them now, and agrees with the frame rate when the GPU is kept busy (8.14 ms, 123 fps). With the GPU busy the old figures were off by about 1 ms, since the buffers overlap; at 60 fps they could be off by more.

**2_2's worst second was the Mac saving power.** At 60 fps the GPU is slowed as far as it can be, and the same frame takes up to twice as long. At full speed (`FRONTLINE_RETRACE_RATE=300`) that fight's heaviest second is 8.2 to 8.7 ms, 5.8 without rays; 4.8 and 3.5 on average. At 60 it holds 60 either way.

**What was dear was the leaves.** A ray asks about each one it goes through. Without them, 1_1's window went from 8.1 to 5.7 ms.
- **An `intersector` with functions** in place of an `intersection_query`: 8.2 to 7.0 ms. Apple advises it; the query makes the shader stop for each leaf.
- **What a leaf needs, kept with its triangle** in the structure (`RayLeaf`: where it is in its texture, how opaque, which material), in place of going through four buffers: 7.0 to 5.5 ms.

| 1440 lines, 4x MSAA, ms a frame | Rays off | R5 | R6 |
|---|---|---|---|
| 1_1, windows with trees in them | 2.7 | 8.1 | 5.5 |
| 4_3, the hotel's windows | 3.7 | 8.3 to 9.2 | 6.5 to 7.0 |
| A blast 7 units ahead, held: 5_4, in the pines | 3.9 | 11.8 | 8.8 to 9.2 |
| The same in 1_1 | 4.6 | 11.8 | 9.1 |

**All of ray tracing now adds about 3 ms at most** in the two views of each stage that show it most, all 19 stages (4_3 is the most), and mostly 0.5 to 2. A blast close by is still over the 4 ms, by about 1, for the half second it burns; the whole frame stays under 10.

**None of the plan's cuts were needed:** no rays left out for faint reflections, no shorter reach, no fewer rays on far water. The picture is R5's.

**No more wait at the first shot.** The kernels are made while a stage loads. Before, the first light traced waited for its own, 0.95 s the first time a new version ran. That's 2 s of loading now, once; after that next to nothing.

**Checked:**
- **The picture is R5's:** 19 stages, 6 to 270 views each, against R5's build. Where no two runs stop at the same moment (5_4, 4_2, 1_3), the builds differ as much as two runs of either do.
- **The rays against the picture** (`FRONTLINE_RAYS_CHECK`), all stages: as in R0, 98.2% in 6_1, 95 and 97 in 4_2 and 4_3's woods. It fails with a compartment left out.
- All test programs; `--draw-check` and `--rewind` with rays on, all 19 stages. (2_2's rewind by itself: with both and seven games at once it ran too slowly to get to the last load.)
- **The debug build** with Metal's validation: fights in 5_4, 2_2, 3_3 and 1_1, and the editor's section: silent.
- **Off is as before GR1:** 2_1 to the last pixel. In 1_3 and 4_1 no two runs stopped at the same moment this time; both were the same to the last pixel in R3, and only the rays' own code changed since.
- **Not played by hand.**

## Not covered

- **The player has no reflection:** single player has no body for him.
- **Fire, smoke and tracers** won't be in reflections; the light they throw on walls will.
- **Split screen, iPhone, iPad and Apple TV** have no rays.

## Switches (development)

| Switch | What it does |
|---|---|
| `FRONTLINE_RAYS=0\|1\|alternate` | Over the setting. `alternate`: the scene is made only every other second of `FRONTLINE_PERF`'s |
| `FRONTLINE_RAYS_CHECK=1` | A line each second: how many pixels the rays and the picture agree on |
| `FRONTLINE_SCENE_VIEW=rays\|raydiff` | The picture by rays; or where they differ (red nearer, blue farther, yellow another color) |
| `FRONTLINE_LIGHT_AT=<shot\|blast\|lamp\|behind>,<right>,<ahead>,<up>[,<r>,<g>,<b>][;...]` | Lights that stay, from where the camera is `FRONTLINE_LIGHT_AFTER=<frames>` into a stage (180). `behind`: that far behind the wall it looks at. With `FRONTLINE_FREEZE_AT` and `FRONTLINE_RAYS=alternate`, one moment with and without shadows |
| `FRONTLINE_SHINE_TRACE=1` | Each texture's key as it's first drawn, and whether it shines; `in hand` for the gun's |
| `FRONTLINE_SHINE_SEEN=1` | With the game stopped: which textures the picture has, and how much of each, once the camera rests. A folder instead of the 1: each texture is written there too |
| `FRONTLINE_WORLD_TOUR_OF=rays\|shine` | The picture tour (`game/world/WorldTour.h`) compares ray tracing, or only what glass and metal mirror. `FRONTLINE_WORLD_TOUR_ALL=1` saves every view |
| `FRONTLINE_EDITOR_SHINE=<key>\|<x>,<y>` | With `FRONTLINE_EDITOR_SHOW=1` and `FRONTLINE_EDITOR_LEVEL=1`: the Reflections section with that surface chosen, or the one there in the picture (0 to 1) |
| `FRONTLINE_RAYS_WITHOUT=<n>` | Leaves the n-th compartment out: the check must fail |
