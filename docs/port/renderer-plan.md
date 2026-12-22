# E2: the renderer off GX

Hand-maintained. The design is [architecture/0006](../architecture/0006-renderer.md); this is the steps, what each found and the numbers.

## The user's decisions (2026-12-21)

- **Everything moves off GX,** HUD, text, fades, menus and movies too, and the GX layer is deleted.
- **Groundwork only.** HDR output, shadow maps, MetalFX and ray tracing get their own plans.
- **Each part matches today's picture first,** then may take improvements that became free.

## Steps

| Step | What | State |
|---|---|---|
| E2.0 | Switches, the comparator, the picture check, the state trace, the baseline | done 2026-12-21 |
| E2.1 | Textures read once, when the game says they're made | done 2026-12-21 |
| E2.2 | The world, batched | done 2026-12-21 |
| E2.3 | Props, characters and the weapon in hand | done 2026-12-21 |
| E2.4 | Particles on the GPU | done 2026-12-21 |
| E2.5 | Sky, decals, tracers, blob shadows, the muzzle flash sprite | |
| E2.6 | 2D and movies | |
| E2.7 | The frame's passes, and GX deleted | |
| E2.8 | Float color, motion, the HUD's layer, a second view | |
| E2.9 | Free wins | |

The user plays a firefight after E2.4, the menus and a movie after E2.6, split screen and a whole mission before GX goes, and each of E2.9.

## E2.0: groundwork (2026-12-21)

Nothing on screen changed.

### The order bins draw in

The same on every stage. What a frame doesn't have is left out:

1. Sky
2. World, opaque
3. Props, opaque
4. Characters
5. World, blended
6. Blob shadows
7. Decals
8. Props, blended
9. Tracers
10. Particles
11. 2D made to go before the weapon (the muzzle flash)
12. The depth cleared, then the weapon in hand
13. The other 2D by its priority, then fades

### What a bin takes from whatever drew before it

From 19 stages, 30 s each, walking and firing:

| Bin | Takes | So the scene |
|---|---|---|
| Particles, tracers | The level's fog, on every stage they drew on: the blended world sets it again after the characters turned it off | gives them the fog |
| Decals | The same fog, except on 6_2, where some had none | gives them the fog always (E2.9) |
| Decals | The light channel of the last piece of world drawn: 30 of 7,363 draws were lit by a light near that piece | leaves them unlit; expect the picture check to show those |
| Sky, 2D | The last frame's fog, or none. Neither should show it, being drawn at a depth nearer than the fog starts | gives them none; the picture check will tell |
| Particles, tracers | Decals' alpha test, which passes everything | gives them none |

The plan guessed that particles lose their fog depending on what's in view. They didn't on any stage.

### What rounding does

`smoke.py --picture-check --nudge`, 19 stages: the numbers and what they decided are in [0006](../architecture/0006-renderer.md). In short: bones stay relative to the object, and clusters are what counts as a difference.

### The baseline

`python3 tools/render_bench.py` on an M5, release build, 1080p at 16:9, 4x MSAA, 2x draw distance. Milliseconds a frame, on the game thread's own CPU clock except the particles (by the clock on the wall) and the GPU. Drawing is submit (the draw half of the game loop) and link (the render list handing it to the renderer).

| Stage | | Game thread | Drawing | Submit | Link | Particles | GPU | GX draws | Native draws |
|---|---|---|---|---|---|---|---|---|---|
| 6_1 | the landing | 5.54 | 5.11 (92%) | 0.21 | 4.90 | 4.08 | 4.85 | 455 | 970 |
| 5_4 | still | 3.66 | 2.45 (67%) | 0.22 | 2.23 | 0.00 | 5.97 | 13 | 687 |
| 5_4 | fighting | 3.40 | 2.00 (59%) | 0.16 | 1.83 | 0.45 | 5.31 | 115 | 474 |
| 3_3 | still | 3.59 | 2.78 (77%) | 0.11 | 2.67 | 0.53 | 4.95 | 623 | 1,090 |
| 3_3 | fighting | 3.63 | 2.85 (78%) | 0.10 | 2.75 | 0.71 | 4.62 | 842 | 1,048 |
| 1_2 | still | 5.08 | 4.19 (83%) | 0.40 | 3.79 | 0.05 | 6.46 | 82 | 3,115 |
| 1_2 | fighting | 4.88 | 3.98 (82%) | 0.40 | 3.58 | 0.05 | 6.54 | 78 | 3,010 |

- **A firefight doesn't change the picture much:** drawing is 59–83% of the game thread either way.
- **Nearly all of it is link.** Culling and queueing take 0.1–0.4 ms, so the scene can keep them as they are.
- **The two targets are different stages.** Particles are most of the landing; world and prop draws are most of 1_2.
- 60 fps throughout: the game thread is busy for 3–6 of its 16.7 ms. E2 makes room for what comes after it; it won't show as more frames.
- 6_1's first seconds are its intro screen, so they're left out. The run ends before play on the beach starts.

The game thread's times vary a lot between runs: see E2.1.

### Checked

- **`smoke.py --draw-check`:** boot and 19 stages, 45 s each: all pass, and drawing changes nothing in the game.
- **`smoke.py`:** 19 stages, 35 s each: all pass.
- **Tests:** aitest, datacheck, installertest, limitertest, ostest, scenetest (new), sighttest, textest.
- **The comparator** finds what it should: on 4_3 a nudge in world steps gives 554 of 2,460 frames clusters, four steps of the distance give none.
- **Not checked:** the picture against the build before. No part is drawn by the scene yet, so the only change to drawing is the hooks around it.

## E2.1: textures read once (2026-12-21)

The renderer hashed every texture a frame draws once a frame, to notice one that changed. Now the game says when a texture is made (`NativeTextureMade`, from `CTexture::Set` and the level's and props' `InitMaterial`), and it's hashed once, at its first draw.

- **The rule:** each texture made gets the next number. A decoded texture is good for every one made before it was last hashed. Memory used again comes with a higher number, which has it hashed again. Nothing has to be told when a texture is freed.
- **Movies** rewrite their planes in place, so they don't say so and are still hashed every frame.
- **Still decoded at the first draw,** not at load: a level's replacement PNGs would all be read before it starts otherwise.
- **Left for E2.2:** the GPU's table of materials, which the plan had here. The batched world is the first to read it.

**Checked:** `FRONTLINE_GX_TEXCHECK=1` hashes at every draw and compares.
- Boot, menus and all 19 stages for 42 s, a new game's briefing, long walks, and a reboot in place into another stage: no texture changed after it was made. The renderer binds the same textures as before, then, so the picture is the same.
- A texel changed on purpose is reported from the next draw on; changed and made again, it's read again once and nothing is reported. Memory was never used again with other texels in the runs above, so this is what tests that half.

- The unit tests, boot, and `smoke.py --draw-check` on all 19 stages, 40 s each: all pass.

**What it saves:** the hashing itself, timed on 1_2 (155 textures a frame) and 3_3 (230): 0.13–0.21 ms a frame, now none in a level. That's 4–6% of the game thread at best, and too small for `render_bench.py` to show.

**The benchmark is noisy.** The same build measured 2.9 ms in one stretch of 1_2 and 5.3 in another, doing the same work, probably from the clock the thread's core runs at. So tables from different runs, the baseline's too, only show differences of about a factor of two. For less, time the piece of code itself. E2.2 should look for a steadier measure first, like instructions or cycles.

## E2.2: the world, batched (2026-12-21)

The scene renderer draws the level (`platform/src/render/world.mm`), with shaders of its own (`scene_shader.cpp`). It's the default; `FRONTLINE_RENDER=old` goes back.

- **Meshes** are made as a compartment loads: under 1.5 ms each. So they're made on the game thread, not another one as planned. All compartments share one vertex buffer, made anew when one is added (about 1 ms).
- **A frame's draw:** `CCptSimpleBin::Link` hands over the queued chunks in the order they would have linked. Their triangles are written as one run of indices, and a table by chunk says which material and lights each has. A draw ends only where the culling or lit-or-not changes.
- **That's instead of merging neighboring nodes,** as planned: fewer draws, and flat pieces lying on each other keep their order.
- **The material table** (texture and sampler by GPU id) is made each frame for what's in view.
- **For the bins after it,** the GX state is left as the old path left it (fog, and the last texture for untextured props).
- **Lit decals:** a decal no longer takes the light of the last wall drawn (E2.0's table).

### What it had to match

- **Each shader stage keeps the math mode of the one it replaces:** positions strict, pixels fast. With strict pixels, leaves' edges differed, their alpha being right at the test.
- **Triangles, not strips.** The blob shadows redraw the floor through the old path as triangles and need the very same depths, and a strip's triangles differ in the last bits. After E2.5 moves the shadows, strips would do.
- **Fog and filter are compiled in** (function constants). Decided per pixel, they cost 0.7 ms of GPU at 4K.

### Checked

- **`smoke.py --picture-check`,** 19 stages, 38 s each, blob shadows and flash lights on: no pixel off by more than 8, about 39,000 frames. The same with 4x MSAA, at 720p, 21:9 with 4x draw distance, a level tint, a test light on the walls, and a reboot into another stage mid-run. With 4x MSAA on 1_1, one frame of 1,620 had a cluster of 4 pixels.
- **It sees mistakes:** with the lights dimmed or the tint left out, it fails.
- **What later bins inherit,** old path against scene (`FRONTLINE_RENDER_TRACE`): the same on 5_4, 1_2 and 6_2, but for the lit decals.
- Unit tests, boot, and `smoke.py --draw-check` on 19 stages: all pass.
- **Not covered:** a compartment streaming in during play. No stage did in any run; all load theirs at the start.

### What it saves

Old and scene by turns of 5 s in one run (`FRONTLINE_RENDER=alternate`), 1080p at 16:9, 4x MSAA, 2x draw distance. Draws are all the native ones, props and characters too; link is all of it as well.

| Scene | World's CPU | Native draws | Link's instructions | Game thread |
|---|---|---|---|---|
| D-Day, reaching the beach (150k triangles) | 2.0 ms → 0.57 | about 4,100 → 600 | (particles vary too much) | |
| D-Day, on the beach (57k) | 1.8 → 0.3 | about 1,900 → 83 | | |
| 1_2, still | 2.46 → 0.42 | 3,117 → 190 | 14.5 M → 5.0 M | 5.4 ms → 2.8 |
| 3_3, still | 1.44 → 0.34 | 1,090 → 21 | 10.4 M → 6.1 M | 4.0 ms → 2.8 |

- **Against the goals:** the world itself takes 18 draws on 1_2, 6 on 2_1 and 9 on 5_4 (goal: under 100). The CPU goal, 0.3 ms on D-Day, is met on the beach but not at its widest view.
- **GPU:** the same within the noise, at 1080p and 4K.
- Most of what's left is writing the indices. Strips (after E2.5) are a third as many.

`FRONTLINE_PERF` counts the game thread's instructions now, which barely change between runs of one scene, unlike its milliseconds.

## E2.3: props, characters and the weapon in hand (2026-12-21)

The scene renderer draws them (`platform/src/render/objects.mm`). `FRONTLINE_SCENE_PARTS=world` goes back to E2.2's state. The only 3D still going through GX after it is the sky, particles, decals, tracers, blob shadows and the muzzle flash sprite.

- **Meshes** are made as the files load (`NativePropLoad`, `NativeSkinLoad`), one for a prop's chunk or a character's part, into blocks of GPU memory.
- **A thing is described once a frame** (`NativeObject`): its id, its place in the world, its bones relative to it, its lights. Before, every piece came with its own copy, already times the camera.
- **A piece is one draw,** whose instance number says which thing it's of and with which material. Little is set between draws but the culling and the shader. A character's part is 7 to 10 lists of up to ten bones each; now it's one draw.
- **Faces** blend on the CPU as before, into plain vertices (`DMMorphBlend`). Only the old path makes a GX list of them, when it draws.
- **Gone:** the matrix caches (128 slots), the pool of 32 texture remaps nobody checked, and `DMClusterObject_T`. This frame's matrices are in the render list's memory.
- **Ids:** `CScene` numbers a node as it's added (`m_drawId`, a word every node had unused), and what a node draws besides itself has a slot (`DRAW_SLOT_*`; a tank's part its address). `FRONTLINE_SCENE_IDS=1` finds things without one, or two with the same. E2.8's motion will read them.
- **Bones** are combined as planned, on the CPU: bone, then world, then camera, to the last bit as the game's own math.

### What it had to match

- **The GPU picks a texture's level across triangles of one draw.** One draw for a whole part changes a pixel or two a frame along the seams where its lists met. So the picture check draws the lists one by one (`Mesh::ends`), and play doesn't. How it was found: both paths painted their coordinates and depth, then their light, instead of the picture, and those matched.
- **A prop can be in two passes** (its glass blended, the rest not), with a number in each. The first version used the first pass's number in the second: car windows, bare trees and hair were missing, and the picture check failed 11 stages.

### Checked

- **`smoke.py --picture-check`,** 19 stages, 38 s each, with corrected lighting, flash lights and blob shadows: all pass. Of 73,000 frames 5 had a cluster, of 4 pixels; at most 0.8 pixels a frame were off by more than 8.
- **On one or two stages each:** the original lighting, a test point light, 4x MSAA at 720p, 21:9 with 4x draw distance, and a reboot into another stage mid-run.
- **It sees mistakes:** dimmed ambient light, faces left unblended, and props drawn lit that aren't all fail.
- **Ids:** none missing or shared on any stage.
- **`smoke.py --draw-check`** on 19 stages, boot, and the unit tests (scenetest covers the decoding and the matrices now): all pass.
- **Not covered:** two to four players. The multiplayer maps can't be warped into. Bodies and faces there used to draw grouped by texture, and now draw player by player. That goes with the split screen session before E2.7.

### What it saves

`FRONTLINE_SCENE_PARTS=world` against the default, side by side: 1080p at 16:9, 4x MSAA, 2x draw distance, standing still, the last 8 s of each run.

| Scene | Props' CPU | Characters' CPU | Native draws | Game thread's instructions |
|---|---|---|---|---|
| 5_4, about 14 soldiers | 0.23 ms → 0.08 | 0.59 → 0.06 | 624 → 240 | 13.0 M → 6.0 M |
| 4_1, the street | 0.16 → 0.09 | 0.78 → 0.07 | 384 → 105 | 27.2 M → 20.5 M |
| 6_1, D-Day | 0.15 → 0.04 | 0.20 → 0.03 | 1,056 → 466 | 107.6 M → 94.9 M |

- **GPU:** the same within the noise.
- **What's left on D-Day** is mostly particles: E2.4.
- A texture is still read at its first draw, so something new coming into view can hold up a frame (up to 60 ms measured), as before.

## E2.4: particles on the GPU (2026-12-21)

The vertex shader works the particles out (`scene_shader.cpp` `ParticleCorner`, `platform/src/render/particles.mm`).

- **A system is handed over once** (`NativeEmitter`): its ranges, its place, the camera's axes in its space, and 16 bytes for each emission still alive (its seed, how far through its life it is, its age, and the system's age when it came out). `CParticleSystem::Describe` makes it, and the old path draws from the same.
- **The random numbers** are the original's. Each particle takes 11, so the shader jumps to particle *n*'s by doubling the generator's two terms up: a handful of steps. The CPU does the same from one emission to the next.
- **A system is one draw,** far to near as before. The blend is the only thing set between them.
- **Fast smoke** needs to know how much of the screen the particles cover, and the CPU has no corners to add up any more. It works out about 256 of them, different ones each frame, and smooths the result over some ten frames. Without the smoothing, one puff at the camera counts for 80 others, and the buffer would have switched 12 times in one landing where the exact count never does; with it, none.
- **Still from the GX state:** the fog (the level's, on every stage) and the depth test.

### Something E2.3 had missed

With 4x MSAA, soldiers differed from the old path by up to 100 pixels a frame along the edges of their triangles. E2.3 only tried MSAA on two stages. The cause was the number that tells a pixel which thing it's of, passed as `[[flat]]`: with a flat value the GPU doesn't shade an edge's pixel once for the triangles that meet there, so each lights it past its own edge. It's passed interpolated in screen space now, where a constant stays exact (`SAME_ALL_OVER`), and that's down to 0.1 pixels.

### Checked

- **`scenetest`:** 400 made-up systems, 91,086 particles, through the shader's own function on the GPU against a copy of the original's loop: every color the same, 87% of the particles bit for bit, the worst corner 0.00006 units off (`sin` and `cos`, on turning ones). The sampling too.
- **`smoke.py --picture-check`,** 19 stages, 38 s each: all pass, twice (the second with corrected lighting, flash lights and blob shadows). No stage was worse than in E2.3.
- **The particle buffer, ambient occlusion and the grade,** which `verify` leaves out: `FRONTLINE_FREEZE_AT` stops the game, and `alternate` draws the same moment both ways. On D-Day's landing they're the same but for some 100 values, off by 1.
- **The other two blends** (adding, subtracting) didn't show on any stage in 40 s, so they were forced on both paths: the same.
- **It sees mistakes:** particles dimmed or moved fail.
- `smoke.py --draw-check` on 19 stages, boot, and the unit tests: all pass.
- **With 4x MSAA at 720p,** 15 of 19 stages pass. 2_1, 2_2, 3_2 and 5_2 are over the limit (up to 373 of 4,440 frames with a cluster), at 2 pixels a frame or fewer. On 5_2 it's the weapon in hand: up to 8 pixels, at most 24 of 255 off, on hair-thin triangles. Probably the rounding of a multiplication and division by the texture's size that the TEV shader does and this one doesn't: adding them made 5_3's weapon exact in E2.3. Left as it is.

### What it saves

E2.3's state (`FRONTLINE_SCENE_PARTS=world,props,characters,weapon`) against the default, one after the other: 4K at 16:9, 4x MSAA, 2x draw distance.

| Scene | Particles' CPU | Their draws | Game thread's instructions | Game thread |
|---|---|---|---|---|
| D-Day's landing, 17,600 particles | 5.0 ms → 0.08 | 557 → 25 | 100 M → 6.3 M | 5.7 ms → 2.0 |
| 3_3, 770 particles | 0.95 → 0.07 | 723 → 3 | 8.5 M → 4.0 M | 2.6 → 1.7 |

- **The goal** was under 0.2 ms.
- **GPU:** the same within the noise.
- D-Day's smoke at its full count (E2.9) costs the CPU nothing now.

## Switches (development)

| Switch | What it does |
|---|---|
| `FRONTLINE_RENDER=old\|scene\|verify\|alternate` | Who draws: the GX path, the scene for the parts it has (default), both and compared, or by turns of 5 s (`platform/src/render/mode.h`) |
| `FRONTLINE_SCENE_PARTS=world,props,...` | Only these of the scene's parts |
| `FRONTLINE_VERIFY_NUDGE=<steps>[w]` | With `verify`: what rounding alone does to the picture |
| `FRONTLINE_RENDER_TRACE=1` | The order bins link in and the GX state each draws with |
| `FRONTLINE_NATIVE_VERIFY_DUMP=<folder>` | Also with `verify`: the first dozen frames with a cluster, both pictures and their difference |
| `FRONTLINE_FREEZE_AT=<seconds>` | Stops the game from then on, still drawn. With `alternate` and `FRONTLINE_DISPLAY_DUMP`, compares what `verify` leaves out |
| `FRONTLINE_SCENE_IDS=1` | Reports a drawn thing without an id, or two with the same |
| `FRONTLINE_GX_TEXCHECK=1` | Hashes textures at every draw and reports one that changed though it was taken to be the same |
| `FRONTLINE_PERF=1` | Has a "game thread" line now: the thread's own CPU time, and how much of it draws |

`tools/smoke.py --picture-check` runs `verify` on every stage. `tools/render_bench.py` makes the baseline's table.
