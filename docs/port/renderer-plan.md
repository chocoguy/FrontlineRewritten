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
| E2.5 | Sky, decals, tracers, blob shadows, the muzzle flash sprite | done 2026-12-21 |
| E2.6 | 2D and movies | done 2026-12-21 |
| E2.7 | The frame's passes, and GX deleted | done 2026-12-21 |
| E2.8 | Float color, motion, the HUD's layer, a second view | done 2026-12-21 |
| E2.9 | Free wins | done 2026-12-22, all five kept |

The user plays a firefight after E2.4, the menus and a movie after E2.6, split screen and a whole mission before GX goes, and each of E2.9.

## E2 is done (2026-12-22)

GX is gone. The game describes each frame as a scene, and one native renderer draws it in one pass, from the sky to the HUD. What the graphics features after it need can be asked for: world positions and ids, a float picture, motion, the HUD in a layer, the scene from the key light (E2.8). Each of GR1 to GR4 gets its own plan.

**Never looked at:** split screen with this renderer (warping to its maps crashes, so it takes a match from the menus), and the screens at a mission's end.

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
| Decals | The same fog, except on 6_2, where some had none | gives them what GX has (always the level's: E2.9) |
| Decals | The light channel of the last piece of world drawn: 30 of 7,363 draws were lit by a light near that piece | leaves them unlit; expect the picture check to show those |
| Sky, 2D | The last frame's fog, or none | gives them the same: it does show (E2.5) |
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
- **Triangles, not strips.** The blob shadows redraw the floor through the old path as triangles and need the very same depths, and a strip's triangles differ in the last bits. (E2.5 moved the shadows and tried strips: nothing gained.)
- **Fog and filter are compiled in** (function constants). Decided per pixel, they cost 0.7 ms of GPU at 4K.

### Checked

- **`smoke.py --picture-check`,** 19 stages, 38 s each, blob shadows and flash lights on: no pixel off by more than 8, about 39,000 frames. The same with 4x MSAA, at 720p, 21:9 with 4x draw distance, a level tint, a test light on the walls, and a reboot into another stage mid-run. With 4x MSAA on 1_1, one frame of 1,620 had a cluster of 4 pixels.
- **It sees mistakes:** with the lights dimmed or the tint left out, it fails.
- **What later bins inherit,** old path against scene (`FRONTLINE_RENDER_TRACE`): the same on 5_4, 1_2 and 6_2, but for the lit decals.
- Unit tests, boot, and `smoke.py --draw-check` on 19 stages: all pass.
- **Not covered:** a compartment streaming in during play. No stage did in any run; since E4 none can.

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
- Most of what's left is writing the indices. (Strips are a third as many, but E2.5 found them no faster.)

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

## E2.5: the rest of the 3D (2026-12-21)

No 3D goes through GX any more. Traced on ten stages, it draws only the HUD, text and fades, and one face of the sky in the first frame, while the scene's shaders are still compiling. **For E2.6 and E2.7:** the menus come before any level, so the shaders have to be compiled before the first frame then.

- **What's flat and made anew each frame** (`platform/src/render/flat.mm`, `NativeFlat*`): the sky's faces, bullet holes, tracers and the muzzle flash sprite. A bin hands over its shapes corner by corner, and they're one draw: all of a level's bullet holes, of 13 textures, are one. How each kind is blended and tested against the depth is the renderer's to know, not GX state. It's meant for E2.6's 2D as well.
- **The blob shadows** are pieces of the level again, so they're in `world.mm` and draw from its meshes. A shadow is one or two draws, where each piece of ground was one.
- **The game still sets GX's state** in these bins, though the scene doesn't need it: an untextured prop draws with the last texture and culling set. That goes with E2.7.

### What it had to match

- **The sky is fogged,** which E2.0 guessed wouldn't show. With no weapon in hand to turn it off, the last frame's fog hazes it: D-Day's landing, by up to some 80,000 pixels off by more than 8. The muzzle flash is fogged by a trace.
- **Bullet holes in the original can be drawn with a soldier's bone** for a camera, if a soldier is in view and no see-through piece of the level is (6_2). They also take the light of the last wall drawn. The shown picture has had neither since E2.3 and E2.2. The old path is set right in both now, so that the two can be compared.
- **The muzzle flash brings the color grade,** as the frame's first 2D. So on its frames the weapon in hand stays ungraded, plainly to be seen next to a frame without one: E2.9 has that.

### Strips, tried

The level drawn as strips again, which E2.2 expected to save time: the same picture, a third of the indices, the same GPU time, and slightly more instructions (6.9 M against 6.5 on 1_2; the compiler writes the triangles' indices many at a time). Left as triangles.

### Checked

- **`smoke.py --picture-check`,** 19 stages, 30 s each, corrected lighting, flash lights and blob shadows: all pass, with 2 clusters of 4 pixels in 55,000 frames.
- **The five parts alone** are nearly always the same to the last bit: bullet holes at the player's feet, 1 of 3,480 frames differs at all; tracers and flash, none.
- **With 4x MSAA at 720p,** 2_1, 2_2, 3_2 and 5_2 are over the limit, as after E2.4. Now traced on all four: it's the weapon in hand alone. The new parts have no cluster there.
- **Also:** 21:9 with 4x draw distance, a level and sky tint, bilinear textures, and a reboot into another stage mid-run.
- **With the grade, ambient occlusion and the particle buffer,** six moments of automatic fire frozen (`FRONTLINE_FREEZE_AT`): at most 304 of 3.7 million values differ, by up to 6.
- **It sees mistakes:** the sky and flash dimmed, and the shadows, tracers or bullet holes left out, all fail. Shadows a fifth weaker or bullet holes 15% dimmer don't, being so dark; that's what "to the last bit" is for.
- `smoke.py --draw-check` on 19 stages, boot, the unit tests, and the debug build on two stages: all pass.
- **Not covered:** split screen (before E2.7), and all of it in the app.

### What it saves

E2.4's state (`FRONTLINE_SCENE_PARTS=world,props,characters,weapon,particles`) against the default: 1080p at 16:9, 4x MSAA, 2x draw distance, blob shadows, standing still.

| Scene | Native draws | Game thread's instructions |
|---|---|---|
| 1_2 | 245 → 101 | 8.0 M → 6.4 M |
| 5_4 | 337 → 282 | 9.7 M → 7.5 M |
| D-Day's landing | 510 → 474 | 6.8 M → 6.0 M |
| 3_3, no shadow in view | 14 → 20 | 4.0 M → 4.0 M |

Nearly all of it is the shadows. The GPU's time is the same within the noise.

## E2.6: 2D and movies (2026-12-21)

Images, text, fades and movies are drawn by the scene. Traced through the menus and four stages with play, a pause and firing, **GX draws nothing any more**. What it still does is hold state: the projection, the viewport, the fog, and the frame copies.

- **The screen is one pass** (`NativeScreenBegin` and `End`, from `CRenderList::Finish`): every bin after the weapon in hand adds its shapes to `flat.mm`'s list, in priority order, and they're one draw at the end. The HUD was 7 draws. A fade is a second one, having a projection of its own.
- **Movies** (`movie.mm`, `NativeMovieDraw`): the frame's three planes go to the GPU as they are, and the shader adds them up. The original's tables still turn each byte of blue and red into what it adds to the colors, rounding and all. The swizzlers and their TEV setup only run for the old path, and go with it.
- **The shaders** compile in the background as the device is made, and the first frame waits for them. Before, the old path drew until they were ready. macOS keeps them, so it's a millisecond but for the first launch after they changed, which wasn't measured.
- **`CScreenSpace`** (`game/render/ScreenSpace.h`) is the 640 x 448 screen that images and text each set up for themselves.
- **For E2.7:** the movie player's software driver (`GCSW_VD`), which writes the frame buffer directly, is never chosen and can go too.

### What it had to match

- **A sprite's "strip" is separate triangles.** The decompilation named primitive 3 `POLY_TRIANGLE_STRIP`, but it draws with GX's 0x90, which is triangles, as 3 was on the PS2. Drawn as a strip, the compass's glass was too bright. It's `POLY_TRIANGLES` now.
- **Text is twice as bright** as its texture times its color; a tracer's brightness was the same kind of thing. Both are the material's now.
- **The HUD could be lit** by the light of the last soldier or prop drawn, on 5_4 in a cutscene. The old path leaves it unlit now, as the scene does.

### Checked

- **The screen and movies alone** (`FRONTLINE_SCENE_PARTS=2d,flash,movies`), without MSAA: some 29,000 frames, not a pixel different. They went through the EA logo and title movies, the menus, the mission log, credits, records, the controller screens, loading, joining a multiplayer game, pause with the objectives, a hint, sights and a scope, the damage vignette, subtitles, the letterbox and fades.
- **With everything on:** `smoke.py --picture-check`, which now has the boot and menus too, 20 runs: all pass. So do every options page and the BALLOWAX route to 1_1's briefing movie and journal.
- **With 4x MSAA at 720p,** the screen and movies on 19 stages and the boot: all pass, no frame with a cluster. Also, with everything on, three stages at 21:9, and a reboot into another stage mid-run.
- **With the grade, ambient occlusion and the particle buffer,** two moments frozen: at most 423 of 3.7 million values differ.
- **It sees mistakes:** text not doubled, a movie's red and blue swapped, and a fade left out all fail.
- `smoke.py --draw-check` on 19 stages, the unit tests, and the debug build: all pass.
- **Not covered:** a split screen match, which needs two controllers; its HUD draws in halves of the screen. That's for the session before GX goes. The mission's end screens. And all of it in the app.

### What it saves

Little, there being little to draw: 1_1's game thread runs 4.0 M → 3.8 M instructions a frame, and a movie takes 1.4 ms of CPU → 1.2. The GPU's time is the same.

## The crash on loading a level (2026-12-21)

The user's first run after E2.6 aborted twice ("interrupt queue overflow" in `RaiseInterrupt`): the game thread went a second without a safe point, and was taken for stuck.

- **A level's first frame** reads every texture in view, and with the upscaled replacements a PNG for each. GX's draws had a safe point between them; the scene's passes had none since E2.2. In the debug build, 6 of 8 levels crashed this way.
- **After a rebuild,** macOS asks whether the app may read the Documents folder, and holds up whoever opens it. That's the game thread, looking for the replacements. It's older than E2: the same crash is in the reports from 2026-12-20.
- **Now** (`os::RunAside`) finding the replacements, reading one and making a pipeline are done on another thread, while the game thread delivers interrupts. `SceneTexture` has a safe point. And the queue holds ten seconds, not one.
- **Checked** in the debug build at the user's settings: all 19 levels load, the queue at 132 of 2,560 at most, and usually about 40. With the folder made to hang for 15 s, the boot and a level wait and go on.
- **Why the checks missed it:** they ran the release build, which reads the PNGs several times faster. Before the user plays, load a few levels with `build/ninja` at their settings too.

## E2.7: GX deleted (2026-12-21)

The game has no GX call left, and `sdk/dolphin/gx.h`, `platform/src/gx/`, `platform/src/mesh/`, the movie swizzlers and the TEV shader are gone: about 10,000 lines fewer in all. The user went ahead without the play session planned before it.

- **The game describes textures, lights and the view itself** (`frontline/scene.h`): `NativeTexture` with its palette, `NativeLight`, and `NativeSetViewport`, `-Scissor`, `-Projection` and `-Fog`. A bin's `Link` is now just its part of the scene. The files' vertex data is read as it is, without the GX set-up that was written into it at load.
- **The renderer** (`platform/src/render/`): `frame.mm` has the picture, its one pass, the view and handing it to the display; `effects.mm` the particle buffer, ambient occlusion and the grade; `textures.mm` the decoding and replacements; `perf.mm` the `FRONTLINE_PERF` lines, by part.
- **The weapon in hand** has the front 1/1024 of the depth range to itself, instead of a depth clear after a copy of the frame. So a frame is one pass, unless an effect needs to read it midway, and one depth buffer holds all of the scene (for MetalFX). Something of the scene nearer than a thousandth past the near plane could show through it; nothing is.
- **The picture is 448 lines,** not the console's 528, of which 80 were never shown.
- **The movie player's software driver** is gone, and with it the display's YUV path.

### Checked while the old path was still there

- The blending and depth test each part now says for itself, against GX's state at every draw: 19 stages, with and without MSAA, the same.
- No prop or character without a texture is drawn on any stage, so "the last texture" isn't needed.
- The weapon's slice, with the scene's depth kept: the picture check passes on 19 stages. The frame without the mid-frame copy, against the old one on five frozen scenes with smoke, occlusion and the grade: at most 337 of 3.7 million values differ, two of them by more than 8.

### Checked after

There's nothing left to compare with in one run. So two builds are: `FRONTLINE_FREEZE_AT` stops both at the same frame, and `tools/picture_diff.py` compares the closest of three tries each. The reference is kept in `build/e2.6-reference` (gitignored: the source and programs before this step, and the last program with GX in `last-with-gx/`).

- **13 of 19 stages** differ in nothing but single pixels or a few dozen. On 2_1 only a soldier's pose differs, on 5_3 the gun's sway. 4_1 and 6_2 never stopped at the same moment, nor did the old build with itself. 3_2 and 6_1 were compared in the first round, 6_1 at its opening text.
- **By eye:** smoke in its buffer, D-Day's spray, 16:9 and 21:9, all with 4x MSAA at 1440 lines.
- `smoke.py --draw-check` on 19 stages, the boot and menus, and the unit tests: all pass.
- **The debug build at the user's settings,** all 19 stages: none held up its interrupts.
- **Metal's validation** (`MTL_DEBUG_LAYER=1`, usable now) on three stages and the menus: no complaint. Also a warp into another stage mid-run, and Exit Game with other settings.
- **Not covered:** split screen, the screens at a mission's end, and all of it in the app.

### What it saves

4K at 16:9, 4x MSAA, 2x draw distance, blob shadows: 50 to 120 MB of memory, and 1–5% of the game thread's instructions. The GPU's time is the same within the noise.

## E2.8: what the later features need (2026-12-21)

Nothing on screen changed. Four things can now be asked for (`platform/src/render/outputs.h`); until something does, they aren't made. For now only development switches ask.

- **The float picture** (for HDR): RGBA16F, so the scene's colors can go past 1. Color is taken away by a shader that stops at 0, which 8 bits did by themselves. Before the first of what's on the screen, the picture is graded or cut off at 1, so the frame shown is still SDR.
- **Motion** (for MetalFX): for each pixel, where it was in the last frame less where it is, in pixels; with the depth at one sample a pixel. First the camera's, worked out from the depth. Then each prop, character and gun that moved is drawn over it, by its place, bones and face in the last frame, known by its id. A cut (the camera jumped more than 4 units, or turned more than 60 degrees), a restart or a new thing has no motion. Particles, tracers and bullet holes have none of their own. **Ids** can come with it, a number a pixel.
- **The HUD's layer** (for MetalFX): what's on the screen in a texture of its own, put over the picture at the end. The muzzle flash stays in the picture, under the weapon.
- **The key light's view** (for shadow maps): the depth of all that's solid within 40 units of the player, as the level's strongest directional light sees it, 2048 a side. The game draws the scene once more for it (`game/render/KeyLightView.cpp`), culled against the light's box, so what's behind the player is in it. Walls stop light from both sides. Single player only for now.

### Checked

- **With nothing asked for:** the same picture as E2.7's build on the 19 stages, wherever two runs stopped at the same moment (`build/e2.7-reference`), and the same instructions, memory and GPU time on 5_4.
- **Motion:** the last picture moved by it, against the next (`FRONTLINE_MOTION_CHECK`), 1080 lines, turning and walking. On 2_1 1.5% of the level's pixels are off after the move and 15% without it; of things, 0.1% and 15%. The control, a motion a tenth too short or too long, leaves 5% and 2%. On all 19 stages it's better than none or, where nothing moves, no worse. What's left is leaves, whose edges flicker, and spray.
- **Ids:** none missing or shared on 19 stages.
- **The HUD's layer:** drawn both ways in one frame (`FRONTLINE_LAYER_CHECK`) on seven stages: rounding, mostly by 1 or 2, and at most 14 pixels a frame off by more than 8, on edges with MSAA. The menus are the same to the bit. Movies by eye.
- **Float:** at most 4 of 255 off 8 bits in the frozen scenes where two runs stopped at the same moment (1_1, 3_3 and 4_2; 1_2, 5_4 and 6_2 never did). No stage's first half minute has particles that take color away, so half of D-Day's spray was made to, for a test: the same average brightness, into the picture and the particle buffer.
- **The key light's view:** by eye, on three stages, that the shadows it gives lie where they should (`FRONTLINE_SCENE_VIEW=lit`). Drawing it changes nothing in the game (`FRONTLINE_DRAW_CHECK` on 19 stages with all four on).
- Metal's validation, a warp mid-run and Exit Game with other settings, all with the four on.
- **Two mistakes these found:** movies stood still with the layer on (they hand their frame to the GPU before showing it; split screen does too). And frozen pictures have no HUD, since a stopped game hides it: comparing them says nothing about 2D.
- **Not covered:** split screen, and the app itself.

### What each costs

5_4, 4K at 16:9, 4x MSAA. The GPU's time moves by as much as 1 ms from run to run, more than any of these adds.

| | Memory | Game thread, million instructions |
|---|---|---|
| None | 895 MB | 3.4 |
| Float | +151 MB | 3.4 |
| The HUD's layer | +158 MB | 3.4 |
| Motion | +75 MB | 3.6 |
| The key light's view | +105 MB | 5.7 |

## E2.9: free wins (2026-12-21)

The first changes to the picture since E2 began. Each was only a reading of the code in the plan, so each was looked for in play first: temporary counters on 19 stages, 34 s each, and 12 of them for 75 s. The user kept all five (2026-12-22), so the original ways are gone. Pictures of each, before on the left: `build/e2.9-before-after/` (gitignored).

- **Smoke and spray on mission 6: all of it, and steady.** The original draws half, for speed. It also skips the random numbers of a whole emission when one dies, so those left took each other's places: 5% of the emissions drawn again on both of its stages, none anywhere else. With all of them drawn, none do. D-Day at 4K, 4x MSAA: up to 29,800 particles instead of 12,400, the GPU 8.2 ms a frame instead of 7.5, at most 13.7.
- **The gun keeps its grade while it flashes.** The flash is 2D drawn before the gun, and brought the grade with it, so the gun went without for those frames: the hand from (97, 76, 59) to (82, 67, 58) and back, now to (96, 75, 58). The flash is graded too.
- **Fog doesn't depend on what else is in view.** Bullet holes, smoke, tracers and the sky took what the last thing drawn left. Bullet holes had none in a third of 6_2's frames, smoke and tracers in 1%. The sky lost its own whenever there was a gun in hand. That shows on D-Day only, the one level whose fog starts nearer than the sky is drawn: the crossing's haze now stays on the beach. What's on the screen, and movies, have none.
- **Tracers are as wide from everywhere.** The plan was to turn them to the current camera instead of the level's first. That did nothing: 0.62 to 0.67 of their width was seen on average either way, down to none, since the original widens them along the screen's diagonal whichever way they fly. They're now widened across the way they fly and the way to the eye, so they're about half as wide again as they were on average.
- **Walls are lit by eight lights, not three.** In the runs above no wall had more than three near it, and three only on 1_1 and 5_4. So this shows in a big fight with flash lights at most. With it, running out of the pool of lights a frame hands out (256, now 4,096) leaves lights out; it crashed before.

**Checked:** the unit tests; boot and 19 stages with `--draw-check`; Metal's validation; the 19 stages in the debug build at the user's settings. **Not covered:** split screen, the app, and a real tracer up close: the picture of them is of test ones.

## Switches (development)

| Switch | What it does |
|---|---|
| `FRONTLINE_FREEZE_AT=<seconds>` | Stops the game from then on, still drawn, but without its HUD. With `FRONTLINE_DISPLAY_RATE` and `FRONTLINE_DISPLAY_DUMP`, for comparing two builds' pictures (`tools/picture_diff.py`) |
| `FRONTLINE_DISPLAY_DUMP_RATE=<n>`, `_FROM=<seconds>` | Pictures a second for `FRONTLINE_DISPLAY_DUMP`, and from when |
| `FRONTLINE_PERF=1` | Lines each second: frame, GPU and game thread times, each part's, the particles, memory |
| `FRONTLINE_HDR=1` | The float picture, since GR3 ([hdr-plan.md](hdr-plan.md)); it was `FRONTLINE_SCENE_FORMAT=rgba16f` |
| `FRONTLINE_SCENE_OUTPUTS=<motion,ids,ui,sun>` | Makes those outputs, for what they cost |
| `FRONTLINE_SCENE_VIEW=motion\|ids\|depth\|ui\|sun\|lit` | Shows one instead of the picture. `lit`: what the key light reaches |
| `FRONTLINE_MOTION_CHECK=1` | A line each second: how well the motion predicts the next picture. `0.9`: with that share of it, as a control |
| `FRONTLINE_LAYER_CHECK=1` | A line each second: the HUD through its layer against the HUD drawn over the picture |
| `FRONTLINE_SCENE_IDS=1` | Reports a drawn thing without an id, or two with the same |
| `FRONTLINE_TEXCHECK=1` | Hashes textures at every draw and reports one that changed though it was taken to be the same |
| `FRONTLINE_PARTICLES=off\|alternate\|full\|buffer\|compare\|haze` | How the particles are drawn (`effects.mm`) |
| `FRONTLINE_AO=show\|alternate`, `FRONTLINE_GRADE=split\|alternate\|0` | The effects alone, by turns, or off |
| `FRONTLINE_FRAME_HASH=1` | A line per frame with a hash of it |
| `FRONTLINE_SYNC=1` | Waits for the GPU at the end of each frame |
| `MTL_DEBUG_LAYER=1` | Metal's own checks |

`tools/render_bench.py` makes the baseline's table. The steps above name switches that went with the old path (`FRONTLINE_RENDER`, `FRONTLINE_SCENE_PARTS`, `FRONTLINE_VERIFY_NUDGE`, `FRONTLINE_RENDER_TRACE`, `smoke.py --picture-check`).
