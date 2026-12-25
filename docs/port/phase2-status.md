# Phase 2 status

Hand-maintained. Phase 2 is the enhancements phase ([ROADMAP](../../ROADMAP.md#phase-2--enhancements-l)).

## Done

### Mouse and keyboard (both modes)

The keyboard and mouse drive controller 1 as **game actions**, not GameCube buttons. The old keyboard mapping pretended to be a controller, so what a key did depended on the controller layout picked in the game's options, and the mouse could only have faked a stick. Now:

- **The app** (`apps/macos/Sources/Input.swift`) maps keys and mouse buttons to actions (`NATIVE_ACTION_*` in `sdk/frontline/hooks.h`) and measures the mouse: raw movement from `GCMouse` (no pointer acceleration), with the view's pointer events as a fallback for devices `GCMouse` doesn't report, and the wheel from scroll events. Sensitivity and inverted look are app settings (`mouseSensitivity`, `invertMouse`; the Settings window).
- **The platform** (`platform/src/pad.cpp`) keeps what's held, the presses since the game's last look (so taps shorter than a frame count), and the mouse movement and wheel notches since then.
- **The game** takes it once a frame in `CInputManager::Update` (`input.cpp`, native only) and sets input events on top of what the controller's keymap produced:
  - The configurable actions (move, jump, crouch, aim, fire, reload, next and previous weapon, melee, action) set the same events the controller config screen binds, so the rest of the game can't tell them apart from a controller. The edge-triggered events (`INPUTEVENT_PRESS`) get presses; the held ones get the held state.
  - Pause and the HQ hint act only while playing (in a level, not paused, past the intro screens). The menu actions (D-pad, A, B, X, Y, Z, L, R, START: the UI's events 0x79 and up) act only otherwise. So Esc pauses in a level and backs out of menus, and the arrow keys don't call HQ during play. Esc in the pause menu continues the game through the menu's own Continue (`GameMessage` 2, as the pause-screen cheat codes do); B there would move the cursor to Quit.
  - The wheel switches weapons one per frame, or, with a scope up (when the game locks the D-pad to the scope's zoom), zooms 5 frames per notch.
- **Mouse look** (`player.cpp`, native only) adds the frame's movement to the stick's look rate on foot, aiming and on mounted guns, so camera shake, recoil and the pitch limits treat both alike. It scales with the zoom (the view's width relative to the normal 35°), so the crosshair follows the mouse at any field of view. On a mounted gun or turret it's capped at the stick's top speed, so guns turn no faster than in the original.
- **Pointer capture** (`GameView.swift`): while playing in the key window, the view hides the pointer and holds it still, and lets go when the game pauses, a menu comes up, or the window or app loses focus. It starts only with the pointer over the view, and mouse buttons held when it starts are ignored until let go, so the click that focuses the window doesn't fire.
- **Testing:** `FRONTLINE_INPUT` takes `@` actions too (`@FIRE+1`, `@MENU_A`, `@LOOKRIGHT+1.5` turns the mouse at a radian a second, `@WHEELDOWN`), so headless runs can drive everything the keyboard and mouse do.

Controllers work as before and can be used at the same time.

### On-screen controls (both modes)

Prompts and menu button icons show the keyboard's keys while the keyboard and mouse were used last, and the original GameCube text and icons once a controller is used. They switch live. The platform tracks the device (`NativePromptDevice` in `frontline/hooks.h`: keys, mouse movement and the wheel count for the keyboard; buttons, or sticks and triggers past 30%, for a controller) and takes the keys' names from the app's bindings (`SetKeyLabel`), so they follow key remapping later.

- **Prompts** (`game/ui/Prompts.cpp`, rules in `platform/src/prompts.cpp`): all of them are in one table, `DATA/chars.bum`, loaded by `CUserMessageTable::Load` for the shell and for each level. After a load, the table moves to a new buffer where each rewritten message has room for both versions, and a device change copies the right one in. The game keeps pointers into the table (hints, objectives) and copies a prompt only when it shows it, so nothing holds stale text. 71 messages are rewritten:
  - the 48 "Press ACTION to ..." prompts, "Press CROUCH", "Press START" (Esc), "Use AIM" (Right Mouse Button), "Use +Control Pad to Zoom" (Mouse Wheel), "Press +Control Pad Right to call HQ" (H);
  - 18 memory card dialog lines ("press the A Button" becomes "press Return"; the sentences that break across lines are rewritten line by line, keeping their `%c`).
  - The controller configuration screen's labels (0x2E5-0x2F3, 0x2F7, 0x2F8, 0x2FA) are left alone: they name actions, and the screen copies them.
  - Limits: prompts at the top of the screen are cut at 49 characters and objectives over 49 aren't drawn. `tests/datacheck` checks every rewrite against the disc's table (length, `%` conversions, nothing still naming a button).
- **Menu icons** (`game/ui/HintIcons.cpp`, drawing in `platform/src/key_icons.mm`): the hint bars' icons are small textures (`X_button.gsh` is the A button, `Tri_button.gsh` B, `Cir_button.gsh` X, `Squ_button.gsh` Y, `DPad_blank.gsh` and its lit `DPad_*HL.gsh` arrows, named after the PS2's buttons), in the shell and in every level's pause menu. When a screen loads one, it gets a keyboard twin: a key drawn with Core Graphics and Core Text at about 4x its size on screen (return, esc, X, Y; the four arrow keys in a plus for the D-pad, lit ones over it), made into a GX RGBA8 shape file. `TibPolyDraw` draws the twin while the keyboard is in use. The words next to the icons ("SELECT", "GO BACK") name actions and stay.
- **Left alone:** the controller configuration screens, which picture the GameCube controller (they set up the gamepad), and the loading and briefing screens (no controls on them).

### The setup screen and the mode switch

Each launch opens a setup screen in the game window (`apps/macos/Sources/SetupView.swift`):
- **Mode:** Classic or Rewritten.
- **Resolution**, **widescreen**, **frame rate**, **anti-aliasing** and **draw distance:** Rewritten only.
- **Unfair AI** (user default `unfairAI`, headless `FRONTLINE_UNFAIR_AI=1`): Rewritten only; see "Enemy AI".
- **Disc folder.**

Play saves the choices (user defaults `gameMode`, `renderLines`, `widescreen`, `highFrameRate`, `msaa`, `bicubicTextures`, `ambientOcclusion`, `flashLights`, `drawDistance`) and starts the game; they hold for the whole run. The game relaunches the app between levels (`LoadElf`), and the app then skips the setup screen (`FRONTLINE_RESTART` is set) and starts with the saved settings. Headless runs use `FRONTLINE_MODE=rewritten`, `FRONTLINE_RESOLUTION=<lines>`, `FRONTLINE_WIDESCREEN=<w>:<h>`, `FRONTLINE_HFR=1`, `FRONTLINE_MSAA=4` and `FRONTLINE_DRAW_DISTANCE=<times>`.

- **Where the settings live:** the platform (`platform/src/settings.cpp`). In Classic it reports the original picture (scale 1, 640 wide) whatever the app set.
- **What the game reads:** `NativeGameMode()` and `NativeRenderWidth()` (`frontline/hooks.h`). This is the ROADMAP's run-time mode switch; Classic is the default path.

### Render resolution (Rewritten)

**Scale:** 720p, 1080p, 1440p and 4K render at 1.5, 2.25, 3 and 4.5 times the original, the lines on the 480-line screen.

**How it works:** the game draws everything (3D, HUD, text, fades, movies) in the console's 640 x 448 coordinates through GX viewports and orthographic projections. So all the scaling happens where GX meets Metal (`gx_metal.mm`):
- the EFB textures are the scale times 640 x 528;
- viewports and scissors scale (a scissor covers every pixel its rectangle touches);
- the frame copy's rectangle and texture scale too.

**Display:** frames above the original have mipmaps, made while the window shows the frame smaller than it was rendered, so it still looks smooth. The display shader samples with a mip filter, which a one-level texture ignores.

**Classic is the original path:** the same texture sizes, and the same viewport and scissor values. Movie frames rendered through GX came out byte-identical to the build before this change.

**Costs:**
- ~~Movies are nearest-sampled, so they upscale blocky.~~ Fixed: see [Picture quality](#picture-quality-rewritten).
- 4K is about 20 times the original's pixels. See [Performance](#performance-both-modes) for what that costs now.

### Widescreen (Rewritten, levels only)

**Width:** the picture is the display's shape on the game's 448 drawn lines, to a multiple of 16: 720 for 16:10, 800 for 16:9, up to 1136 for about 21:9. Those lines fill the screen's height, past the console's overscan bands (2026-12-19; it was the shape on the 480-line screen, which left 16-line black bars above and below), and the resolution counts them: 1080p renders 1080 lines.

**When it applies:**
- It starts after a level has loaded (`CScreen::NativeSetRenderWidth`, called from `Moh2.cpp`). The loading screen, the shell and the boot movies stay 4:3, and each level is a fresh process.
- Split screen stays 4:3.

**What changes** (factors `g_nativeWideScale` = width / 640 and `g_nativeWideMargin` = (width - 640) / 2):
- **3D view:** `CCamera::SetPerspective` widens `m_xScale` by the scale: the same vertical view, more to the sides ("Hor+"). The frustum and so all culling follow, at every zoom and on vehicles.
- **Weapon:** its projection and the muzzle flash's screen position widen the same way, so the viewmodel isn't stretched.
- **Sky:** all six faces are drawn, since its facing test drops faces at a wider view's sides.
- **2D:** the sprite and font orthographic projections put the 640 x 448 screen in the middle with the margins beyond it. The pause menu and other UI screens stay 4:3 in the middle, with the game around them.
- **Full-screen 2D reaches the edges:** the letterbox bars, the popup and subtitle backgrounds, and the scope and binocular overlays' sides (filled with the texture's corner, as the sniper scope's side bars are).
- **HUD:** the ammo and weapon name move out to the right edge, and the compass, health and hit markers to the left, no further out than at 16:9 (`g_nativeHudShift`, set around them in `UserInterface::Draw`).
- **Frame buffers:** allocated at the widest width. The platform's EFB is that wide, and the display takes the picture's shape from the frame.

**Capacity:** the render list (the frame's draw commands) was 192 KB, with no bounds check. Natively its entries are bigger (pointers): Omaha Beach already peaks at 161 KB in Classic, and widescreen adds almost nothing. It is now 768 KB natively (`GC_SIZE` in `Moh2.cpp`). Scene lights, shadows and compartment light links stayed at zero in Omaha and Into the Breach, at 4:3 and 21:9.

### Picture quality (Rewritten)

Done 2026-10-27. Anti-aliasing, better texture filtering, smooth movies and a longer draw distance. Classic is unchanged, apart from a texture-decoding fix that makes it closer to the console (below).

**Texture filtering** (always on in Rewritten; `gx_metal.mm` `Texture` and `Sampler`):
- **Made mipmaps.** The levels' own textures (`compartment.cpp`, `staticmesh.cpp`) have no mipmaps, so distant walls, ground and water shimmered at any resolution. Rewritten makes the whole chain on the CPU when a linearly filtered texture is first decoded.
  - Colors are averaged by their alpha, so the colors of see-through texels don't bleed into the edges.
  - Alpha-tested textures (alpha only near 0 or 255) keep, at every level, the share of texels that pass the game's test (alpha > 160), so wire, fences and leaves don't thin out and vanish in the distance (`KeepCoverage`).
  - Textures filtered nearest (the movie player's lookups, pixel-exact 2D) are left alone.
- **Trilinear and 16x anisotropic** for every linearly filtered texture with mipmaps, the game's own included. The console goes to 4x anisotropic, and the game asks for 2x at most.
- `FRONTLINE_GX_ORIGINAL_FILTERING=1` turns this off, for comparison.

**Bicubic magnification** (done 2026-11-16; setup screen "Texture filtering: Bilinear (original) / Bicubic", Bicubic unless set; `FRONTLINE_TEXTURE_FILTER=bilinear|bicubic`):
- The filtering above fixes textures seen small. Seen large, the game's 64–256 pixel textures were still bilinear: soft, with diamond-shaped blur, on the weapon in hand, near walls, the HUD and text.
- **The filter** (`gx_shader.cpp` `SampleBicubic`): a Catmull-Rom curve over 4 × 4 texels, in 9 lookups at level 0 through the stage's own sampler, so wrap modes apply as always. The result is clamped to 0..1, since the curve overshoots at hard edges.
- **Only where a texture is magnified:** from the coordinate's derivatives, texels a pixel. At 1 or more the sampler's trilinear and anisotropic lookup stands alone, with no extra lookups; bicubic comes in from there to twice the size, so no seam shows.
- **Which lookups** (`FragUniforms::texBicubic`, a bit per texture map, set in `FillFragUniforms`): maps whose magnification filter is linear. Not nearest ones (the movie swizzle, pixel-exact 2D), not the movies' planes, not an indirect stage's map, whose texels are offsets, and nothing in the blob shadows' pass (`NativePlainTextures`, added 2026-11-17).
  - **Why the shadows are excluded:** the pass redraws whole chunks of floor once for each soldier on them, reading the blob (stretched over the chunk) and the chunk's texture (for its cut-out alpha) only as a mask. Bicubic there cost about 6 ms a frame at 4K with 4x MSAA in the D-Day landing craft (14.4 ms against 8.2 with shadows off or 7.7 with bilinear), more with more soldiers: the slowdown in heavy action in the user's 2026-11-16 play session. With it excluded the landing craft takes 9.1 ms (6.9 without occlusion); the beach is unchanged at about 9.
- **In the shape:** the mask is a function constant (`kTexBicubicFC`, 10) and part of `Shape`, so specialized pipelines fold it; the ubershader reads the uniform. `tev_fragment` and `tev_fragment_lit` share `Tev()`, so GX and the Modern renderer both have it.
- **Look:** in one run switching each second (`FRONTLINE_TEXTURE_FILTER=alternate` with `FRONTLINE_PERF`), standing in the surf on D-Day at 1080p: the rifle's receiver and grain and the compass's markings are crisper, with no ringing on the HUD's numerals or the compass's rim. Fences, foliage and faces up close weren't compared.
- **Cost:** 4K at 16:9 with 4x MSAA, D-Day in play, alternating seconds over 42 s: GPU 6.3 ms with, 5.8 without, 60 fps either way. The scene has shell bursts, so the half millisecond is rough.
- **Checks:**
  - Classic: 2,343 distinct frame copies through the intro and menus, the same set as the build before (`FRONTLINE_GX_HASH`).
  - Rewritten at Bilinear: all 1,239 of the earlier build's distinct copies through the intro movies drawn again.
  - `FRONTLINE_HFR_VERIFY`: 8,400 frames, none differing.
  - `FRONTLINE_GX_VERIFY` with `FRONTLINE_MSAA=1` and bicubic on: tens to a few hundred pixels a copy, by up to 13/255, as with the made mipmaps alone.
  - `FRONTLINE_NATIVE_VERIFY`: the same differences with Bicubic, with Bilinear and in the build before (per-pixel lighting against GX's), so none are the filter's.
- Not tried on Apple TV.

**Mipmaps made in light** (done 2026-11-16; `gx_texture.cpp` `Downsample`): a made level now averages its texels' light (the sRGB curve), not their stored colors. Averaged as stored, black and white stripes came out 128, which shows as 22% of white's light instead of 50%, so high-contrast textures darkened with distance; they come out 188 now. Flat colors come through unchanged, and the alpha weighting and coverage are as before. `tests/textest` checks it.
- Every texture decoded through the intro, the menus and D-Day arrives with one level, so there are no partial chains to finish.
- A sharper level-of-detail bias wasn't tried: whether it shimmers can only be judged in motion.

**Ambient occlusion** (done 2026-11-16; setup screen "Ambient occlusion: Off (original) / On", Off unless set; `FRONTLINE_AO=0|1`): creases and the ground under things are darkened, from the picture's depth. The world is baked vertex color, flat where things meet.
- **When** (`gx_metal.mm` `OccludeScene`): once a frame, as the game comes to its particles (`NativeParticles(1)`). The solid scene is drawn by then (world, props, characters), and nothing see-through, the weapon in hand or the HUD yet. In a level that point comes once every frame.
- **How:** the EFB's pass stops there, as it does for the particle buffer. `ao_fragment` works the occlusion out at half size from the EFB's depth (sample 0 with MSAA): the eye-space point and its normal from depth, then eight points around it out to 0.9 units, turned by a pattern that repeats every four pixels. `ao_blur` smooths sixteen of those without crossing depth edges. The pass resumes with the result multiplied into the color (`AoComposite`, from `BeginPass`, before the particle buffer goes over).
- **Fog and distance:** fog is drawn with each surface, so the occlusion keeps only the surface's share where fog lies over it, and fades out by 60 units. Nothing at the far plane.
- **Both renderers:** it reads only depth.
- **Not with:** the high frame rate (it only records frames; the setting is off with it), or a second EFB (`FRONTLINE_GX_VERIFY`, `FRONTLINE_NATIVE_VERIFY`), so those checks don't see it.
- **Known limits:** see-through world surfaces (water, glass) write no depth, so what's behind them is occluded through them. The weapon in hand, drawn after its depth clear, has none. The half-size result is spread bilinearly, so a silhouette can carry a soft edge of it.
- **Debugging:** `FRONTLINE_AO=show` draws the occlusion alone; `=alternate` has it every other second of `FRONTLINE_PERF`'s. `FRONTLINE_AO_RADIUS`, `FRONTLINE_AO_STRENGTH` (0..1) and `FRONTLINE_AO_REACH` tune it.
- **Look:** in the boat on D-Day at 1080p, shown alone: shade under helmet rims, between packs and bodies and where soldiers stand against the hull, with no halos. In the picture it is subtle.
- **Cost:** 4K at 16:9 with 4x MSAA, D-Day, alternating seconds over 74 s: GPU 8.0 ms with, 6.2 without, 60 fps either way. Over the 1.5 ms aimed for; stopping and resuming the multisampled pass is likely most of it (not measured apart).

**Flash lighting** (done 2026-11-16; setup screen "Flash lighting: Off (original) / On", Off unless set; `FRONTLINE_FLASH_LIGHTS=0|1`): gunfire and explosions light what's around them for a moment.
- **The game already has the lights** (`CLight`): the world bin lights each compartment node with up to three, over its baked color; characters and props take the strongest, or with Corrected lighting all of them per pixel. Levels place a few; nothing made one for a shot or a blast.
- **What's new** (`game/render/FlashLights.cpp`): each shot and blast gets one of the game's instanced animated lights, playing an animation that fades and ends it (`CLight::CreateFlash`, native only, beside `Create`). They come from the instanced pool of 10, so the scene's light list (20) can't overflow; with the pool full a flash has no light.
  - **A shot** (`CWeapon::FireBullet`, for weapons with a muzzle flash): warm white, 7 units, 4 frames, a little ahead of the muzzle (1.6 units for the player, whose shots leave from the eye).
  - **A blast** (`CExplosion`): white-hot for two frames, then orange dying to red over 26 frames; three times the blast's radius, between 10 and 36 units.
- **Per renderer:** GX lights the world per vertex and gives characters and props the strongest light. Modern lights the world per pixel, and with Corrected lighting characters and props too.
- **Checks:**
  - A green test light at the camera (`FRONTLINE_FLASH_TEST=<units ahead>`): soldiers and the landing craft turn green on both renderers (strongly on Modern with Corrected, a tint on GX), and so do the seabed and a beach obstacle.
  - On D-Day the shell bursts and the soldiers' shots make lights (seen in a trace), with no crash over several 2-minute runs.
  - GameCube build unchanged (`regress.py`: 0 dropped).
- **Not checked:** the look of a real shot or blast (they last 4 and 26 frames; the one-a-second frame dumps don't catch them, and `FRONTLINE_FLASH_HOLD=<frames>` only holds a shot's), the player's own shots (the scripted input didn't fire), and the colors, reaches and lives, which are first guesses.
- **Not known:** whether any level has the game's own grenade light (`thrownbullet.cpp`, id 0x9BCE1511). Where it does, a grenade would be lit twice.

**Distorted sound below 60 fps** (found and fixed 2026-11-16): with the GPU over its budget (the app at 4K with 4x MSAA, Modern, Corrected, shadows, occlusion and flash lighting on a 6400 × 3600 screen: 19–25 ms a frame, 40–50 fps) the sound distorted.
- **Cause:** `DrawDone` waited for the GPU with `waitUntilCompleted`, up to 14 ms without delivering interrupts. The sound's frame interrupts come every 5 ms, and each wakes the game's mixer thread (`SNDDRV_audiocallback`) to mix the next 5 ms. Held back, three or four came at once, the mixer ran once for them all, and its last block went out over and over.
- **Fix:** `WaitDelivering` (`gx_metal.mm`) polls the command buffer and delivers interrupts between half-millisecond sleeps.
- **How it was found:** `tools/audio_log_run.sh` plays the app with `FRONTLINE_AUDIO_LOG=1` (a line a second: voices, the mix's peak, the limiter, the gaps between frames, the output's buffer), `FRONTLINE_PERF` and a recording of the mix. In the user's run the output never ran dry; bursts of frames tracked every second under 60 fps exactly, and the recording had repeated 160-sample blocks wherever no AX voice covered them.
- **Check:** headless with the GPU overloaded on purpose (smoke drawn 60 times at 4K): 167 of 200 frames a second came in bursts before, none after, with the longest gap between frames 7 ms. Not yet heard by the user.
- **The frame rate itself** (found 2026-11-17): mostly bicubic filtering inside the blob shadows' pass, which grows with the soldiers on screen (see Bicubic magnification). Also on that screen: presenting at 6400 × 3600 (a 4K display in a scaled "looks like 3200 × 1800" mode) cost 1.6 ms headless at 120 Hz (`FRONTLINE_OFFSCREEN_SIZE=<w>x<h>` with `FRONTLINE_HFR_RATE`), and macOS's own downscaling to 4K isn't measurable from here. Occlusion costs 2–3.5 ms at 4K.

**Checks for both** (2026-11-16): Classic drew all 2,343 of the earlier build's distinct frame copies through the intro and menus, and Rewritten with both off (and Bilinear) drew no copy the earlier build hadn't.

**Anti-aliasing: 4x MSAA** (the setup screen's default in Rewritten; `FRONTLINE_MSAA=4`):
- The EFB is drawn multisampled and resolved into the single-sample EFB texture as each pass ends, so frame copies read it as before.
- A pass whose next pass clears the color keeps only the resolve, not the samples (`EndPass`), which saves most of the bandwidth.
- **Alpha to coverage:** alpha-tested draws that don't really blend (the levels' use ONE, ZERO) and test one threshold (a > ref or a >= ref) write the share of the pixel past the threshold as alpha instead of discarding, so their edges are smoothed too (`AlphaCoverage`; a function constant in the TEV shader, a uniform in the ubershader).
- High frame rate: records carry the sample count, and replays draw multisampled too.
- `FRONTLINE_PERF` counts the alpha-to-coverage draws.

**Movies** (Rewritten): the game draws a movie with GX from its decoder's Y, U and V planes, read in place through an indirect-texture swizzle that only works with point sampling (`bigswizzler.cpp`), so movies upscaled blocky. In Rewritten, `hwvideodisplaylist.cpp` marks the planes as rows of texels (`NativeLinearTexture`), filtered linearly, and drops the swizzle; the TEV's YUV-to-RGB stays as it was. The display's own YUV frames (the movie player writing a frame buffer) are filtered between pixels too, in both modes, as RGB frames already were.

**Draw distance** (setup screen: Original, Far 2x (the default), Farthest 4x; `FRONTLINE_DRAW_DISTANCE=<times>`):
- The game has no level-of-detail system: what it draws is limited by the camera's far plane and hidden by the level's fog. `NativeDrawDistance()` multiplies both, the far plane in `LoadLevelSettings` and the fog in `SetFog` (which scripts call too), so the fog keeps its look, only farther out.
- On Omaha Beach at 2x, the bluff's bunkers show with their textures instead of as flat fog-colored shapes, and ships appear on the horizon. The haze is thinner: Original keeps the level's own atmosphere.

**Texture decoding (both modes; Classic accuracy):** CMPR now blends its in-between colors at 3/8 and 5/8, as the console does (Dolphin's `DXTBlend`), not at thirds. 5-, 6- and 3-bit colors widen to 8 bits by repeating their bits, as the texture unit does, instead of scaling. Classic's CMPR texels were off by up to 10/255 and its RGB565/RGB5A3 ones by 1.

**Checks:**
- **Classic unchanged:** a build with all of the above reverted except the decoding fix and this one drew the same 1,298 distinct frame copies through the intro movies and menus (`FRONTLINE_GX_HASH`).
- **High frame rate with MSAA:** `FRONTLINE_HFR_VERIFY` replayed 8,400 frames (movies, menus, the landing and play at 1080p) byte-identical to the frames drawn.
- **Specialized against ubershader** (`FRONTLINE_GX_VERIFY`): both features make the two differ more, so check renderer changes with `FRONTLINE_MSAA=1 FRONTLINE_GX_ORIGINAL_FILTERING=1`. Run that way through the intro, menus, landing and play, no pixel differed by more than 1/255; the filtered movies differ by 1 in a few thousand pixels a frame (the two shaders' coordinates differ in the last bits, which bilinear weights now show).
  - With the made mipmaps, the ubershader's lookups in run-time branches pick slightly different levels (the known texture-LOD difference, now on most textures): about 50 pixels a frame, up to 35/255.
  - With MSAA, alpha to coverage turns the two shaders' tiny alpha differences into a sample more or less at alpha-tested edges: about a thousand pixels a frame, by up to about a quarter of the edge's contrast.
  - The ubershader only draws while a specialized pipeline compiles, for a few frames.
- **Cost:** D-Day at 1080p, GPU 2.2 ms a frame before, 3.2 ms with all of it on. 4K at 16:9 with 4x MSAA and 2x draw distance holds 60 fps, the GPU at 5–8 ms.

### Performance (both modes)

The Debug build ran the game at 30–45 fps on an M5. It drops no frames now, up to 4K at 21:9. None of this changes the picture, so it applies to Classic too.

**What was slow:**
- **Everything was built unoptimized.** The `ninja` and `xcode` presets are Debug builds (-O0): the game, the CPU vertex stage, EA's audio mixer. The CPU alone took 14–17 ms of the 16.7 ms frame.
- **The CPU and GPU took turns.** `GXDrawDone` waited for the GPU every frame, so a frame cost CPU time plus GPU time, and at 4K that came to more than two retraces.
- **The TEV ubershader cost a lot per pixel.** Every pixel ran a 16-stage loop with run-time switches.
- **Every draw re-hashed its textures.** Tiny textures were hashed byte by byte, and the cache lookups boxed their keys into heap `NSNumber`s.

**What changed:**
- **Optimized build:** the `release` preset (`RelWithDebInfo`, -O2) and `xcode-release` (README). The game's compiler flags (0004) keep its floats the same as at -O0.
  - **Race fixed:** -O2 found a race in the thread layer. A thread cancelled and created again in the same `OSThread` (the sound driver, at every level start) could leave its old host thread waiting for a turn forever, so the new one never started and the game hung. `OSCreateThread` now waits for the old host thread before setting the `OSThread` up again (`JoinLastHost`, with a test in `tests/ostest`).
  - **Better hang reports:** an interrupt queue overflow now crashes on the stuck game thread, so the backtrace shows where it is.
- **CPU and GPU overlap** (`DrawDone`): the GPU never reads game memory (each draw copies its vertices, indices and uniforms, and textures are decoded into Metal textures), and the game reads nothing back from the GPU. So `GXDrawDone` only waits for the frame before, and the GPU draws one frame while the game builds the next. `FRONTLINE_GX_SYNC=1` brings back the console's wait.
- **Cheaper draws:**
  - Textures are hashed at most once per frame copy, in 64-bit words. The movie player's in-place rewrites are still caught every frame; `FRONTLINE_GX_TEXCHECK=1` hashes at every draw and reports any texture that changes within a frame (none did, from boot through a level).
  - The caches are plain arrays and an open-addressed table instead of `NSDictionary`.
  - A draw only sets the encoder state and uniforms that changed.
  - Indices are 16-bit.
  - Vertices carry only the texture coordinates that are generated: 60 bytes for one texgen, down from 192.
- **Specialized TEV shaders** (`gx_shader.cpp`): the same shader source, given the draw's TEV setup ("shape": stages, inputs, operations, alpha compare, fog type, indirect setup, texgen count) as Metal function constants. That unrolls the stages, folds the switches and drops unused interpolants.
  - Constant colors, fog parameters and matrices stay uniforms, so setups that differ only in values share a pipeline.
  - Each shape compiles on a background thread the first time it's drawn (about 15 ms), and the ubershader draws it until then.
  - `FRONTLINE_GX_UBER=1` uses only the ubershader, and `FRONTLINE_GX_SYNC_SHADERS=1` compiles on the spot.
  - **Startup race fixed:** the shader library compiles in the background from the moment the app asks for the device (its window opening), which can take several seconds with a cold shader cache. The game thread's first GX call used to find the device set while the main thread was still compiling, go on, and abort in Metal on the nil ubershader (seen in the app when the intro movies were skipped). Now it waits for the compile, delivering interrupts between 2 ms waits so their queue doesn't overflow (`Init` in `gx_metal.mm`).
- **Less memory traffic at high resolutions:**
  - Frame textures are GPU-private.
  - A pass whose depth the next pass clears doesn't store it.
  - Mipmaps for the display are made only while the window shows the frame smaller than it was rendered.

**Measuring:** `FRONTLINE_PERF=1` prints a line a second:
- frame rate and frame time;
- the CPU's share, and the GPU's busy time (overlapping frames counted once);
- the waits for the GPU and for the retrace;
- draws, triangles and vertices;
- texture hashes and decodes;
- draws still on the ubershader, and pipelines compiling.

`FRONTLINE_GX_HASH=1` logs a hash of every frame copy.

**Results:** headless, on an M5. The route is mission 1's first level (`route.py 0 0`), unpaused and walked down the trench, averaged over 60 s of play.

| Build | Classic | 1080p | 4K 16:9 |
|---|---|---|---|
| Debug, before | 43.8 fps (dips to 30); CPU 14.2 ms, GPU 4.7 | 43.0 fps (27); CPU 13.0, GPU 9.6 | 37.9 fps (20); CPU 14.8, GPU 18.2 |
| Optimized, overlapping, cheaper draws | 59.9 fps; CPU 4.7 | 59.9 fps; CPU 4.7 | 59.9 fps; CPU 3.8 |
| All of it | 59.9 fps; CPU 4.6, GPU 1.5 | 59.9 fps; CPU 5.0, GPU 2.4 | 59.9 fps; CPU 5.2, GPU 5.2 |

- **Before specialization, 4K had no headroom.** The same optimized build with `FRONTLINE_GX_SYNC=1` ran at 41.5 fps, with 20.5 ms of GPU work a frame. The overlap is what kept it at 60.
- **Specialization halves the GPU's time at 4K.** The final build with `FRONTLINE_GX_UBER=1` takes 10.7 ms; specialized, it takes 5.2 ms. The shape lookup adds about 1 ms of CPU.
- **1440p and 21:9:** 1440p runs at 59.9 fps (GPU 3.1 ms). 4K at 21:9 (5112 x 2376) runs at 59.9 fps (GPU 5.7 ms).

**Checks:**
- **Specialized against ubershader:** `FRONTLINE_GX_VERIFY=1` draws every draw both ways, into the EFB and into a shadow EFB, and compares each frame copy.
  - At 4K: 8,100 frame copies through movies, menus and play, all identical.
  - At Classic: 98% of 18,900 copies are identical. The rest differ by 1 (of 255) in 1–8 pixels.
  - That small difference isn't fused multiply-adds, fast math or the dropped interpolants: it stays with each of those turned off. It's most likely texture filtering, which the ubershader does inside run-time branches.
- **Settled screens:** byte-identical across the Debug build before, the ubershader and the specialized build.

### High frame rate (Rewritten; experimental, on the back burner)

**Status (2026-10-27):** tried on a 120 Hz monitor and not working as expected. Left in as an opt-in setting marked experimental; further work is on hold. Frame rate 60 stays the default.

The game still runs at 59.94 frames a second. On a screen that refreshes faster, the display shows up to 120: the setup screen's **Frame rate: Up to 120**, or `FRONTLINE_HFR=1` headless.

**Why the frames in between are replays.** Neither obvious way works:
- **A faster simulation** is out. Game time is whole retraces (`CScreen::Wait`), scripts and AI count frames, and several consumers truncate dt to an integer.
- **Running the game's drawing twice** is out too. `g_scene.Draw` moves the game on:
  - bones (hit volumes) are computed only in `CAnimObject::Draw`;
  - soldiers drop their weapons in `CSoldierObject::Draw`;
  - muzzle flashes and tanks take numbers from the gameplay random number generator;
  - thrown objects spin, and pop-up and HUD timers advance.

So the GX layer records each frame's draws, and the display draws them again with the camera moved on.

**Presentation (both modes).** The app presents from a `CAMetalDisplayLink` on its own thread (`apps/macos/Sources/Renderer.swift`) at the screen's rate, from 60 up to 120. Input stays on the main thread at the same rate.
- In Classic, each present shows the latest latched frame, so on a 120 Hz screen a new frame is shown up to 8 ms sooner. Nothing else changes.
- Frame latency is 1 refresh. At 2, the 59.94 Hz frames land unevenly on a 60 Hz screen, some shown twice and some never. `FRONTLINE_FRAME_LATENCY` tries other values.
- `vi.cpp` gives the displayed frame its retrace's exact due time (`latchTime`), read in one atomic with its frame buffer.

**Recording** (`platform/src/gx/gx_record.{h,mm}`, `gx_metal.mm`):
- **What a draw keeps.** It is recorded as the backend made it:
  - clip-space vertices and indices, in 16 MB chunks shared by the records that use them;
  - the pipeline, depth state, cull, viewport and scissor;
  - the fragment uniforms (only when they change) and textures (retained);
  - the projection, and a draw class.
- **Passes.** These carry the pending clears, so the weapon's mid-frame depth clear and the frame's own clear replay as on the console.
- **Frames.** A frame copy tags its frame buffer with the frame being recorded. The frame ends at `GXDrawDone` right after a copy (the split-screen viewports' mid-frame `GXDrawDone` comes without one). Its record is then finished and becomes what that frame buffer shows (`XfbRecord`).
- **Nothing is drawn on the game thread.** No EFB textures are made there; the display has its own. The game thread's GPU time is gone, and with it its Metal encoding.
- **Checks that still draw here.** `FRONTLINE_GX_VERIFY`, `FRONTLINE_GX_HASH`, `FRONTLINE_GX_SNAP` and `FRONTLINE_HFR_VERIFY` draw on the game thread as well as recording.

**Replaying** (`ReplayFrame`, called from `display.mm`):
- Each refresh draws the displayed frame's record into the display's own EFB and copies the frame's rectangle out, with mipmaps when the window shows it smaller.
- The vertex shader's mode 1 (`gx_shader.cpp`) moves a recorded position:
  - back to eye space through the projection it was made with (exact: the 6 terms are invertible);
  - through a 3x4 move;
  - and through the projection again, with its scales zoomed.

  Mode 0 is today's pass-through, so Classic's output is untouched.
- **Draw classes** (`NativeDrawClass` in `frontline/hooks.h`):
  - **world:** the default;
  - **sky:** the sky bin, turned but not moved;
  - **viewmodel:** the weapon bin, after its depth clear; it isn't moved;
  - **screen:** orthographic draws (HUD, text, fades, movies); they aren't moved.

**Moving the camera** (`platform/src/gx/frame_motion.{h,cpp}`, plain math with its own test):
- **The cameras.** A record keeps its camera (`NativeFrameView`, from `CScene::Draw`) and the frame before's.
- **Extrapolated, not interpolated.** For a refresh `ticks` retraces after the frame was latched (at most 1.5), the camera's position and its turn about the world are carried on at the last frame's speed, and so are the projection's scales (zoom). Interpolating between the last two frames would add a whole retrace of delay; `FRONTLINE_HFR_INTERPOLATE=1` does it, for comparison.
- **The mouse.** While the mouse turns the view (`NATIVE_VIEW_LOOK`), the turn comes from the mouse movement the game hasn't drawn yet instead of being carried on. That movement is the input takes since the frame's camera, plus what hasn't been taken (`PendingLook` in `pad.cpp`).
  - It is scaled as `AddMouseLook` will scale it, and kept within the game's ±1.45 pitch.
  - The game still takes all of it at its tick, so shots go where the screen pointed.
  - `FRONTLINE_HFR_TRACE=1` confirmed the signs: the game's yaw is the heading, and its pitch is minus the elevation.
- **Left as the game drew them:**
  - views carried by something (`m_attached`: the landing craft, cutscenes), except for the mouse;
  - mounted guns, which turn with the view;
  - split screen (more than one camera);
  - a jump of more than 1.5 m or a turn of more than 0.6 rad in a retrace.
- **Culling.** Frames are culled with the game's camera, so a turned camera would show gaps at the edge. With the high frame rate on:
  - the culling frustum is widened by 2.5 times the last retrace's turn plus 1.7° (`NativeCullTan` in `CFrustum::Set`);
  - every sky face is drawn.

  **Side effect:** objects just off-screen count as drawn and get their bones updated, a small change to the game in Rewritten.

**Game hooks** (shared source, all under `FRONTLINE_NATIVE`, GameCube build unchanged):
- `scene.cpp`: `NativeFrameView`.
- `mainloop.cpp`: `NativePlayerView`, single player only: attached, on a gun, mouse look, the mouse's zoom scale and the pitch.
- `renderlist.cpp`, `skybox.cpp`, `dmesh.cpp`: `NativeDrawClass`.
- `camera.cpp`: `NativeCullTan`.
- `skybox.cpp`: all faces drawn.

**Checks** (headless, release build, M5):
- **Replays match.** `FRONTLINE_HFR_VERIFY=1` draws each frame on the game thread too and compares it with its unmoved replay. 12,600 frames were all byte-identical: intro movies, menus, the D-Day landing and play at 1080p 16:9.
- **Math.** `tests/hfrtest` covers the math: walking, turning, slow frames, cuts, interpolation, the mouse with its pitch limit, and zoom.
- **Pictures.** `FRONTLINE_HFR_DUMP=<folder>` writes each second's frame at 0, ¼, ½ and ¾ of a retrace on. On the beach while turning, the world turns a little further each quarter, while the HUD, crosshair and rifle stay put, with no gaps at the edges.
- **The app** runs with replays on its real display path. On this 60 Hz screen that is 60 presents a second, about 0.1 ms to encode a menu frame.

**Cost** (headless, `FRONTLINE_HFR_RATE=120`, D-Day while walking and turning):

| | Game thread | Display: per present |
|---|---|---|
| 1080p 16:9 | 59.9 fps, CPU 4.2–4.9 ms, no GPU | 120 presents/s; encode 0.8–1.4 ms, GPU 1.6–3.7 ms (about 4,500–5,200 draws) |
| 4K 21:9 | 59.7–60.1 fps, CPU 5.5 ms, no GPU | 120 presents/s; encode 0.6–0.7 ms, GPU 6.1–7.5 ms of the 8.3 a refresh allows (about 5,200 draws) |

- **4K 21:9 at 120 Hz is close to the M5's limit.** The headless display waits for each present's GPU work, so its sampling of the retraces drifts: some game frames are shown once and others three times, where 1080p shows nearly all twice. The camera stays smooth (each present places it for its own time), but anything that moves only with the game's frames steps unevenly.
- At 1080p, the irregular "retraces shown" counts come once a second, from the debug dumps (`FRONTLINE_HFR_DUMP` and the headless frame dump), which stall the offscreen display.

**Fixes after the first test on a 120 Hz monitor (2026-10-27: minor stutters, and unrendered edges on fast turns):**
- **Frame timing (`vi.cpp`).**
  - The VI now keeps the retrace that latched the frame shown. Before, a missed retrace restarted the extrapolation and the camera jumped back.
  - The display shows a flushed frame as soon as its retrace is due. Before, it waited for the interrupt and extrapolated the old frame a retrace further.
  - Both are read in one snapshot, under a sequence lock.
- **Steps.** The change between frames is divided by the game's own step (`NativePlayerView` counts retraces).
- **What's carried on.** A turn or move is carried on only while it keeps the direction of the frame before. Turns slower than 0.004 rad a retrace aren't carried on, so camera shake and head bob aren't thrown further.
- **Mouse.** Mouse movement reaches the platform as it arrives (`FrontlineAddMouseLook`), not once per main-thread tick.
- **Culling.** The margin comes from the mouse movement not yet drawn, plus 3 times its recent top rate (fading over about half a second), plus a 0.06 rad base. `NativeCullTan` now takes the axis.
- **Measures.** `FRONTLINE_PERF` reports, each second:
  - frames shown once, twice or more;
  - uneven and backward camera steps, for turning and moving;
  - presents turned past the culling, and by how much.

  `FRONTLINE_HFR_TRACE=2` logs every present.
- **Results** (headless 1080p, D-Day):
  - nearly every frame is shown exactly twice;
  - backward moving steps went from about 15 a second to 0–4;
  - the remaining turning back-steps were the game's own camera shake;
  - nothing is drawn past the culling in steady turns, walking or 6 rad/s flicks. Only 8 rad/s left-right flicks from rest overran it, 0–3 times a second, by up to 5°.

**Limits:**
- Characters, props, particles and tracers still move in 60 Hz steps; only the camera moves in between. Next: per-object motion, matched by an ID the game passes down (`&m_tm` for static objects, `m_cluster` for characters).
- A fixed-rate 144 or 165 Hz monitor capped at 120 may get 72 Hz or uneven pacing. Set it to 120 Hz, or use variable refresh.
- A record that starts without clearing color starts from the last replay's picture: on the console the EFB keeps the last frame, and the sky covers it in levels.
- Not yet tried on a 120 Hz screen: pacing, smoothness and how the mouse feels need the user's monitor.

### Enemy AI (Rewritten; done, not yet playtested)

**How the original works.** The soldiers' decisions are scripts, not C++.
- Every German runs `SoldierA_Roamer.cbs`: 187 KB, the same in 19 levels, three threads of 79, 998 and 18 states (Alert, Attack, AdvanceToCoverPoint, AttackFromCoverPoint, ChargeTarget, the mounted-gun states, ...). `SoldierB_`/`SoldierC_Roamer`, `Defender`, `Guard`, `Platform`, `StayOnPath` and the `_NoDodge` variants override a few of its states; snipers and machine-gun nests have their own scripts.
- Most decisions are random rolls and timers: the Roamer calls `GetRandomInteger` 300 times and `RegisterTimerEvent` 116 times.
- The C++ is the services those scripts call through built-ins (`bsbifunc.cpp`): sight and hearing (`CAIObject`), aim springs, A* over the level's path nodes, cover search (`CAIFilterGlobal`, `CCoverPoint`) and firing (`CAISoldierDoodad`).
- **Difficulty never touches the AI code.** It picks data: `weapbul_{easy,medium,hard}.dat` (on Hard the Germans' guns are tighter and hit harder: the NPC Kar98 does 3, 5 and 12 damage), the hit-box files, and the health the player carries into the next stage. Accuracy is a byte per placed soldier (`m_aiSkill`: inaccuracy 1.25, 0.75 or 0.333).

**What Rewritten changes.** The scripts stay as they are; their services change.
- **Where:**
  - hooks in `game/ai/enhanced/EnhancedAI.h`, each call inside `#ifdef FRONTLINE_NATIVE` and gated by `NativeAIOn()`;
  - the code in `game/native/ai/`: `state.cpp` (profiles, the per-object table, its own random numbers, tracing), `aim.cpp`, `cover.cpp`, `grenades.cpp`, `director.cpp`, and `ai_math.h` (geometry, tested without the game).
- **When:** Rewritten, single player. `NativeAILevelStart` (`mainloop.cpp`) picks the profile from the difficulty when the level loads.
- **Its own random numbers.** It draws from its own generator, seeded per level, so the scripts' rolls use the game's sequence as before.

**Profiles** (`kProfiles` in `state.cpp`, starting values to tune by playing):

| | Easy | Medium | Hard |
|---|---|---|---|
| Enemy inaccuracy / aim-time cap | x1.0 / original | x0.9 / 1.5 s | x0.7 / 1.0 s |
| Lead on a moving target | none | 40% | 80% |
| Reaction delays (target search, sounds) | x1.0 | x0.75 | x0.4 |
| "Player right there" radius (5 originally) | 5 | 6 | 8 |
| Accurate shooters at once (attack tokens) | 1 | 2 | 3 |
| Callout radius | 10 | 20 | 30 |
| Flankers in a fight of 3 or more | 0 | 1 | 2 |
| Advance in cover scoring; forward cover (type 0) | off | half; on | full; on |
| Enemy grenade cooldown; warning after a throw | 12 s; 0.8 s | 9 s; 0.5 s | 7 s; 0.3 s |

**The changes:**
- **Sight.** The original sets `m_targetVisible` when a target is picked, and only some script checks clear it, so aim followed the player through walls. Each soldier now checks every 0.2 s and aims where it last saw a hidden target.
- **Aim** (enemies of the player):
  - the profile's accuracy and aim time;
  - leading a moving target by part of its travel during the bullet's flight (the original computes the bullet speed but never uses it);
  - the aim error restarts when the target comes back into sight after a second or more, so the first shots at a player breaking cover miss and then close in;
  - soldiers without an attack token aim off the player by up to their initial aim error. They still shoot, which reads as suppression, but only a few are dangerous at once.
- **Friendly fire.** Soldiers hold fire while a squadmate stands in the line of a bullet (not of a grenade).
- **Perception.** Reaction delays scale. The proximity check's radius grows. The perception schedules poll more registrations at once, so checks don't fall behind when there are many soldiers.
- **Cover:**
  - the original's rules still pick the candidates; a score picks the winner: the walk there, whether the threat can see the stand spot (vision lines at crouching heights, kept 0.5 s), whether the peek spot can shoot back, crowding, the player's view, ground gained, and for flankers the angle round the player's side;
  - cover type 0 ("forward far"), which can never match in the original, means forward cover at least halfway to the threat (Medium and Hard);
  - the peek side claimed is one that sees the target, and the peek position is that side's (the original always used the first side the cover allows);
  - a soldier the target has been able to see at its cover for 1.5 s is told the cover is lost (event 0x3E), so it moves.
- **Running away** (`AISetRunAwayMovepoint`): a breadth-first walk over the path nodes for the nearest spot far enough from the danger, preferring one the player can't see. The original's greedy walk is the fallback.
- **Grenades:**
  - each grenade's landing spot is predicted while it flies, and after the profile's delay every soldier near it gets the original's events (0xAC/0xAD for the closest, 0xAE for the others), including ones who walk up later; running away uses the predicted spot;
  - throws try 30, 45 and 20 degrees along 8 segments each, and the grenade leaves at the slope that was clear (the original tries one arc with two line tests, and ignores its angle argument);
  - one enemy grenade at a time, with the profile's cooldown.
- **The squad director** (once a frame, after the AI updates):
  - callouts: squadmates near a soldier who sees the player, and not fighting yet, hear a noise at the player's position after a moment;
  - attack tokens go to the closest soldiers who see the player and pass on every 4-5 s;
  - in a fight of three or more, the Roamers furthest off to the side flank, and the rest hold cover that sees the player;
  - near misses: a soldier the player's bullet passes close to hears where it came from.
- **Original bugs fixed in Rewritten:** `UpdateReactionTime`'s reversed test; tank aim raised for a crouching target; the proximity check's uninitialised field of view; `ChooseTarget` keeping a dead or long-hidden target over a visible one.
- **Left alone:** event 0x7C ("soldier fired", never raised) and the cover "high" events, whose script paths never ran.

**Unfair AI** (2026-10-31; not yet playtested). A toggle on the setup screen's Enemies section (Rewritten only, `FRONTLINE_UNFAIR_AI=1` headless). On Hard, `NativeAILevelStart` picks a fourth profile, "unfair", instead of "hard"; Easy and Medium are unchanged.
- **Perfect aim:** `NativeAIAdjustAim` puts the aim point on the target's current position plus the original's aim height and full lead, so the aim springs' lag and error drop out. Every soldier aims accurately (no attack tokens or misses), the aim error never restarts, and enemy shots leave without the weapon's spread (`NativeAIPerfectShot` in `CWeapon::FireBullet`). Shots are still limited to about 10 degrees off the gun barrel, as in the original.
- **Awareness:** three times each enemy's sight range and hearing radius; reaction delays x0.1; a "player right there" radius of 15; every perception registration polled at once; callouts reach squadmates within 80 units after 0.2 s; and a hidden player's position stays known (aim and `m_lastSeenPosition` follow the player behind cover, although `m_targetVisible` stays honest, so the scripts still know they can't see them).
- **Aggression:** 4 flankers, double the advance weight in cover scoring, a grenade every 3 s, a 0.1 s grenade warning, and a fourth script-bias column (the charge roll as in the original, 30/50/80%, since 2026-12-24; it was x0.4, about 73/100/100%; out-of-sight wait x0.2; off-cover and off-charge timers x0.2 and x0.1; fire bursts x2; waits behind cover x0.2).
- **Rapid punches** (2026-11-02): an enemy within 2.2 of the player strikes every 0.35 s for 10 (20 from behind), holding its gun fire while it does. It's the Fist Fighters mod's melee; see [phase4-status.md](phase4-status.md#fist-fighters-enemy-fists-2026-11-02).
- **Three times the health:** enemy soldiers take a third of each hit's damage (at least 1) from bullets (`HandleBulletCollision`, before the one-shot-kill cheat), explosions and melee impacts (`NativeAIDamageTaken`). The scripts keep their own health numbers, so this is the robust way to triple it. Tanks and other vehicles are unchanged.
- **Harder for a mouse** (2026-12-24, the user's request; unplayed by the user). Unfair was easy with mouse and keyboard, so on Unfair only:
  - **Head shots** do 1.5 times a body shot's damage, not 3 (`headShot` in `kProfiles`, `NativeAIHeadShotScale`). Three times a third was a whole body shot again, and at least half of the 1,381 enemies have 10 health or less, so one M1 Garand head shot killed them.
  - **Charging:** the charge roll is the original's again, so soldiers hold cover, flank and suppress more instead of running into the sights. Squads rush together 6 s after their last assault, not 12 (`assaultRest`).
  - **Enemy bullets** do twice Hard's damage to the player (`damageDealt`, `NativeAIDamageDealt`, in `CPlayerObject::HandleBulletCollision`): a Kar98k 24, an MP-40 10. Only soldiers' bullets count: D-Day's beach guns, which no soldier fires, keep theirs.
  - **Health** comes back after 10 s without a hit, at 12.5 a second ([regen-health-plan.md](regen-health-plan.md)).
  - **No flinching:** a hit doesn't stop an enemy who has a target. `SoldierA_Roamer` enters its hit reaction (logic state 64) only if its instance word 10 is set; it sets it once, at its start, and reads it only for that. `SyncFlinch` (`Aim.cpp`) keeps it 0 while the soldier has a target. Without one it stays 1, since the reaction is what wakes him. 1,302 of the 1,381 enemies have that script or derive from it (`DerivesFrom`), whatever their class is called.
    - `SoldierA_Balcony` (43 enemies) has a hit handler of its own that always reacts, so a bullet that doesn't kill him is taken off his health natively (`NativeAIShrugsOff`). An explosion still stops him.
    - The other 79 (vehicles, the pub, Sturmgeist, D-Day's MMG crews) keep their own scripts' reactions.
    - **Checked** with a temporary build that hit every fighting enemy for 1 every 2 s, on 1_3, 2_1, 2_2, 5_1, 5_2 and 5_4 for 60 s: 78 hit reactions with `flinch=1`, 1 with `flinch=0`, a balcony soldier, fixed since and checked on 1_3 and three more.
  - `FRONTLINE_AI_TUNE` names: `headshot`, `damagedealt`, `flinch`, `assaultrest`. `FRONTLINE_AI_TRACE=1` now also shows enemies' logic state changes.

**Testing:**
- `FRONTLINE_AI=off|easy|medium|hard|unfair` (off, or a profile whatever the difficulty), `FRONTLINE_AI_TUNE=lead=1,tokens=4` (profile settings by name), `FRONTLINE_AI_TRACE=1` (a line per decision on stderr, and the line tests a second).
- `tests/aitest` checks the geometry: the original grenade solver against the game's own integration, the 45- and 20-degree throws landing on the same spot, the arc, segment distance and the tune parsing.
- **Checked so far (2026-10-26):**
  - The GameCube build: `regress.py` reports 0 dropped and 0 missing.
  - Headless, optimized build, Hard:
    - D-Day's Your Finest Hour for 330 s, landing and beach. No Roamers there yet; the beach's shooters are scripted guns.
    - A Storm in the Port's Seaside Stowaway for 330 s, walking and shooting among SoldierB_Roamers and Allied soldiers. The trace shows 114 scored cover picks (46 for flankers), token hand-offs, flank roles, callouts, aim restarts after lost sight, friendly-fire holds, exposed-cover moves, and two enemy grenades 17 s apart. At most 51 added line tests a second. No crash.
  - Classic on the same route: no AI lines, no crash.
  - Not measured yet: hits on the player and other numbers against Classic. That needs a fixed fight to compare.

**The scripts' own decisions** (`game/ai/enhanced/ScriptBias.cpp`):
- **The disassembler.** `tools/bsdis.py` reads a class's `.sin` and `.cbs` from a level archive, read-only. It's also groundwork for Phase 4's script tools.
  - It prints states (level, parent, entry, event and message handlers), code with built-in names, strings and labels, the callers of a function, and a summary per state: its debug strings, the built-ins it calls, the states it moves to, and its rolls and timers.
  - `--check-sites` checks the bias table against a level; all 20 sites match in all 27 level folders.
- **What the Roamer's Logic thread decides** (79 states):
  - Attack (state 39) enters 40, which charges (59) on a 30/50/80% roll by the soldier's aggression byte (trigger 0x77), if it's allowed to charge.
  - Otherwise it takes cover by type: aggressive soldiers try forward cover first (type 0, then 1), cautious ones cover behind them (5, 4).
  - AttackFromCoverPoint (55), when the target has been out of sight for 3–6 s, charges on the same roll or goes back to searching.
  - A grenade close by picks one of throwing it back or warning, diving on it, ducking, or running, weighted by aggression. One by a squadmate makes the soldier run unless a 10/25/40% roll says stay.
- **What the Anim thread decides** (998 states): at cover, each pop-out fires 1–5 cycles of an aiming animation, and each wait behind cover lasts 2–10 cycles of the crouched idle.
- **How it's biased.** `GetRandomInteger` and `RegisterTimerEvent` ask `NativeAIScriptRandom` and `NativeAIScriptTimer`.
  - The call site comes from the interpreter's instruction (`NativeBSInstruction`) and the running thread's code segment. The segment says which class's code it is, along the base classes, so subclasses running the Roamer's code are covered too.
  - A listed site is adjusted for enemies of the player, and only when its arguments are the listed ones.
  - The other 400-odd rolls (mostly animation variants) keep their value. No new random numbers are drawn.
- **The sites, by profile (easy / medium / hard):**

| Site | Effect | Factor |
|---|---|---|
| Charge chance (t0 0x30B) | roll pulled low: Hard turns 30/50/80% into about 43/71/100% | 1 / 0.85 / 0.7 |
| Stay put by a squadmate's grenade (t0 0x328) | roll pushed high: more running on every difficulty | 1.25 / 1.5 / 1.75 |
| Target out of sight at cover before charging or searching (t0 0x220F) | duration | 1 / 0.8 / 0.6 |
| Off cover after one it couldn't reach, 15 s (t0 0x238A) | timer | 1 / 0.8 / 0.6 |
| Off charging after failing to reach the target, 10 s (t0 0x24C3, 0x25C7) | timer | 1 / 0.75 / 0.5 |
| Fire bursts from cover (9 sites in t1) | loop count | 1 / 1.25 / 1.5 |
| Waits behind cover (5 sites in t1) | loop count | 1 / 0.8 / 0.6 |

- `FRONTLINE_AI_TUNE=scriptbias=0` leaves the scripts' decisions alone.

**Still to do:**
- Playtesting on each difficulty, and tuning the profiles and the bias factors.
- The close-grenade reaction is a weighted roll with "dive on it" between "throw back" and "duck", so shifting the roll can't remove it. Making soldiers smarter there would mean changing the weights the script passes, not the roll.

### Enemy drops at death (Rewritten)

The ammo or health an enemy drops now appears the moment it dies. In the original it appeared only once the death animation ended.

- **How the original does it.** The soldier scripts mark the soldier dead (`AISetStatusVar(13, 15)`) as they enter a death state. The drop is `CreateDumpObject`, called once the animation is over.
  - In SoldierA_Roamer (and the subclasses that run its code): death states 26, 67 and 70, which drop in 28, 68 and 72.
  - In SoldierA_MachineGunNest: states 94, 104 and 115.
- **What changes** (`game/ai/enhanced/Drops.cpp`). At those call sites, for enemies (trigger team 2), the drop is made right away, at the soldier's position. The script's later `CreateDumpObject` for that soldier is skipped.
- **Left as they were:** deaths that never drop (a scripted kill by message goes to state 73, which removes the body without a drop), and everything else that drops things (crates, barrels, bottles).
- **Mode:** Rewritten, single player. It doesn't depend on `FRONTLINE_AI`.
- **Trace:** `FRONTLINE_AI_TRACE=1` logs each early drop and how long after it the animation's drop was skipped.

### Bodies stay (Rewritten)

**Since 2026-12-24 they stay for the whole stage,** at most 256: [weapon-slots-plan.md](weapon-slots-plan.md), G2. Below is the first version.

The dead no longer fade away after a few seconds; their bodies stay where they fell for a minute and a half, then fade out.

- **How the original does it.** A dying soldier's script calls `FadeOut` (6–8 s in SoldierA_Roamer's state 76), then `DestroyObject` once the fade is over. `BSGO_Soldier::Destroy` gives back the soldier's slots: the live-soldier count that spawners wait on (`commondata.crp`'s limit), its animated object (the factory has 26 slots in single player), its script, AI, weapons and volumes. The D-Day beach GIs and many other scripts fade the same way.
- **What changes** (`world/Corpses.h`, `game/world/Corpses.cpp`).
  - `FadeOut` still stops the body, but it doesn't fade yet (`NativeCorpseFadeOut`).
  - At `Destroy`, a soldier that was fading is kept as a body. The count, script, AI, weapons, hit volumes and the helmet object are freed as before (the helmet's mesh stays on the head as a bare mesh). Only the animated object is kept, with copies of its two bounding boxes. It is drawn after the scene's nodes, frozen on the death animation's last frame, with no collision.
  - 90 s after `FadeOut`, the body fades over 4 s, using the original's fade in `CSoldierObject::Draw` (run by `NativeCorpsesUpdate` from `CScene::Update`, so it pauses with the game). Then its slot is released.
    - The first version kept bodies until the cap, and the user found it lagged badly as they built up (2026-10-30), so the 90 s hold was added.
  - The factory gets 64 extra slots for bodies, so the living get as many as ever. When they run out, the oldest body out of view is released.
  - Soldiers removed alive (out of sight, to make room under the soldier limit) and scripted removals (state 73) still vanish.
- **Animation matrix caches** (both modes, natively). The skinned and morph caches had 16 slots, and the GPU reads a slot's matrices only when the render list is drawn. With more characters in a frame than that, earlier ones draw with later ones' bones. With 20 or more bodies in view, the rifle vanished. Natively both caches had 128 slots until E2.3, which did away with them ([renderer-plan.md](renderer-plan.md)).
- **Mode:** Rewritten, single player. `FRONTLINE_CORPSES=off` turns it off.
- **Checked** headless on D-Day (Easy, 270 s): 87 bodies kept, the 64 cap reached and recycled, up to 30 drawn in one frame. The rifle stays visible, and bodies lie in their death poses. GameCube build unchanged (`regress.py`: 0 dropped).
  - With the 90 s hold (D-Day, 300 s): 45 bodies faded and were released. The count still levels off at about 60 there, since that many GIs die on the beach within 90 s; other levels should keep far fewer.
- **Cost:** each body in view is re-skinned and redrawn every frame, like a live soldier, though it never moves. Caching a body's skinned pose would make bodies much cheaper if they still cost too much.

### M1 Garand reloads any time (Rewritten)

The Garand can be reloaded with rounds still in the clip, like the other guns. In the original it reloads only once the clip is empty.

- **How the original does it.** On the reload button (the Player script, thread 0, state 0 on event 0x11, word 0xAE, the same in every level), the script reloads (state 10) when there's ammo in reserve and the clip isn't full, except for weapon 14, the Garand, which also needs an empty clip.
- **What changes** (`game/script/ScriptPatches.cpp`, called by `NativeScriptClassLoaded` at the end of `BSFileReadClass`). As the class loads, the 14 in that check becomes a weapon no gun is, so every gun takes the same path. A patch applies only when the words around it are the ones expected. The rounds left in the clip are kept (`CWeapon::DoneReloading` tops it up from the reserve). The reload animation is the original one.
- **Mode:** Rewritten. Classic loads the script as it is.
- **Checked** headless on D-Day (Easy): Rewritten reloaded the Garand at 6 and 5 rounds of 8; Classic refused the same presses. GameCube build unchanged (`regress.py`: 0 dropped).

### Faster guns, true semi-automatics and Full Auto Springfield (Rewritten)

The player's guns fire faster. The semi-automatics fire a shot for each trigger pull, as fast as the trigger is pulled. The Springfield can be made fully automatic in the Settings window.

- **How the original does it.** Every gun fires for as long as the trigger is held, a shot each `m_refireRate` frames from the level's weapon table (`weapbul_easy/medium/hard/mp.dat`; the player's guns have the same rates in every level and single-player difficulty). So the Garand and the pistols are slow automatics, and tapping faster gains nothing.
  - The fire button sends the Player script event 0x10 each frame it's held, and 0x94 once released. The script (state 8) plays the firing animation, whose event 0x7D calls `PlayerFireMyWeapon` and sets the weapon shooting. `CWeapon::Update` fires once the refire wait is over and sends 0x15. On 0x15 the script fires again if the button is still held; otherwise it stays in state 8 until the animation ends (about half a second for the Garand). A press during that time is lost.
- **What changes** (`weapons/RewrittenWeapons.h`, `game/weapons/RewrittenWeapons.cpp`). The rates, in frames between shots at 60 a second:

  | Weapon (type) | Original | Rewritten |
  |---|---|---|
  | Colt .45 (6), Walther P38 (7), silenced pistol (8), M1 Garand (14), Gewehr 43 (16) | 20, 20, 40, 30, 40 | 2, a shot a pull |
  | Springfield (15), a bolt action | 90 | 60, or 7 with Full Auto |
  | Thompson (20) | 4 | 3 |
  | MP40 (21) | 5 | 4 |
  | StG 44 (24) | 8 | 6 |
  | BAR (25) | 9 | 7 |
  | Shotgun (29), a pump action | 55 | 40 |
  | Bazooka (30), Panzerschreck (32) | 200 | 140 |

  - `FireBullet` and `PlayerGetWeaponRefireRate` (which times the wait before an empty gun reloads) take the rate from `NativeRefireRate`.
  - For a semi-automatic, once a pull has fired (`NativeWeaponFired`), the held button reads as released (`NativeTriggerInput` in the player's firing), so holding it fires once. A new pull while the script is still in state 8 sends 0x10 and 0x15, so it fires at once.
  - Quick clicks, after the user found fast clicking still slow in the app (2026-11-01):
    - The app read the mouse buttons once a refresh, so a click that went down and up in between never reached the game. `Input.swift` now keeps a button pressed since the last send on for that send.
    - The shot comes the frame after the press, so a click released before then lost it. A pull let go before its shot now stays on until it fires (at most 12 frames).
  - Grenades, mounted guns and everyone else's weapons keep their rates. Multiplayer is unchanged.
- **Full Auto Springfield:** a toggle in the Settings window's Weapons section, which applies while the game runs (`NativeFullAutoSpringfield`, `FRONTLINE_FULL_AUTO=0|1`). Held, the Springfield fires every 7 frames, restarting its bolt animation each shot.
- **Mode:** Rewritten, single player.
- **Checked** headless on D-Day (Easy) with the Garand:
  - Six taps 0.15 s apart fired six shots, and four taps 0.1 s apart fired four. Holding for 2 s or 3 s fired once.
  - Seven clicks of one frame and seven of two frames, 0.1 s apart, each fired on its click.
  - The Garand forced to Full Auto's rate fired every 0.133 s while held, the path the Full Auto Springfield takes.
  - Classic kept the original 0.52 s rhythm. GameCube build unchanged (`regress.py`: 0 dropped).
  - Not checked: the automatics' new rates and the Springfield itself in play (none can be picked up early on the D-Day route), and the Settings toggle in the app.

### Sniper rifle crosshair (Rewritten)

The Springfield (15) and the Gewehr 43 (16) had no crosshair until they zoomed into the scope: their weapon entries in `level.viv` name only the scope overlay (`allied_`/`german_sniperoverlay.gsh`), with no crosshair sprite (field 5, `m_pSprite2`), so `CPlayerObject::Draw` skipped them.

- `NativeLoadRifleCrosshair` (in `CPlayerObject::Init`, beside the mounted gun's crosshair) builds a sprite of `crosshair1.gsh`, the other guns' crosshair, which is in every level. `NativeRifleCrosshair` hands it to `Draw` for those two rifles when the weapon has none of its own (`weapons/RewrittenWeapons.h`, `game/weapons/RewrittenWeapons.cpp`).
- It shows when the other guns' does (the crosshair option, on by default on Easy), and the scope still replaces it when zoomed. Single player and multiplayer.
- **Mode:** Rewritten. Classic is unchanged.
- **Checked** headless on D-Day (Easy) with a temporary override that drew the borrowed sprite for the Garand: it loaded and drew at the centre of the view. GameCube build unchanged (`regress.py`: 0 dropped). Not checked with the rifles themselves, which the D-Day route doesn't reach.

### Pause in the background (both modes)

The game pauses itself when the app goes to the background or its window to the Dock. Before, it kept running with every key let go, so a player who switched apps mid-fight came back dead.

- The app (`GameView.swift`) sends one press of `NATIVE_ACTION_PAUSE` (`FrontlinePressAction`, `frontline::PressAction` in `pad.cpp`) on `NSApplication.didResignActiveNotification` and `NSWindow.didMiniaturizeNotification`, only while the player is playing.
- The game takes it like Esc: `input.cpp` maps the pause action only while `Playing()`, so it does nothing in menus, during the D-Day intro's states or the death fade. The pause menu pauses the music and effects as always.
- Not on losing the key window, so the Settings window can be used while playing (the field of view changes live).
- Settings: "Pause when Frontline is in the background" (`pauseInBackground`, on by default).

### Display stays awake (both modes)

A game controller's input doesn't reset the system's idle timer, and long stretches play without any input (D-Day's landing), so the display dimmed and slept. `Power.swift` (`DisplayAwake`) holds an `IOPMAssertion` (`PreventUserIdleDisplaySleep`) while the game runs and the app is active, and lets it go in the background. `pmset -g assertions` shows it.

### Skippable logo and title (Rewritten)

At boot, the EA logo and the Medal of Honor title movie can be skipped with any face or menu button, as the intro movie already could (2026-11-14). Classic keeps them unskippable, as the original has them. `main()` in `Moh2.cpp` passes `skippable` to `RCMP_PlayMovie` (false on the GameCube). One press skips one movie: each is a separate play, and the movie player reads presses, not held buttons. Headless, Rewritten with START at 4.5 s and 6.5 s ended the logo at 86 frames and the title at 117, against 281 and 254 in Classic.

Headless menu routes timed for Classic (START at 8 s and 12 s) land elsewhere in Rewritten, since those presses now skip the logo and title.

### Soft limiter (Rewritten)

Rewritten's mix goes through a soft limiter instead of the DSP's hard clipping (D-Day's beach overloads the output when explosions land on music and dialogue). Classic keeps the clipping.

- **Where:** the main bus's final clamp to 16 bits in `audio.cpp` (`RunFrame`). `audio_out.cpp` only receives samples already clipped, so the limiter can't go there.
- **How** (`platform/src/audio_limiter.{h,cpp}`): a stereo-linked peak limiter with 1.5 ms of lookahead, a -0.5 dBFS ceiling and an 80 ms release.
  - Each frame's need is ceiling / peak; the gain takes the smallest need over the lookahead, recovers exponentially, and is averaged over the lookahead, so it has reached each peak's need when that peak comes out.
  - While nothing nears the ceiling the gain is exactly 1: samples come out unchanged, 47 frames (1.5 ms) late. The release runs in double precision; in float its last small steps stalled short of 1.
- `FRONTLINE_LIMITER=off` keeps the clipping for comparison; `FRONTLINE_AUDIO_TRACE=1` also counts the frames turned down.
- **Tests:** `tests/limitertest` checks quiet input comes out bit-identical (only delayed), loud input never passes the ceiling or clips, the channels share one gain, the gain is down before a peak and back up over about 80 ms.

### Field of view (Rewritten, live)

The view's width can be set from 70° (the original, across at 4:3) to 110° in the Settings window, while playing. Classic stays at 70°.

- **The game:** `NORMAL_FOV` (`include/game/player.h`) is the normal view's half-angle: 35 on the GameCube, `NativeBaseFov()` natively (35 in Classic). The player's view returns to it after zooming, it starts there, and the mouse's zoom scaling and the high frame rate's look scale measure against it (`player.cpp`, `mainloop.cpp`), so mouse sensitivity at the hip doesn't change with it.
  - Zooms keep their own angles: scopes (5–35), iron sights (the weapon's own), binoculars.
  - The weapon in hand is drawn at the original's angle at most (`player_weapon_object.cpp`), so a wider view doesn't shrink the gun; zooms narrower than that still apply.
  - Culling follows, through `CCamera::SetPerspective`. Widescreen widens it further (Hor+): 90° at 4:3 is about 106° across at 16:9.
- **The platform:** an atomic in `settings.cpp` (`SetFieldOfView`), set by the app each frame (`Renderer.step`), so moving the slider changes the view at once (the game eases to it at its zoom rate). `FRONTLINE_FOV=<degrees>` sets it headless.
- GameCube build unchanged (`regress.py`: 0 dropped).

### Key remapping (both modes)

The Settings window's Keyboard and mouse section rebinds the playing actions: up to two keys or mouse buttons each (the side buttons too). Click a slot, then press the key or button; Esc cancels, Delete clears. A key taken from another action says so. Reset to Defaults goes back to the original layout.

- **Actions:** move (4), walk, jump, crouch, action, fire, aim, reload, melee, next and previous weapon, center view, hint, frag counts and pause. Previous weapon is new on E; center view starts unbound. The menu keys (arrows, Return, Esc/Delete, Space, X Y Z L R) and the wheel stay fixed.
- **Where:** `Bindings.swift` (the actions, defaults, saving to the `keyBindings` default, names), `BindingsView.swift` (the Settings section). Keys are captured with `GCKeyboard`'s handler, so they're the same codes the game's input reads; Command and Delete can't be bound.
- **Applies at once:** `Input` rebuilds its tables when the saved bindings change, and hands the game the new names (`publishKeyLabels`). Prompts and menu icons are made as a screen or level loads, so they name the new keys from the next one. `NativeKeyLabel` hands out a copy, since the names now change while the game runs.
- **Prompt length:** a prompt shows 49 characters, and the longest one with an action in it ("Press F to Wear Uniform and Conceal Weapons") has room for a name of 7. Longer names ("Right Mouse Button", "Keypad 5", "Caps Lock") have short forms ("RMB", "KP 5", "Caps") that `prompts.cpp` uses when the full one won't fit. `tests/datacheck` checks every rewritten prompt with each long name.

### Changing levels in place (both modes)

The game no longer relaunches the app between levels. The window, fullscreen and focus stay, and so do the Metal device with its compiled pipelines and the sound output; a level change is a moment of black screen, as on the console.

**Why it relaunched.** The game leaves a level by booting a stub program (`LoadElf::RunModule`) that boots the game again: everything starts over except the block LoadElf keeps. Natively that was an `execv` of the whole process.

**The game image.** The game (the decomp's units and `game/native/`) is now its own Mach-O bundle, `FrontlineGame.so` (`game/CMakeLists.txt`):
- The app loads it from `Contents/Frameworks` and headless from the build tree (`frontline::LoadGame`; `FRONTLINE_GAME_IMAGE=<path>` overrides). Its static initializers run there, on the main thread, as before main() used to.
- It calls the platform layer in the executable, which links all of it and exports it (`frontline_game_host`). The platform calls only two functions in the image, `FrontlineGameEntry` and `FrontlineGameFree` (`game/entry/Entry.cpp`).
- Its `operator new` and `delete` stay its own: the platform layer and the app use the system allocator everywhere now.
- The 32-bit address map covers both images: the game's at `0x80000000`, then the executable's (the game keeps pointers to platform statics such as the default thread's `OSThread`). See ADR 0001.
- The Xcode build's hardened runtime needs `com.apple.security.cs.disable-library-validation` (`FrontlineMac.entitlements`) to load an ad-hoc signed image.

**The reboot** (`platform/src/os/reboot.cpp`, ADR 0002):
- **Snapshot:** `StartGame` first saves the game image's writable segments (2 MB), the arena's non-zero pages (1.4 MB), the OS heaps and arena bounds, and the default thread's `OSThread`: the state the game's static initializers left.
- **Reboot:** `RunModule`'s thread leaves without handing the baton on. A host thread ends every game thread, drops the work in flight (DVD reads finish first; alarms, VI and PAD callbacks, AX voices, ARAM allocations and the decoded textures go), clears the interrupts, maps fresh arena pages and copies the snapshot back into them and into the image, and starts `main()` on a new default thread. The LoadElf block stays where it is. It takes about 5 ms.
- Host threads (retrace, alarms, audio frames, disc) keep running; the display shows black meanwhile, as the game set it.
- `FRONTLINE_RESTART_EXEC=1` relaunches as before; `FRONTLINE_REBOOT_TRACE=1` prints the snapshot's size and each reboot's time.

**Autorelease pools.** Game threads have no run loop, so Metal's autoreleased command buffers, encoders and pass descriptors were never released. Within one process per level that was bounded; rebooting in place it wouldn't be. `DrawDone` now drains a pool each frame. `ReadDisplayedFrame` (the frame dumps) has its own: each readback had kept its 1 MB pixel buffer.

**Checks** (headless, release build, D-Day on Easy):
- Abort Mission from the pause menu reboots in place (about 4.5 ms) to the post-level screen. Replay Level loads the level again and plays it. Three reboots in a row ran in one process.
- That screen matches the exec restart's pixel for pixel, except the menu icons: after the in-place reboot they follow the device used last (a controller here), where a new process started on the keyboard's.
- Memory stays flat: 160-170 MB in each level, about 120 MB at the shell after each reboot. Before the pool fixes, with frame dumps on, it grew 1.1 MB a second.
- The app boots from the image in its Frameworks folder.
- The GameCube build is unchanged (`regress.py`: 0 dropped).

### Modern renderer (Rewritten)

Started 2026-10-30. A second renderer for Rewritten draws the world, props and characters natively, with per-pixel lighting, and brings back the blob shadows the game was designed with. Classic and Rewritten with Renderer = GX keep the GX path as it is. The plan was approved with these choices:
- **Native meshes.** Meshes are kept on the GPU and transformed, skinned and lit there, with shaders of the renderer's own. Today the GX layer transforms and lights every vertex on the CPU, and only clip positions and lit colors reach the GPU, so per-pixel lighting can't be added at the shader level.
- **Lighting.** Per-pixel lighting first keeps the original light model. A separate **Corrected lighting** setting switches to true directional lights: the original loads characters' unit light directions as light *positions* (`dmesh.cpp` `CPartBin::Link`), which lights them from the camera. That still has to be confirmed in Dolphin.
- **Shadows:** blob shadows only. The GameCube version draws no shadows at all: `CCptShadowBin` is empty in retail, and `noCharacterShadows` is set. Shadow maps and SSAO are left for later.
- **60 fps only:** the Modern renderer turns the high frame rate off.

**How it fits in.** The three lit bins (`CCPTMatBin` world, `CMSHMatBin` static meshes, `CPartBin` characters and the weapon in hand) keep making their GX state calls.
- Inside a bin's scope (`NativeMeshBin`, `frontline/render.h`), the renderer takes over `GXCallDisplayList`. It draws the list from a cached GPU mesh, with the GX state of the moment as its material, into the same EFB pass. Anything it can't draw falls back to GX for that call.
- This keeps exact what later bins inherit from the GX state (decals and particles draw on it), and the bins' quirks: an untextured static mesh keeps the last texture, and `CCPTMatBin` keeps its last vertex format in a static.

**Milestones:**
- M0 groundwork
- M1 world
- M2 static meshes
- M3 characters and weapon
- M4 per-pixel lighting
- M5 corrected lighting
- M6 blob shadows
- M7 performance

**M0, groundwork (done 2026-10-30; nothing drawn differently):**
- **Settings:** `SetModernRenderer`/`SetCorrectedLighting`/`SetBlobShadows` and the bridge's `FrontlineSet*`.
  - Headless: `FRONTLINE_RENDERER=gx|modern`, `FRONTLINE_LIGHTING=original|corrected`, `FRONTLINE_SHADOWS=off|blob`.
  - The hooks `NativeModernRender`, `NativeCorrectedLighting` and `NativeBlobShadows` are 0 in Classic. Corrected needs Modern, and Modern turns `HighFrameRate()` off.
  - The setup screen's pickers come with the first milestone that draws something.
- **Bin scopes:** `NativeMeshBin(NATIVE_BIN_*)` at the start and end of the three `Link`s (`platform/src/mesh/`).
- **The seam with GX** (`gx/gx_efb.h`): the open pass and its encoders, the viewport and scissor in EFB pixels, the depth and blend state, the pipeline descriptor, and the TEV uniforms with their textures and samplers.
  - These are factored out of `SubmitTriangles` (`FillFragUniforms`, `ViewportScissor`) and `BeginPass` (`ResetBound`), unchanged.
- **The vertex stage** (`gx_vertex.h`):
  - `DecodedVertex` and `DecodeVertices`, decoding without transforming.
  - `TriangleIndices` for 16- or 32-bit indices.
  - `ScanDisplayList` with a `ListVisitor`. It applies a list's CP and XF loads as before and hands its draws to the visitor; `RunDisplayList` is the GX visitor.
- **`FRONTLINE_PERF`** adds the CPU time of display lists per bin ("lists: world, props, characters, viewmodel, other").

**Where the CPU goes.** D-Day, in play and walking, 40 s averaged, release build on an M5:

| | CPU a frame | world lists | props | characters | weapon | GPU |
|---|---|---|---|---|---|---|
| Classic | 6.0 ms | 2.6 | 1.0 | 0.4 | 0.8 | 1.5 |
| 1080p, 4x MSAA, 2x draw distance | 6.4 ms | 2.6 | 1.0 | 1.0 | 0.8 | 4.0 |
| 4K, 4x MSAA, 2x draw distance | 6.6 ms | 2.3 | 0.9 | 1.6 | 0.7 | 7.5 |

The three bins' display lists are 75–85% of the game thread's CPU frame. That is the vertex stage's transform and lighting, plus copying vertices to Metal, and it's what the native meshes move to the GPU.

**Checks:**
- **Classic picture:** hashes of every frame copy (`FRONTLINE_GX_HASH`) over boot, menus and the D-Day landing, against two runs of the build before.
  - Headless runs differ in timing, so only movies and menus repeat exactly: 1,444 copies were the same in both earlier runs.
  - Before the level, the new build matched 1,443 of the first run's, where the two earlier runs matched each other on 1,431.
  - The 12 later copies it missed are the landing's underwater shot, which the new run left about a second sooner (same pictures).
- **Rewritten at 1080p:** the same comparison is in range (1,197 and 1,432 against two new-build runs' 1,199).
- **GameCube build:** unchanged (`regress.py`: 0 dropped).
- **Lit 3D frames never repeat exactly headless,** so frame hashes can't check the native meshes. M1's comparator (`FRONTLINE_NATIVE_VERIFY`) draws each intercepted list both ways in one run and compares the pictures.

**M1, the world drawn natively (done 2026-10-31).** With Renderer = Modern, the level's compartments are drawn from meshes on the GPU, and the picture is the same as GX's.
- **The interception.** Inside the world bin's scope, `GXCallDisplayList` goes to `mesh::Call` (`platform/src/mesh/mesh_draw.mm`).
  - The list is decoded once, as GX would run it (`ScanDisplayList` with a mesh visitor), into 40-byte vertices and 16- or 32-bit triangles. They live in 8 MB chunks of shared GPU memory; a chunk goes when no mesh in it is left.
  - The draw goes into the same EFB pass, between GX's own draws.
- **The vertex stage** (`mesh_shader.cpp`) is GX's `Transform` and `LightChannel` line for line, compiled without fast math. Colors go through a table of i/255, so they're exactly the floats GX's vertex stage reads.
- **The pixels.** It writes the TEV shader's vertex output, and the pipeline uses GX's own specialized `tev_fragment` (`EfbPipeline`: a vertex variant in the shape key). So TEV, fog, alpha test and alpha to coverage are GX's code.
- **The cache** (`mesh_cache.mm`) is keyed by the list's address. An entry is good while these are unchanged:
  - the list's size and first 64 bytes;
  - the vertex format, hashed again only when `g_formatGeneration` changes;
  - any array base or stride the list reads without setting it.

  A hit makes the list's array writes, as running it would.
  - `NativeMeshForget` in `CCompartment::Init` (and `InitChunk`) forgets a compartment's lists when it streams into a reused block.
  - `ResetMeshes` (after `ResetGx` in `reboot.cpp`) forgets all of them.
- **Making meshes** is budgeted at 2 ms a frame; over that, GX draws the list that frame.
- **Per-call fallback to GX:**
  - a GX state the vertex stage doesn't do: more than two texture coordinates, or sources other than position, normal, coordinate 0 or SRTG;
  - vertex attributes beyond position, normal, color 0 and coordinate 0;
  - XF loads inside the list;
  - a pipeline still compiling.
- **Settings:** the setup screen's Renderer picker, "GX (original)" or "Modern (in progress)". Modern locks the frame rate at 60.
- **Debugging:**
  - `FRONTLINE_NATIVE_BINS=world,prop,character,viewmodel` (the bins done so far by default);
  - `FRONTLINE_NATIVE_DEBUG=native` tints native draws green;
  - `FRONTLINE_NATIVE_MESHCHECK=1` decodes every list again at each draw and reports a mesh whose data changed;
  - `FRONTLINE_PERF` adds a "native" line: draws, fallbacks by reason, meshes made, MB of meshes.
- **The comparator:** `FRONTLINE_NATIVE_VERIFY=1`.
  - GX draws each intercepted list into the EFB alone (`EfbMainOnly`), and the native path draws it into the second EFB. Every other draw goes to both with the same pipeline.
  - Each frame copy is compared, printing differing pixels, those off by more than 2 and 8, and the most.
  - `FRONTLINE_NATIVE_VERIFY_DUMP=<folder>` writes the first frames that differ by more than 8, both pictures and their difference.

**Checks:**
- **Same picture.** With `FRONTLINE_MSAA=1 FRONTLINE_GX_ORIGINAL_FILTERING=1`, through boot, menus, the D-Day landing and walking up the beach: 11,400 frame copies compared, **none differed**. About 2,200–3,300 lists a frame were drawn natively (60–107k triangles), with no fallbacks.
  - The comparator does see a difference: with the tint on, 1,453 copies differed, by up to 32.
- **Reboot:** aborting the mission and replaying it rebooted in place in 4.1 ms. Native drawing resumed; 16,500 copies compared, none differed, and `MESHCHECK` found nothing stale.
- **Streaming:** walking the beach at 1080p with 4x MSAA, `MESHCHECK` found nothing stale.
- **`FRONTLINE_GX_VERIFY` with Modern** (native draws go to both EFBs alike): no pixel off by more than 1/255, as with GX alone.
- **Classic unchanged:** it shares 1,432 of the pre-level frame hashes with the baseline, where the two baselines share 1,431.
- **GameCube build:** unchanged (`regress.py`: 0 dropped).

**Cost.** Rewritten, 4x MSAA, 2x draw distance, D-Day walking, 40 s of play each. What's on screen differs between runs (the 1080p Modern run had more soldiers in view), so frame totals vary; the world's lists are the comparable part:

| | CPU a frame | world lists | props | characters | weapon | GPU |
|---|---|---|---|---|---|---|
| 1080p, GX | 6.18 ms | 2.42 | 0.87 | 1.19 | 0.66 | 4.29 |
| 1080p, Modern | 6.35 ms | 1.17 | 1.07 | 2.01 | 0.75 | 4.32 |
| 4K, GX | 6.36 ms | 2.40 | 0.88 | 0.93 | 0.79 | 7.73 |
| 4K, Modern | 5.73 ms | 1.14 | 0.97 | 1.44 | 0.77 | 8.11 |

- **CPU:** the world's lists take half the time, about 1.25 ms a frame less.
- **Per call:** what's left, about 0.45 µs, is taking the GX state each time (TEV uniforms and the shape key, light and matrix uniforms). M7 can skip that when nothing changed.
- **GPU:** about the same.
- **Memory:** 16 MB of meshes for D-Day.

**M2, props drawn natively (done 2026-10-31).** Static meshes (`CMSHMatBin`) go native too:
- props, tanks, crates and trees;
- soldiers' attached weapons and gear;
- thrown objects;
- the 3D muzzle flashes.

Their lists set their own arrays as the compartments' do. Everything else comes from the GX state at the call, so nothing new was needed in the renderer:
- the model-view matrix the bin loads into slot 0 for each record;
- the record's lights, in the original's model space;
- an untextured chunk keeping the last material's texture and cull mode.

- **Changes:**
  - `FRONTLINE_NATIVE_BINS` now defaults to `world,prop`.
  - `CStaticMesh::Init` forgets its lists (`NativeMeshForget`), as compartments do.
  - The setup screen's note says what Modern draws.
- **Faster check:** `FRONTLINE_NATIVE_VERIFY` now waits and compares only on frame copies the Modern renderer drew in. Without native draws the two EFBs are the same by construction, and waiting at every copy slowed the menus enough that a scripted route (Seaside Stowaway's) took a different path.

**Checks:**
- **D-Day,** landing and walking up the beach: 15,000 frame copies compared, none differed. `MESHCHECK` found nothing stale.
- **Seaside Stowaway** (St. Mathieu: crates, trees, roamers): 4,200 copies with native draws compared, none differed. Nothing stale, and no fallbacks.
  - Tinted (`FRONTLINE_NATIVE_DEBUG=native`), the crates are green with the ground and trees.
- **Reboot and Classic:** the reset path and the GX code Classic runs are the same as M1's. The only backend change is inside the native-verify check.
- **GameCube build:** unchanged (`regress.py`: 0 dropped).

**Cost.** Same route as above, Modern with world and props native, 40 s of play each. The GX rows are M1's:

| | CPU a frame | world lists | props | characters | weapon | GPU |
|---|---|---|---|---|---|---|
| 1080p, GX | 6.18 ms | 2.42 | 0.87 | 1.19 | 0.66 | 4.29 |
| 1080p, Modern | 5.34 ms | 1.27 | 0.24 | 1.19 | 0.97 | 3.83 |
| 4K, GX | 6.36 ms | 2.40 | 0.88 | 0.93 | 0.79 | 7.73 |
| 4K, Modern | 5.63 ms | 1.23 | 0.26 | 1.86 | 0.79 | 8.73 |

- **CPU:** the two native bins take 1.5 ms a frame instead of 3.3.
- **GPU** follows what's in view (the 4K Modern run had more soldiers on screen: characters 1.86 ms against 0.93).

**M3, characters and the weapon drawn natively (done 2026-10-31).** `CPartBin` goes native, and with it everything lit in a level: soldiers, the kept bodies, and the weapon and hands in view. `FRONTLINE_NATIVE_BINS` now defaults to all four bins.
- **Skinning:** the vertices keep their matrix index (PNMTXIDX). At each call, the vertex stage gets the bone matrices the bin just loaded into the position and normal slots (`GXLoadPosMtxIndx`, `GXLoadNrmMtxImm`), as GX reads them.
  - A model's lists are shared by every soldier wearing it. Their arrays (`GXSetArray` before the call) are the inherited bases the cache checks.
- **Morph meshes** (`dmmorph.cpp`) write a new list each frame, with positions and normals inside it (direct attributes), into alternating buffers. Such lists are never cached.
  - Any list with direct vertex data is decoded at each draw into the frame's vertex memory, the same memory GX's own draws use (`EfbUpload`), and drawn from there (`TransientMesh`).
  - D-Day draws up to about 10 a frame. `FRONTLINE_PERF` counts them as "transient".
- **The weapon in hand** draws after the bin's depth-clearing copy, in the pass that begins there, like GX's draws.
- **Fades** (the ambient alpha, `DMLightingScaleAlpha`) come through the alpha channel's lighting, as on the console.
- **Forgetting:** `CDMesh::Init` forgets its lists, as compartments and static meshes do.

**Checks:**
- **D-Day,** landing and walking with soldiers, bodies and the rifle in view: 15,000 frame copies compared, none differed. Nothing stale, no fallbacks.
- **Abort and replay:** reboot in 4.2 ms, then 13,800 copies, none differed. At the replayed landing about 3,900 lists a frame were drawn natively (148k triangles; the world alone was 106k).
- **Seaside Stowaway:** 8,400 copies, none differed.
- **Tinted:** the rifle and hands, soldiers, obstacles and ground are all green. Only the HUD is GX's.
- **GameCube build:** unchanged (`regress.py`: 0 dropped).

**Cost.** Same route, every bin native, 40 s of play each. The GX rows are M1's:

| | CPU a frame | all four bins' lists | world | props | characters | weapon | GPU |
|---|---|---|---|---|---|---|---|
| 1080p, GX | 6.18 ms | 5.14 | 2.42 | 0.87 | 1.19 | 0.66 | 4.29 |
| 1080p, Modern | 5.08 ms | 2.76 | 1.71 | 0.39 | 0.57 | 0.09 | 4.15 |
| 4K, GX | 6.36 ms | 5.00 | 2.40 | 0.88 | 0.93 | 0.79 | 7.73 |
| 4K, Modern | 4.91 ms | 2.67 | 1.74 | 0.37 | 0.47 | 0.09 | 8.51 |

- **CPU:** the lists take about half the time.
- **The weapon in hand** drops most (0.7 ms to 0.09): a few big skinned lists that GX transformed and lit vertex by vertex on the CPU.
- **Scene variance:** this run had more of the world in view than M2's (about 2,000 native draws a frame against 1,400), so its world time is higher.
- **Worst frames** (headless hitches) are in GX's range: 23–27 ms against 21–36.

**The default renderer** stays GX for now. Modern draws the same picture faster, but until per-pixel lighting (M4) there's nothing to see.

**M4, per-pixel lighting (done 2026-10-31).** Modern lights lit models per pixel, with the original light model unchanged (the camera "headlight" included): characters, the weapon in hand, props, and world nodes reached by a dynamic light.
- **The vertex stage** (`mesh_vertex_lit`) hands on three things:
  - the eye-space position;
  - the normal as GX transforms it, not renormalized, with its length;
  - the vertex's color 0.
- **The fragment stage** (`tev_fragment_lit` in `gx_shader.cpp`) normalizes the interpolated normal back to its interpolated length. That keeps GX's magnitudes: the game's s8 normals aren't unit length, and neither are scaled matrices.
  - It runs `LightChannel` for both channels and hands the result to the same TEV code. `tev_fragment`'s body became `Tev()`, which both fragment stages call.
  - It lights color and alpha in one pass when their controls match, as the game always sets them, and visits only the lights in the mask.
- **Unlit draws stay per vertex,** since per pixel gives them the same result. That's most of the world (baked vertex color), plus draws with an SRTG coordinate, which needs the lit color.
- **Pipelines:** a lit bit beside the vertex variant in the shape key picks the lit fragment stage (`EfbPipeline(…, lit)`).
- **Debugging:**
  - `FRONTLINE_NATIVE_LIGHTING=vertex` keeps M3's per-vertex lighting, the parity mode.
  - `=alternate` switches between the two every 5 seconds, to compare their cost on the same picture.
  - `FRONTLINE_NATIVE_VERIFY_DUMP_FROM=<copy>` starts the comparator's dumps at a frame copy.

**Checks:**
- **Per vertex** still matches GX exactly: 12,000 copies compared on D-Day, none differed.
- **Per pixel** changes the lit models only. The comparator's difference images light up on the rifle, hands and soldiers, by up to 54/255 over a run, and the rest of the frame matches GX.
  - The look: the rifle's receiver and stock show their faces a little more distinctly, with darker undersides. The change is subtle, because the original model is mostly ambient light plus a light at the camera. M5's corrected lights are the bigger change.
- **Classic unchanged after the TEV refactor:** it shares 1,432 of the pre-level frame hashes with the baseline, where the baselines share 1,431. `FRONTLINE_GX_VERIFY` still finds nothing over 1/255.
- No new shader or pipeline errors. No fallbacks while pipelines compiled during play.

**Cost:**
- **1080p:** GPU 4.17 ms against M3's 4.15 (D-Day walking, 40 s). CPU 4.9 ms.
- **4K with 4x MSAA,** the worst case, as an A/B on one paused scene (`alternate`): per pixel costs 0.61 ms more GPU (8.51 against 7.90) with the rifle and arm filling much of the frame. Before lighting color and alpha in one pass it cost 0.95. That's a little over the plan's 0.5, with 60 fps unaffected.

**M5, corrected lighting (done 2026-10-31).** A setting under Modern: setup screen "Lighting: Original / Corrected", or `FRONTLINE_LIGHTING=corrected`. Original stays the default.
- **What the original does.** Characters and props get an ambient and up to three directional lights from the level's light volumes (`lightvolman.cpp`, or the level's defaults).
  - Their directions point toward the light. Characters' are rotated into eye space (`DMLightingUpdate`); props' into model space (`UpdateLightingParams`).
  - The bins load them with `GXInitLightPos` as *positions*, so GX takes the direction from the vertex to that point about a unit from the eye. That lights everything from the camera, a "headlight".
  - Props also keep their normals in model space (the bin never loads a normal matrix) while their positions are in eye space.
- **Corrected, in the lit fragment stage** (`LitUniforms.mode = 1`), for the character, weapon and prop bins:
  - The lights are directions: diffuse is N·normalize(L), with unit normals.
  - Props' lights are turned into eye space by the model-view matrix, and their normals come from its cofactors (`kMeshNormalsFromPosition`).
  - A fading character's alpha is the material's, an even fade. GX lights the alpha too.
  - The world's lights are true point lights already, so the world bin keeps GX's equation (per pixel).
- **Point lights.** The original folds the strongest dynamic light near an object into one of its directional slots, as a direction. With Corrected that fold is skipped (`CAnimated::Draw`, `UpdateLightingParams`), and every visible scene light lights characters and props per pixel from where it is.
  - The falloff, 1 − d²/r², is the game's own weighting when it picks one.
  - `CScene::Draw` hands the lights over in eye space: `NativeGatherSceneLights` in `game/render/SceneLights.cpp`, then `NativeSceneLights`. That's up to 16.
  - `FRONTLINE_PERF` counts them.
- **Unchanged:** Classic and Rewritten's GX renderer, and Modern's Original lighting. Corrected needs per-pixel lighting; with `FRONTLINE_NATIVE_LIGHTING=vertex` only the skipped fold applies.

**Checks:**
- **Directions:** D-Day's key light in eye space is about (−0.82, 0.39, 0.42) for the weapon. Props' model-space light turned by their model-view comes out the same, (−0.82, 0.39, 0.43). In world space that's about 19° above the horizon, so the vectors point toward the light as read.
- **Look:**
  - D-Day: the rifle and hands are darker and shaded by the overcast key light, where the original lit everything facing the camera.
  - Seaside Stowaway: the pistol's top and left take the sun, and its right side is in shade.
- **Point lights:** D-Day and Seaside Stowaway had none in view. A test light (`FRONTLINE_NATIVE_DEBUG=pointlight`, red, at the camera) turns the hand and the gun's camera-facing faces red, as it should.
- **Per vertex** still matches GX exactly (the comparator found no differing copy).
- **Classic hashes unchanged.**
- **GameCube build:** unchanged (`regress.py`: 0 dropped).

**Dolphin check still wanted.** Our GX lights characters from the camera, and the decomp suggests the console does too. A check in Dolphin would confirm that the Original look is the console's.

**M6, blob shadows (done 2026-11-01).** A setting for Rewritten on either renderer: setup screen "Shadows: Off (original) / Blob", or `FRONTLINE_SHADOWS=blob`. Each soldier, living or dead, gets a soft shadow on the ground under him. This is the game's own design, which the GameCube version leaves out.
- **What the game already does.** `CCharacterShadow` keeps a slab under each character, about 1 × 1 × 3 units.
  - Its alpha fades with distance to nothing at 30 units, and is at most 0.25.
  - `CCompartment::DrawShadows` queues each shadow with each visible compartment node its slab reaches, into the shadow bin (`CCptShadowBin`, render type 5).
  - On the GameCube, `g_config.noCharacterShadows` is set and the bin's `Render` and `Link` are empty.
- **Turning them on:** `NativeBlobShadowLevelStart` (end of `LoadLevelSettings`) clears `noCharacterShadows` when shadows are on.
- **Drawing them** (`game/render/BlobShadows.cpp`, with plain GX calls; since E2.5 the scene renderer draws them: [renderer-plan.md](renderer-plan.md)):
  - `Render` queues the (shadow, node) pairs (`NativeBlobShadowRender`).
  - `Link` draws each node's chunks again over themselves (`NativeBlobShadowLink`). The blend multiplies what's there by 1 − strength, and the depth test is less-or-equal with no depth write.
- **The strength at a pixel** is the product of four things:
  - **The blob.** The level's shadow texture is projected straight down through the slab. A texture matrix built from the slab's box takes world positions (the compartments' positions are in world space) to 0..1 across it.
  - **A vertical falloff.** The blob's middle column is read at the height within the slab, so a sea floor seen through water, or a ledge well above, gets nothing.
  - **The shadow's fade.**
  - **The alpha test.** The shadow lands only where the chunk's own texture passes the opaque bin's test (`a > 0xA0`), so a fence darkens only where it's solid.
- **Which chunks:**
  - Blended materials (water, glass) are skipped: darkening them would darken what's seen through them too. Natively, `InitMaterials` records each compartment material's bin in its `m_type` (2 opaque, 4 alpha).
  - **On Modern,** the redraw is in the world bin's scope (`NativeMeshBin`), so the chunks come from the same native meshes at the same depths. A GX redraw over native world geometry could fail the depth test where the two differ by a bit.
- **The blob texture.** D-Day's is 32 × 32 CMPR, and its strength is in its color: white in the middle, about 74 at the rim. Its alpha only marks the disk, with a hard edge.
  - Around the disk the color isn't black. A CMPR block's transparent texels keep the average of its two colors on the console, and in our decoder.
  - So the strength is the red (through a swap table) times the alpha. Read clamped past the slab, the edge is then empty.
  - Taking the red alone, everything along the slab's axes picked up the edge's 73–86/255. That was a faint stripe from every soldier to the horizon (up to 27,000 pixels a frame in the boat ride).
  - The blob is sampled nearest, with no mipmaps: Rewritten's made mipmaps and anisotropic filtering blur the disk into its edge.
  - If a level's blob is paletted, it gets TLUT 1 (`GXInitTexObjTlut`), since the chunks' palettes go to TLUT 0.
- **The shadow list overflow.** `CCharacterShadow::Draw` appends to the scene's list of 20 without a check. With Rewritten's kept bodies, more than 20 soldiers can be in range. Natively the list holds 96 (`NATIVE_MAX_SHADOWS`), and `Draw` stops there.
- **GX additions:** `GXSetTevKAlphaSel`, `GXInitTexObjWrapMode`, `GXInitTexObjTlut`, and `NativeGxSaveState`/`NativeGxRestoreState`. The last two put GX's state back after the bin, so the decals that follow see what they did before.

**Checks:**
- **Modern matches GX with shadows on:** per-vertex lighting, D-Day landing and walking. 10,800 frame copies compared, none differed, so the native redraw's shadows are GX's exactly.
- **What the shadows add** (the comparator with GX drawing the shadow bin and the native path skipping it, during the boat ride): about 115 pixels a frame, all at the soldiers' feet in the boat ahead. Before the alpha mask it was 15,000–27,000.
- **Many soldiers:** 330 s of D-Day (the landing, then walking the beach among bodies) drew at most 14 shadows in a frame, under the original 20.
  - To exercise the bound, a run with the limit cut to 4 kept the list at 4 for the whole run and ended normally.
- **Look:** soft and faint by design, at most 25% darker, fading out by 30 units. In the boat ride the shadows lie under the soldiers ahead (about 115 pixels at 640 × 448).
  - Shadows land only on level geometry, not on boats or props: those aren't compartments.
  - An earlier test with the blob forced to full black put a black disk under a crawling soldier.
  - The scripted beach walks never brought a soldier close, so a judgment up close is still for playing in the app.
- **Classic unchanged:** it shares 1,433 of the pre-level frame hashes with the baseline (the baselines share 1,431).
- **GameCube build:** unchanged (`regress.py`: 0 dropped).

**Cost.** D-Day walking, 1080p, 4x MSAA, 2x draw distance, Modern, 40 s of play each:

| | CPU a frame | world lists | props | characters | weapon | GPU |
|---|---|---|---|---|---|---|
| Shadows off | 4.97 ms | 1.67 | 0.41 | 0.50 | 0.08 | 4.10 |
| Blob shadows | 5.53 ms | 2.03 | 0.42 | 0.57 | 0.09 | 3.96 |

- **CPU:** about 0.5 ms more. The redraws are timed with the world's lists (+0.36), about 50 more native draws a frame. Each changes texture matrices or textures, so it pays the full price of taking the GX state; M7's caching of that applies here too.
- **GPU:** no measurable change: the redraws cover small areas.
- 60 fps in both.

**M7, performance (done 2026-11-01).** The game thread was sampled during D-Day play (`sample <pid> 15` on a headless run). The native path's time went to:
- **The vertex format's key, about 20%.** The world bin switches between 8- and 16-bit indices from chunk to chunk, and each switch hashed 2.5 KB of attribute formats again, a byte at a time.
- **Taking the TEV state, about 25%** (`FillFragUniforms`). Most of it is checking texture contents, which is done once a frame copy for each texture, about 250 a frame.
- **The rest:** the Metal draw (10%), building the vertex uniforms, and comparing every uniform block with what was bound.

**Changes:**
- **The format key** hashes the descriptors a word at a time. It hashes the attribute formats again only when they differ from the ones it hashed. The list guard is hashed 8 bytes at a time.
- **Texture contents** are hashed in four lanes at once, so the multiplies overlap. The hash only tells a change, so every mode draws the same pictures. GX's own draws gain too.
- **State counters** (`gx_state.h`): `g_pixelGeneration` and `g_vertexGeneration`.
  - The pixel side is the TEV, textures and palettes, blend, depth, culling and fog. The vertex side is matrices, projection, viewport and scissor, channels, lights and texture coordinate generation.
  - The GX setters advance them only when a value changes; the bins set much of the state again for each chunk, mostly to what it was.
  - Display lists' XF loads, each frame copy (texture contents are checked again) and `NativeGxRestoreState` advance them too.
- **Reusing taken state.** A native draw keeps what it took from the GX state, and takes a side again only when its counter moved or the draw needs it otherwise:
  - `TakePixel`: TEV uniforms, textures and samplers, depth, culling and the pipeline.
  - `TakeVertex`: uniforms, matrices and lights. It's also taken again for other matrix rows, mesh flags, bin, per-pixel lighting or scene lights.
  - Bindings skip comparing what's already bound from the same take.
- **`EfbForeign`** marks GX's bindings stale instead of clearing its 1 KB record after every native draw. GX clears it at its next draw.
- **`FRONTLINE_NATIVE_REUSE=off|alternate`** turns the reuse off, or off and on by turns every 5 s, to measure it on one picture.

**Not done:**
- **A pipeline binary archive.** After warm-up, native draws fell back to GX for a compiling pipeline twice, once, at the level's start. Metal's own cache keeps compiled pipelines between launches. A first launch on a cold cache wasn't measured.
- **Batching draws.** The Metal draw is now the largest single cost, about 30% of the native path.

**Checks:**
- **Comparator** (per-vertex lighting, blob shadows, D-Day landing and walking): after each step 11,400, 12,000 and 12,000 frame copies, none differed. GX always reads the live state, so a change the counters missed would show.
- **`FRONTLINE_GX_VERIFY` with Modern** (the native path as played, with the deferred binding reset): nothing over 1/255 in 15,600 copies.
- **Classic unchanged:** it shares 1,437, 1,436 and (final build) 1,434 of the pre-level frame hashes with the baseline (the baselines share 1,431).
- **GameCube build:** M7 changes only `platform/`.

**Cost:**
- **Reuse, on one paused scene** (1080p, 4x MSAA, 2x draw distance; 1,994 native draws either way): the world's lists take 1.96 ms with it and 2.92 without, and CPU a frame is 4.20 ms against 5.12.
- **Walking, against M6** (1080p, 4x MSAA, 2x draw distance, shadows off; scenes differ between runs): the four bins' lists went from 2.66 ms for 2,076 native draws (1.28 µs each) to 1.86 ms for 1,795 (1.04 µs). Over 15 s of sampling, the native path took 473 samples against 772.

**The plan's check: everything on.** 4x MSAA, 2x draw distance, blob shadows and corrected lighting (GX has no corrected lighting); D-Day walking, 40 s of play each:

| | fps | CPU a frame | the four bins' lists | GPU | native draws | fallbacks, meshes made |
|---|---|---|---|---|---|---|
| Modern, 1080p | 59.9 | 4.81 ms | 2.08 | 3.63 | 1,879 | 0, 0 |
| Modern, 4K at 21:9 | 59.9 | 4.80 ms | 2.13 | 6.80 | 2,418 | 0, 0 |
| GX, 4K at 21:9 | 58.8 | 8.45 ms | 7.27 | 6.22 | — | — |

- **60 fps held** with Modern in both, with no fallbacks and no meshes made after warm-up.
- **At 4K and 21:9,** the bins' lists take 2.1 ms natively against 7.3 with GX. GX also had 4 seconds with frames of 35–37 ms.
- **The GPU** costs 0.6 ms more with Modern at 4K: per-pixel and corrected lighting.
- **Worst frames:** the per-second worst frame is about 21 ms in every run, even at the menus with 0.5 ms of CPU. That's the headless runner's timing, not load.

### Fast smoke (Rewritten; built 2026-11-13, not yet playtested)

(Since E2.4 the GPU works the particles out, and what they cover is reckoned from a sample: [renderer-plan.md](renderer-plan.md).)

**The problem.** Heavy smoke and spray lagged the game, worst on the Apple TV (and in Dolphin too). The game keeps no particles: each frame every system draws every live emission as its own `GXBegin` of camera-facing quads, blended and depth tested but not written to depth (`CParticleSystem::RenderSystem`). The developers already halve the emission rate on D-Day.

**Measured** (headless, D-Day's landing cutscene, the M5; `FRONTLINE_PERF`'s new `[perf] particles` line):
- Particles blend 20–40 whole screens a frame in the worst seconds (the GPU counts the samples), from 250–850 draws of 4,000–14,000 quads.
- At 4K with 4x MSAA that took the GPU from about 5 ms to 13–28 ms, and the Mac itself fell to 36–50 fps. At 1080p it was 3 ms to 5.5–7.7.
- The CPU side is 1–3 ms a frame, nearly all the game's own per-particle work: merging 500 draws into 10 hardly changed it.

**The fix** (`gx_metal.mm`, "Rewritten's particles"; the game's hook is `NativeParticles` around `CParticleSystemManager::Link`):
- The scope's draws are collected and merged while the GX state stays the same, and their cover on screen is reckoned from the vertices (within a few percent of the GPU's count).
- Light effects are drawn into the EFB exactly as before.
- Heavy ones go to a particle buffer: one sample a pixel, at 1/2 of 1080p and 1440p and 1/3 of 4K each way (594 or 792 lines; none at 720p and below), with the farthest EFB depth under each pixel. It's then laid over the EFB.
- The buffer needs the EFB's pass stopped. In play the game stops it itself right after the particles (the depth clear before the weapon), so the buffer is used from 4 screens; elsewhere (cutscenes, or a bullet trail drawn in between) from 10. It stays in use down to 0.7 of that.
- Classic, the high frame rate and the verify modes draw particles as before.
- **Setting:** Smoke: Fast / Full resolution on both setup screens (`fastSmoke`, on unless set; `FRONTLINE_FAST_SMOKE=0|1`).

**Result** (4K, 4x MSAA, same cutscene): 60 fps throughout with the automatic choice, GPU 5.6–8.2 ms in the seconds that took 13–28.

**Known limits:**
- Spray's droplets are softer in the buffer; smoke looks the same. A quarter of 4K blurred droplets plainly, hence a third.
- A particle's edge against something nearer is only as sharp as the buffer. No halos seen on helmets or the boat.
- With little smoke the buffer costs about 1.5 ms of GPU at 4K, which is why light effects stay in the EFB.
- Not measured on the Apple TV. The whole frame's CPU was 10–13 ms in this cutscene with the GX renderer on the M5, which may limit the TV apart from smoke.
- The landing cutscene's camera differs between runs, so compare pictures within one run.

**Tools:** `FRONTLINE_PARTICLES=off|alternate|direct|full|buffer|compare` (`compare` alternates buffer and EFB each second), `FRONTLINE_PARTICLE_DIVISOR=<n>`, `FRONTLINE_PARTICLE_REPEAT=<n>` (draws everything n times as a stress test).

### Iron sights (Rewritten; done 2026-12-13)

GP4: aiming raises the gun to the eye and looks down its sights instead of zooming on the crosshair. The final design, with the user's choices, is in [iron-sights-plan.md](iron-sights-plan.md).

**S5 done (2026-12-13): GP4 is finished.** After trying S4 the user had the Bazooka go back to the original's instant overlay; the rest looked good. Its entry now has the original mode, keeping the measured points (the editor panel can switch it to try the raise again). [iron-sights-plan.md](iron-sights-plan.md) now describes the final design. Every gun, as shipped:

| Gun | Aims | Relief (m) | Raise (s) | Checked on |
|---|---|---|---|---|
| Colt .45 | iron sights (slide notch and blade) | 0.30 | 0.15 | 1_1, 6_2 (D-Day version) |
| Walther P38 | iron sights, 0.08 m near clip | 0.20 | 0.15 | 2_3, 5_1 |
| Silenced Pistol | iron sights | 0.23 | 0.15 | 2_3, 3_1, 4_1 |
| M1 Garand | iron sights (solid rear disk) | 0.26 | 0.22 | 1_1, 6_2 |
| Thompson | iron sights | 0.18 | 0.20 | 2_1, 6_2 |
| MP-40 | iron sights | 0.18 | 0.20 | 1_2, 1_3, 3_1, 4_1 |
| StG 44 | iron sights | 0.20 | 0.22 | 2_3 |
| Shotgun | iron sights (barrel top) | 0.26 | 0.22 | 2_3 |
| B.A.R. | iron sights | 0.20 | 0.28 | 3_3, 5_1 |
| Springfield '03 | rises, then the scope overlay | 0.20 | 0.25 | 1_3 |
| Gewehr 43 | rises, then the scope overlay | 0.20 | 0.25 | 3_1, 5_1 |
| Bazooka | the original's instant overlay | — | — | 5_1 |
| Panzerschreck | can't aim (as the original) | — | — | — |

- **Checked after the Bazooka change:** on 5_1 the reticle shows at once and the sight code doesn't act. The game image change is native-only, so the GameCube build is untouched (`regress.py` last read 0 dropped after S4's hooks).

**S4 done (2026-12-13): the Springfield, the Gewehr 43 and the Bazooka rise to the eye, then show their original overlay.** (S5 put the Bazooka back to the original's.)
- **How it works:** the table marks them raise-then-overlay. A new hook, `NativeSightOverlay`, holds back the original's overlay and its hiding of the gun (both keyed on `m_zoomed`, in `CPlayerObject::Draw` and `CPlayerWeaponObject::Draw`) until the gun is fully up. The hooks sit wholly inside `#ifdef`; `regress.py` reports 0 dropped.
- **The view:** it stays at the normal view while the gun rises. Once the gun is up it cuts to the overlay's view: the scope's own zoom (`m_scopeFov`, which the original's D-pad/wheel zoom then steers) or the Bazooka's (field 25, 35°, so no zoom).
- **On release,** the overlay and the view drop at once and the gun lowers.
- **The crosshair:** none while rising. Behind the overlay it is as in the original (the Bazooka's shows over its sight).
- **Ammo:** a reload lowers the gun. On an empty gun with no spare ammo the overlay still shows, as in the original.
- **The scope cheat** (every gun a scope) keeps the original's behaviour.
- **Points:**
  - Each scope's tube axis, at the eyepiece and at the objective. The G43's scope is mounted 1.8 cm right of the bore.
  - The Bazooka's tube is on joint `Weapon_02`, slanted in that joint's space. As held, its flared end is behind, over the shoulder, and its grip is down (−z).
  - The Bazooka model has no sight to look through, so the eye goes 10 cm left of the tube's axis and a little above it. The tube then runs ahead along the right of the view.
  - Reliefs are 0.20 m for the rifles and 0.25 m for the Bazooka.
- **Checked headless** (1_3, 3_1, 5_1; 1080p, 16:9):
  - All three rise, centred to within about 2 px, then cut to the overlay. Both scopes look centred down their tubes just before the cut.
  - Firing the Springfield kicks the sights about 11 px for a moment behind the overlay; the gun stays up.
  - With `FRONTLINE_IRON_SIGHTS=0` the original overlay shows at once, and the sight code doesn't act.
- **Noticed on 5_1:** the B.A.R.'s right hand fills the bottom of the view while raised. The sights stay clear.

**Third look (2026-12-13), after the user's second try:** the Colt's front sight showed up and to the left of its rear notch, and the P38's hand looked hollow.
- **Colt:** the screenshot matches the Colt before the second pass's slide points (its rear blade about 12 px above the centre). With the current points, the slide's notch sits on the centre at 1080p.
  - Its idle motion moves the sights at most about 1.3 px (`FRONTLINE_SIGHT_CHECK=4` logs every 4 frames). Turning the view doesn't move them.
  - The slide holds one pose while raised (the joint log, now taken a second after the raise).
  - So the user's build most likely caught the code partway through the second pass.
- **P38:** the hollow hand was the near clip. At any distance where a clip takes the sleeve, it also cuts the hand or the cuff (0.30–0.34 m with 0.18–0.22 clips all show the cut cuff).
  - Held close it shows neither: 0.20 m from its rear notch, the same place as S2's 0.24 m from the old point.
  - A light 0.08 m clip stays well in front of the hand.

**Second pass (2026-12-12), after the user's first try in widescreen:** the M1's sights were slightly off (its aperture about 15 px from the centre at 1080p), and the P38 showed its sleeve.
- **Why the sights were off.** The S0 points were only the tops of the gun's body: the highest rear part, on the body's average centre line. That's the M1's rear sight ears, not its aperture between them (3 mm high and 3 mm aside, about 14 px at the user's aimed view). The MP-40 and StG 44 front points were their hoods' tops, 10–13 mm above the posts inside. The Thompson was 1.5 mm high and 2.5 mm aside.
- **Exact points now,** measured on each gun's outline as the eye sees it (`viewmodel.py` outlines and zoomed `sight --fov 3`):
  - **M1:** the rear sight is a solid disk whose "hole" is texture; its centre is the rear point. The front is the gap between two wings (no blade).
  - **MP-40:** the rear notch's middle at its shoulders; the front post inside the hood.
  - **StG 44:** the post inside the hood, sighted over the wide rear plate.
  - **Thompson:** the rear block's middle; the front blade's tip.
  - **B.A.R.:** the post between the rear ears (no aperture modelled), at the ears' average height.
  - **Shotgun:** the receiver's top; the barrel's top (no bead).
  - Where there's no notch, the rear point is 0.5 mm above the rear sight's top, so the front tip shows over it.
- **The pistols' sights are on their slides** (joint `Bolt_02`), posed apart from the frame. `FRONTLINE_SIGHT_JOINTS=1` logs each joint's pose relative to the sight joint as the game holds the gun (the three pistols share one slide pose). `viewmodel.py --attach Bolt_02=<16 numbers>` merges the slide into the frame for measuring.
  - **Colt:** rear notch at 0.0911 along, front blade on the slide.
  - **P38:** rear notch at the slide's back (0.0756); its front post is on the barrel.
  - **Silenced Pistol:** rear notch on the slide (0.067). Its "rear blade" at 0.284–0.314 is really the front sight, before the suppressor.
  - The points are given in the frame's joint, so the slide's recoil doesn't move the aim. Reliefs were shortened by the shift so the pistols sit where they did: Colt 0.30, Silenced Pistol 0.23, P38 0.28.
- **Checked in the game** at 1080p 16:9 with `FRONTLINE_SIGHT_LAG=0`, centre crops of every gun: each front sight sits in its rear notch or aperture on the centre.
- **The P38's sleeve:** the user's build was most likely from before S2, whose 0.24 m relief already hid it.
  - It can't be reproduced on 4_2, 4_3 or 5_1–5_4. On 2_3 at the old 0.35 m it shows as in the user's shot.
  - Now also a near clip while raised (`nearClip`, per gun; `NativeSightWeaponNear` in `Draw`; `FRONTLINE_SIGHT_NEAR=<m>` overrides). The P38 clips everything nearer than 0.20 m: the sleeve goes, the hand stays. At 0.24 m relief, a 0.12 m clip already cut into the hand, hence the P38 at 0.28 m with 0.20.
- **The editor panel** has a "Near clip raised" field. `FRONTLINE_GIVE_GUNS` and the joint log are development switches.

**S3 done (2026-12-12): every iron-sight gun checked on a stage that has it, stage versions included.**
- **Stage versions** (`colt_weaponDday`, `m1_WeaponDday`, `th_WeaponDday` on 6_1/6_2; `silpis_weaponDsgs`, `mp40_weaponDsgs` on 4_1): `viewmodel.py` finds the same gun bodies and the same sight points (the D-Day M1 has 27 vertices fewer, the sights unchanged). They differ in the arms' sleeves. In the game they raise cleanly on 6_2 and 4_1.
- **Final reliefs:** Colt 0.35, P38 0.24, Silenced Pistol 0.45, M1 0.26, Thompson 0.18, MP-40 0.18, StG 44 0.20, Shotgun 0.26, B.A.R. 0.20. The Shotgun was compared at 0.22, 0.26 and 0.30 (0.22: the receiver too big; 0.30: the right forearm across the bottom).
- **Leaning while raised** works. The sights drift about 4–6 px for a moment as a lean starts or ends, then settle (the follow lag).
- **Worst idle offsets** in the final runs: 0.3–3.3 px at 1080p (breathing and damped idle animation).
- **No fallbacks needed:** every iron-sight gun aims down its sights.
- **Survey tooling:**
  - `FRONTLINE_GIVE_GUNS` now also arms an empty-handed player (4_1 starts with nothing).
  - `FRONTLINE_SIGHT_CHECK` lines carry the input script's clock, and log when a gun is fully raised.
  - Frame dump numbers drift from that clock under load (a late dump still takes the next number), so pick frames by eye.
- **Left for S4:** the Springfield, Gewehr 43 and Bazooka (raise, then overlay).

**S2 done (2026-12-12): feel.**
- **Animation damping** (per gun, `animDamp`; 0.5 pistols, 0.6 long guns): the shown correction sits that share of the way from the lagged one to the exact one. The fire kick and idle sway still show, damped. The Thompson's kick now moves the front sight about 5 px at most (8 before). The editor panel has it as "Animation held still".
- **Breathing:** the raised gun turns slightly about its rear sight (0.0015 rad pitch, 0.0010 yaw, a 3.6 s cycle), so the front sight drifts in the rear sight. Idle offsets stay within about 2 px at 1080p.
- **Lowering** is 1.25 times quicker than raising. The raise and the zoom keep the smoothstep easing.
- **The muzzle flash** (the sprite and the particles) shrinks to 0.55 of its size when fully raised (`NativeSightFlashScale`).
- **Reliefs:** M1 0.26 m, Silenced Pistol 0.45, Shotgun 0.30 (0.26 in S3), P38 0.24.
- **Lesson:** a longer relief isn't always better. The arms reach back past the eye, where the near plane hides them. Holding the gun farther out brings the sleeve or forearm into view: the P38 at 0.35–0.50, the Shotgun at 0.40. The P38 is clean at 0.22–0.24. `FRONTLINE_SIGHT_RELIEF=<m>` overrides every gun's relief, for trying values headless.
- **Checked:** `frontline_sighttest` (with a new pivot-turn test); `regress.py` 0 dropped; `FRONTLINE_HFR_VERIFY` with the M1 raised: 2,400 frames, 0 differing. With `FRONTLINE_SIGHT_LAG=0` the damping and breathing are off, so the alignment check still reads 0.00 px.
- **Not checked:** the Shotgun at 0.30 (0.32 looked acceptable in S0); leaning while raised; the feel in the app.

**S1 done (2026-12-12): iron sights act for real** whenever Rewritten's Iron sights setting is on (single player). The preview switch is gone.
- **The zoom** follows the raise, to the original zoom's magnification of the player's own view (`NativeAimView` in `CPlayerObject::BeginUpdate`). At FOV 70 that's the original angles (27°, 18° for the M1). At FOV 110 the Colt goes to 46.1° and the M1 to 33.5°; at 90, 36.0° and 24.9°. The mouse follows the zoom as before.
- **The crosshair** gives way to the sights while raised. The hip crosshair shows only with the gun all the way down, and only if the crosshair setting is on (`NativeSightCrosshair`).
- **The flash sprite** is projected with the gun's own view while raised, so it sits on the muzzle.
- **Alignment** uses this frame's pose (the bones are posed again before the sights are solved).
- **Checked headless** on 1_1 (the Colt and M1; the plan said 6_1, but 1_1 has the M1 and starts sooner) with `FRONTLINE_SIGHT_LAG=0`: 0.00 px off centre at 16:9 FOV 70, 4:3 FOV 110 and 21:9 FOV 90. With the default 90 ms lag, the Thompson's fire kick briefly moves the sights (up to about 28 px at the rear sight) before they settle.
- **Also checked:** with `FRONTLINE_IRON_SIGHTS=0` the original zoom is back (the gun at the hip, the crosshair shown, no `[sights]` lines). The GameCube build gives `regress.py` 0 dropped. Keeping its code the same took putting the crosshair condition wholly inside `#ifdef`; an expression outside it dropped `CPlayerObject::Draw`'s match.

**S0 (2026-12-12): groundwork done; every iron-sight gun surveyed headless; the user saw the pictures and started S1.**

**Built:**
- **The setting:** Iron sights, on by default in Rewritten, in the Mac Settings window and the iOS/tvOS setup screen. Live (`ironSights`, `FRONTLINE_IRON_SIGHTS=0|1`, `NativeIronSights()`).
- **The hooks:** `weapons/IronSights.h`, called from `player_weapon_object.cpp` in `BeginUpdate`, `UpdateWeaponTransforms` and `Draw`. The code is in `game/weapons/IronSights.cpp`.
- **The math:** `game/weapons/SightMath.h`, checked by `tests/sighttest`.
- **The tool:** `tools/viewmodel.py` (list, views, sight, suggest).
- **The editor panel:** Viewmodel (hold raised, live tuning, markers, copy table line).

**Checked:**
- `regress.py`: 0 dropped. `frontline_sighttest`: all passed.
- Headless with `FRONTLINE_SIGHT_CHECK=1` at 720p 16:9: raised guns land within about 0.5–3 px of the centre (1080p pixels). What's left is the idle animation against the 90 ms follow lag.
- An empty gun (which the original treats as reloading) stays at the hip, as the original's zoom does. The survey found this bug, and it's fixed.

**Survey** (sight points from `viewmodel.py suggest`; guns the warped stages lack were given with `FRONTLINE_GIVE_GUNS=1`). Every gun's front sight landed within about 1.2–4.7 px of the centre at 1080p, at worst while the idle animation moved:

| Gun | Seen on | Verdict |
|---|---|---|
| Colt .45 | 1_1, 1_2, 2_1 | works: the front sight over the slide; the hand is blocky up close |
| M1 Garand | 1_1 | works as an open sight: the front post rests on the solid rear block; the receiver fills the bottom (try a longer relief) |
| Thompson | 2_1 | works well: the front blade between the rear sight's ears |
| MP-40 | 1_2 | works: the front post over the rear block |
| StG 44 | 2_3 | works: the front post on the rear leaf |
| B.A.R. | 3_3 | works: the front blade in the rear sight; a blocky hand below |
| Silenced Pistol | 2_3, 3_3 | works; large and close (try a longer relief) |
| Shotgun | 2_3, 3_3 | works at 0.26 m (S3): the bead at the centre; the sleeve at the lower-left edge |
| Walther P38 | 2_3 | works at 0.24 m (S2): farther out, its sleeve covered the view |
| Springfield, Gewehr 43, Bazooka | | S4 (original zoom until then; the Gewehr 43's overlay seen on 3_3) |

**Tools:** `FRONTLINE_SIGHT_NO_OVERLAY=1` (a raise-then-overlay gun stays up at the eye with no overlay, for checking where it's held), `FRONTLINE_SIGHT_NEAR=<m>` (every gun's near clip while raised), `FRONTLINE_SIGHT_JOINTS=1` (logs joint poses for `viewmodel.py --attach`), `FRONTLINE_SIGHT_LAG=<s>` (every gun's follow lag; 0 locks the sights on the axis, with no damping or breathing, for checking), `FRONTLINE_SIGHT_RELIEF=<m>` (every gun's eye relief), `FRONTLINE_SIGHT_CHECK=1` (logs `[sights]` offsets once a second while raised), `FRONTLINE_GIVE_GUNS=1` (development: once a stage, every gun the stage defines becomes the player's, with full ammo; a stage has no slots for other stages' guns), `FRONTLINE_IRON_SIGHTS=0|1`, `tools/viewmodel.py`.

### Regenerating health (Rewritten; GP12, done 2026-12-13)

The final design, with the user's decisions, is [regen-health-plan.md](regen-health-plan.md): health refills completely after a delay without damage, there are no health pickups, the meter stays and a red vignette is added, and the delay and rate are set per difficulty. Below is each milestone's history.

**H0, groundwork (2026-12-13):**
- **The setting:** `g_regenHealth` (on by default), `FRONTLINE_REGEN_HEALTH=0|1`, `NativeRegenHealth()` (0 in Classic). It goes through `FrontlineSetRegenHealth` and the `regenHealth` key, sent live. Toggles: the Mac Settings window has a new Health section, and the iOS/tvOS setup screen's Game section has one too.
- **`player/RegenHealth.h`, `game/player/RegenHealth.cpp`:** `NativeHealthLevelStart` (called in `Gameloop_Init` beside the corpses' hook) latches `g_nativeNoHealthPickups` for the stage (Rewritten, single player, setting on) and keeps the difficulty. `FRONTLINE_REGEN_TRACE=1` logs `[regen]` lines.
- **Checked:**
  - `regress.py`: 0 dropped.
  - Headless warps to 1_1 latched as expected: Rewritten Hard removed the pickups; Classic and Rewritten with `FRONTLINE_REGEN_HEALTH=0` kept them.
  - The iOS/tvOS setup screen isn't built by `build/ninja`, so its toggle hasn't been compiled yet.

**Survey** (`tools/health_survey.py`, from every stage's `.bpd`):
- **Placed packs:** 320 across the 19 single-player stages, 4 to 30 each (1_1 has the most). There are four classes, not three: `Health10`, `Health25`, `Health50` and `Health10Bread : Health10` (2_3, 3_2, 4_1, 5_1). On touch (event 0x71) each adds its amount with `SetObjInfo(2)`, sends its parent 0x73 and destroys itself.
- **Who makes them:** each pack is a powerup record. Its own script is `StartPowerup` (or `StartPowerUpOnInit`, `StartPowerUpSeperatePU`, `StartPowerUpBroken`, all derived from it), and its child script (word 0x4C) is the Health class.
  - `StartPowerup` makes the pack in state 2 with `CreateChild(-1)` and keeps it in global 0.
  - Event 0x2E (the pack went away untaken) sends it back to state 1, to make the pack again later. Event 0x73 (taken) sends it to state 3, which does nothing.
  - Messages 0x2B and 0x47 send the pack event 0x71 (`SendEvent`, which ignores a null target).
- **The creation path:** `BIFunc_CreateChild` → `CreateObject` (type 4) → `CreateDestructable`. `CreateChild`'s default branch reads the result's script word, so `CreateObject` can't simply return NULL.
- **Removing them (H2):** at the top of `BIFunc_CreateChild`, when the trigger is a powerup whose child script is a Health class: create nothing, return 0, and send the parent (`g_pBSObject`) event 0x73. The parent then settles in state 3, as if the pack had been taken. Ammo and weapon powerups use the same parents with other child scripts, so they're unaffected.
- **Drops:** 175 records drop health: 168 soldiers (dump ID at word 0x90) on 16 stages, and 7 crates on 3_1 (mechanics, word 0x74). Only the four known IDs are used (`0x598E4105` and `0x72441AA1` for 10, `0x10EFEBA2` for 25, `0xF7BADDB9` for 50). A skip at the top of `CreateDumpObject` covers them all: the script's drop, Rewritten's early drop in `drops.cpp`, and crates. Every caller already copes with NULL.
- **Multiplayer** (folder 7) uses its own `MPStartHealth`/`MPHealthPickup` and is left alone.

**H1, the regen (2026-12-13):**
- **`NativeHealthUpdate`** runs at the top of `CPlayerObject::BeginUpdate`. Any drop in the health word since the last frame counts as a hit and restarts the delay. Once the delay has passed, health climbs back to the maximum at the rate, with fractions carried from frame to frame. There's no regen while dead (`m_dead`, or health below 1), while paused, in multiplayer, or with the setting off. A new player object (a stage start) resets everything.
- **Delay and rate:** Easy 3.5 s at 50/s, Medium 5 s at 35/s, Hard 6.5 s at 25/s (`kRegen` in `health.cpp`, for H4's tuning). `FRONTLINE_REGEN_DELAY` and `FRONTLINE_REGEN_RATE` override them on every difficulty.
- **`NativeStartHealth`** in `CreatePlayer`: with regen on, every stage starts at full health. Before, Medium and Hard carried over the health the previous stage ended with.
- **The HUD needs nothing:** every change re-shows the meter for 4.5 s, and the low-health pulse ends by itself once health is back to 25 (`DrawCompass`).
- **Test switch:** `FRONTLINE_REGEN_HURT=<s>:<amount>,...` takes health off at set times after the player appears, never below 1. The regen sees these the same way it sees the script's hits.
- **Checked:**
  - `regress.py`: 0 dropped.
  - Headless 1_1 with scripted hits (60 at 20 s, 20 at 23 s, 95 at 45 s): on Hard the refill began 6.5 s after the last hit and took 3.19 s from 20 and 3.79 s from 5. On Easy it began after 3.5 s and took 1.58 s and 1.89 s. Those are the table's rates.
  - Classic and `FRONTLINE_REGEN_HEALTH=0` took the same hit and stayed at 40.
  - Real fire, 6_1 on Hard walking up the beach: eight 6-damage rifle hits in 6 s, each one caught. Health went 100 → 52, then refilled to 100 6.5 s after the last hit.
- **Not checked:** the full-health stage start (it needs a finished previous stage on Medium or Hard). Dying under fire with regen on was seen in H2's 5_4 runs.

**H2, no health pickups (2026-12-13):**
- **Placed packs:** `NativeSkipHealthChild` runs at the top of `BIFunc_CreateChild`. For a powerup (type 4) whose child script is `Health10`, `Health25`, `Health50` or `Health10Bread`, on a stage latched without pickups, it makes nothing and returns 0. It also sends the parent event 0x73, so `StartPowerup` and its variants go to their idle state 3, as after a pickup.
- **Drops:** `NativeSkipDumpObject` runs at the top of `CreateDumpObject` and refuses the four health pack IDs. Weapon and ammo drops are made as before.
- **Test switch:** `FRONTLINE_REGEN_DROP=<s>` drops a 10-health pack 1 m ahead of the player through `CreateDumpObject`, as an enemy would. The trace now also logs health going up for reasons other than regen (a pickup, or a restart).
- **Checked:**
  - `regress.py`: 0 dropped.
  - **1_1 on Hard, walking:** in Rewritten the test drop was refused and both placed packs the walk reached were skipped. In Classic the drop was made and healed 50 → 60 on contact, and the same 2 packs were made. In both modes, all 17 ammo and weapon powerups and 2 other drops were made.
  - **5_4 on Hard,** whose 19 packs are all `StartPowerUpOnInit` and made at stage start: Rewritten skipped 19, and Classic made 19.
  - The player stood still and was killed twice, and each in-place restart remade the stage's objects. Both modes went through 57 (3 × 19), so a parent asks once per (re)start and then stays idle. The 24 weapon powerups were made in both.
  - **Deaths with regen on:** health reached 0 at about 34 s and 55 s, no refill started while dead, and each restart set it back to 100. Under steady fire (a hit every 0.1–3 s) the refill never began.
  - No crashes.
- **Not checked:** a real enemy or crate drop being refused (it goes through the same `CreateDumpObject` as the test drop).

**H3, the damage vignette (2026-12-13):**
- **`NativeDamageVignette`** is called from `UserInterface::Draw`'s single-player branch, which only runs while the HUD shows (not during letterboxed cutscenes, or with the weapon hidden). It's on with the setting, as the regen is.
- **The picture:** a 128×128 texture made in memory (dark red 110/4/4; alpha a smoothstep from 0.62 to 1.38 of the radius, so the middle stays clear and the corners are solid). It's stretched over the whole screen, widescreen margins included, as one quad.
  - It's a `CSprite` at render priority 0x6D: over the world, the gun and the scope overlays (0xA), under the pause menu (0x6E) and the HUD (0x6F).
  - `CSprite::DrawPolyNoTex` can't be used: its bin's `Link` is empty, so it draws nothing.
  - The texture builder from `hint_icons.cpp` is now shared as `NativeMakeShapeFile` (`game/render/MakeShapeFile.h`).
- **Strength** (vertex alpha): 0.8 × smoothstep(0.2, 1.0, the share of health missing). That's about 0.12 at 60 health, 0.64 at 25 and 0.79 at 5. Each hit adds a flash, 0.35 × f², with f falling from 1 to 0 over 0.4 s. Below 25 health it pulses ±12% at 1 Hz, with the meter. The flash and pulse stop while paused.
- **Checked:**
  - `regress.py`: 0 dropped.
  - Frame dumps at 720p, 16:9 and 4:3, on 1_1 with health held at 100, 60, 25 and 5 (`FRONTLINE_REGEN_DELAY=1000` plus `FRONTLINE_REGEN_HURT`). The vignette scales with the missing health, reaches the 16:9 margins, and leaves the middle clear. The compass and ammo draw over it, and the gun under it.
  - The first tuning (bright red 150, falloff from 0.45, 0.85 peak) covered a third of the screen at 25 health and was toned down to the values above.
  - With `FRONTLINE_REGEN_HEALTH=0`, 5 health shows no vignette.
- **For H4 (the user's playtest):** strength, color and falloff are the constants in `MakeVignette` and `NativeDamageVignette`.

**H4, the user's playtest (2026-12-13):** it plays as expected. The delays, rates and vignette were kept as first set.

**H5 (2026-12-13):** [regen-health-plan.md](regen-health-plan.md) was rewritten as the final design, and ROADMAP's GP12 line is marked Done. The iOS/tvOS setup screen's toggle compiled in the tvOS simulator build on 2026-12-13 (with GP13's G1).

**Hiding the compass (2026-12-13, the user's request):**
- A Rewritten setting, "Compass and health meter" (on by default; `FRONTLINE_COMPASS=0|1`). Off hides the compass with the health meter and hit markers around it, leaving the vignette as the health display. Classic always shows them.
- Design: [regen-health-plan.md](regen-health-plan.md), "Hiding the compass".
- **Checked:**
  - `regress.py`: 0 dropped.
  - Headless 1_1 at 720p after a 60-damage test hit, with `FRONTLINE_COMPASS=0`: Rewritten 16:9 showed no compass, meter or markers, only the vignette and the ammo count. Classic 4:3 still showed the compass and meter.
  - The new iOS/tvOS toggle hasn't been compiled yet (no Xcode build this time).

**Hit markers with the compass hidden (2026-12-13, the user's request):**
- Red arcs around the crosshair point where each hit came from, kept as world points so they turn with the view. They replace the compass's four-way markers when the compass is hidden. Design: [regen-health-plan.md](regen-health-plan.md), "Hit markers".
- **Checked:**
  - `regress.py`: 0 dropped.
  - Headless 1_1 at 720p 16:9 with `FRONTLINE_COMPASS=0`, using `FRONTLINE_HIT_TEST`: four arcs at the top, right, bottom and left, an even ring around the crosshair, faded out together. Hits 5° apart (45° and 50°) shared one arc.
  - 6_1 on Hard, walking up the beach: three real bullet hits were caught, all about 20° right of the view. They were taken back along the bullets' paths, since the beach guns' bullets have no shooter.
  - No crashes.
  - The settings' description text was updated. The iOS/tvOS strings haven't been compiled.
- **Not checked:** blasts, melee blows and the script's sides firing for real (they're the same `Add` path as the test hits).

### Enemy grenades (Rewritten; GP13, done 2026-12-13)

The final design, with the user's decisions, is [enemy-grenades-plan.md](enemy-grenades-plan.md): every enemy carries grenades and throws them World at War style (several at once, scaled by difficulty), hand grenades blast 1.5 times wider (the player's too), and a stick grenade marker points at live grenades nearby. Below is each milestone's history.

**G1, every enemy armed (2026-12-13):**
- **The setting:** `g_enemyGrenades` (on by default), `FRONTLINE_ENEMY_GRENADES=0|1`, `NativeEnemyGrenades()` (0 in Classic). It goes through `FrontlineSetEnemyGrenades` and the `enemyGrenades` key, sent live. Toggles: a new Enemies section in the Mac Settings window, and one in the iOS/tvOS setup screen's Game section.
- **`weapons/EnemyGrenades.h`, `game/weapons/EnemyGrenades.cpp`:** `NativeGrenadesLevelStart` (in `Gameloop_Init`, beside the health hook) latches arming for the stage (Rewritten, single player, setting on). `NativeArmEnemyGrenade`, in `CreateGerman` after the placed weapons, gives an enemy (team 2) with no grenade the stick grenade in its first empty slot of 2, 1, 4–8. Slot 0 stays its gun, slot 3 stays free for caught grenades. `FRONTLINE_GRENADE_TRACE=1` logs `[grenades]` lines.
- **The stage's grenade** is looked up at the first soldier, since `CWeaponFactory::Init` runs after the level-start hooks: the stick grenade, else the egg grenade, else none.
- **The weapon pool** is 150 + 4 × `NATIVE_MAX_ACTORS` natively (790), so one more weapon per enemy fits. The hook still checks for an empty pool, since `TakeWeapon` doesn't.
- **`tools/grenade_survey.py`:** per stage, enemies with a grenade already and the slot Rewritten arms. Over the 19 single-player stages, 221 of 1,381 enemies had one, and Rewritten arms the other 1,160 (all in slot 2 except one on 4_2, in slot 4).
- **Checked:**
  - `regress.py`: 0 dropped, 0 missing. Built: Mac debug and release, and the tvOS simulator (its setup screen's toggles, GP12's included, compiled for the first time).
  - Headless, release, Hard. On 1_1 for 280 s, walking forward: 5 enemies were created and all 5 armed (none had a grenade), and they threw 4 grenades. With `FRONTLINE_ENEMY_GRENADES=0` on the same route: none armed, none thrown. No crash.
  - 2_3 for 240 s: the stick grenade was found, and 4 enemies armed in slot 2 (768 of 790 weapons still free). 2_3 opens in disguise, so there was no fight. 3_1 and 2_1 didn't reach a fight in 200 s either (3_1 opens with an intro).
  - `FRONTLINE_ENEMY_GRENADES=0` and Classic arm nobody.
  - All 4 throws on 1_1 came from one soldier, about 25–45 s apart: the cooldown and the script's re-arm hold them back. That's G2's work.

**G2, the spam (2026-12-13):** the design as built is in [enemy-grenades-plan.md](enemy-grenades-plan.md#g2-the-spam-built-2026-12-13).
- **The gate:** `NativeAITestGrenadeShot` now allows up to the difficulty's cap of enemy grenades out at once (1/2/3/4), counting soldiers winding up a throw (they hold a place for up to 2.5 s), with a cooldown between enemy throws (6/4/2.5/1.5 s) and targets as close as 8 (originally 10). `NativeGrenadeSpam` gives these while the setting is on; off, the AI keeps one at a time and its profile's cooldown.
- **The scripts:** `NativeGrenadeScriptRandom` (in `BIFunc_GetRandomInteger`, enemies only) pulls the throw roll (`t1:0x020C`) toward throwing (x1.5/x2/x2.5/always) and shortens the re-arm wait (`t1:0x03E4`, x0.75/0.6/0.45/0.35). Its sites match in all 27 level folders (`bsdis.py --check-sites game/weapons/EnemyGrenades.cpp`).
- **Tuning:** `kSpam` in `enemy_grenades.cpp`, or `FRONTLINE_GRENADE_TUNE=cap=,cooldown=,throw=,rearm=,range=`.
- **Checked:**
  - `regress.py`: 0 dropped, 0 missing. Built: Mac debug and release, tvOS simulator.
  - 1_1, Hard, 280 s, the same route both times. With the setting on: 6 throws from 3 enemies, one of them 4 times in 28 s (re-arm waits of about 8 s: 1062 → 478 frames). With it off: none.
  - The cap, on 1_1 with `cooldown=0.2,throw=0,rearm=0.1`. With `cap=3`, throws left with 1, 2 and 3 out, and 37 were held at 3 of 3; with `cap=1`, never more than 1. No crash.
  - Headless walking didn't reach a fight on 3_2 or 4_1 in 280 s (7 enemies each, all armed), so several soldiers throwing in a real big fight is still to be seen in play.

**G3, bigger blasts (2026-12-13):**
- **The blast:** `Detonate` (`thrownbullet.cpp`) asks `NativeGrenadeRadius` for the radius. Hand grenades (thrown types 3 and 4, the egg and stick grenades) get 1.5 times their `weapbul_*.dat` radius, whoever threw them, the player included. Damage still falls from full at the centre to half at the edge (`CExplosion::Visit`), and the push reaches 80% of the radius. Other thrown bullets are unchanged.
- **The soldiers keep up:** the AI's warning radius (`kWarnRadius`, 6) and the run-away distance the scripts ask for near a grenade (5, `AISetRunAwayMovepoint`) are scaled by `NativeGrenadeRadiusScale()`.
- **Live:** with the setting off, the original radius and distances. `FRONTLINE_GRENADE_TUNE=radius=<x>` changes the scale.
- **Checked:**
  - `regress.py`: 0 dropped, 0 missing. Built: Mac debug and release, tvOS simulator.
  - 1_1, Hard, 280 s: 4 enemy stick grenades went off at radius 4.00 → 6.00. The 8-unit minimum throw range from G2 stays outside that, so it's kept. A warning reached a soldier 9.0 from the landing spot (beyond the old 6), and warned soldiers ran 8.6–8.7 away (at least 7.5 now, was 5).
  - Not seen headless: the egg grenade's radius, and the player's own grenades (the same code path).

**G4, the danger indicator (2026-12-13):** `game/ui/GrenadeIndicator.cpp`.
- **What shows:** a marker for each live hand grenade (thrown types 3 and 4, anyone's) within its scaled blast radius plus 1 of the player. The glyph is a stick grenade, at the user's request: can-shaped head with a ring near its top, metal collar, wooden handle, end cap, lying diagonally, light colors with a dark outline. It sits on a ring around the crosshair (radius 74 of the 2D's 448) in the grenade's direction from the view, clockwise from straight ahead, with a chevron arrow 37 further out. It fades in over 0.15 s, pulses from about 1.3 to 4 times a second, and turns from white to red as the fuse runs down.
- **How:** `NativeTrackGrenade` (in `CThrownBullet::CheckEnemies`, independent of the AI) notes live grenades; `NativeGrenadeIndicator` (in `UserInterface::Draw`, after the damage vignette) draws the ones updated since its last call, so gone grenades drop out. The glyph (64 px) and arrow (32 px) are textures made in memory from distance fields, drawn with `DrawPoly` at priority 0x6E (over the vignette, under the HUD), square on screen (2D units are 0.933 as wide as tall), centred in widescreen. The direction uses the camera's forward and right vectors.
- **Test switches:** `FRONTLINE_GRENADE_INDICATOR_TEST=1` (four still markers: ahead, right, behind, left at fuse 100/70/40/10%); `FRONTLINE_GRENADE_DROP=<s>[:<degrees>]` (a live stick grenade 6.5 from the player); `FRONTLINE_GRENADE_TRACE=1` logs tracking, each marker's first showing, and how close each grenade came.
- **Checked:**
  - `regress.py`: 0 dropped, 0 missing. Built: Mac debug and release, tvOS simulator.
  - Frame dumps at 1080p, 4:3 and 16:9: the four test markers sit on a round ring around the crosshair, with arrows pointing out.
  - A real grenade: `FRONTLINE_GRENADE_DROP=22:45` on 1_1 was tracked, marked at 6.6 away, 45° clockwise, at fuse 100%, then went off (radius 6). The frames show it at the upper right, turning red.
  - Enemy grenades on 1_1 never landed near the headless player: they aim where they last saw the player, and the walking player left that spot.
- **Found while testing:** some enemy throws were duds that dropped at the thrower's feet with no velocity, with both stick and egg grenades (2 of 3, 1 of 6 and 1 of 1 in three runs). Fixed the same day; see the next entry.

**Dud throws fixed (2026-12-13):**
- **The cause:** the grenades were made with power 0. A thrown bullet's strength is power / 512 (`CThrownBullet::Init`), and power is the value the script hands to `AIFireAtCurrentTarget`. SoldierA_Roamer has 60 such calls: 47 fire guns with 0 (guns ignore it), 4 throw with the saved throw speed (script data word 46, from `SetupGrenadeShot`), and 7 throw back caught grenades with 128. When a gun's fire call came while the grenade was out for a throw, the grenade left with power 0 and lay live at the soldier's feet. It isn't cover, as first guessed: aim and the saved speed were both fine. Arming everyone and throwing often made it common; the original grenadiers have the same path.
- **The fix:** `NativeAISkipDudThrow` (in `CAISoldierDoodad::FireAtCurrentTarget`, Rewritten's AI) skips a fire call that would throw a hand grenade (weapon bullet type 3 or 4) with a power under 16. The throw's own call still comes, and throw-backs are untouched. `FRONTLINE_AI_TRACE=1` logs each skip.
- **Checked:** the stress route on 1_1 (`cooldown=0.5,throw=0,rearm=0.2`, 180 s), armed with stick grenades and then egg (`FRONTLINE_GRENADE_KIND=egg`, a test switch). Every grenade made had power 128–210 and none had 0; 5 gun calls were skipped. Skipped soldiers threw properly later, or used the grenade for a throw-back. `regress.py`: 0 dropped. Built: Mac debug and release, tvOS simulator.

**G5–G6 (2026-12-13):** the user approved the build as it stands and asked for the final docs; the starting values are kept. [enemy-grenades-plan.md](enemy-grenades-plan.md) was rewritten as the final design, and ROADMAP's GP13 line is marked Done. Not yet seen in play: several soldiers throwing together in a big fight, a marker for an enemy grenade near the player, and the player's own and the egg grenade's wider blasts.

### Squad AI (Rewritten; GP9, done 2026-12-14)

The final design, with the user's decisions, is [squad-ai-plan.md](squad-ai-plan.md): a native squad brain over the soldier scripts (orders the scripts carry out with their own cover, noise, charge, grenade and voice states), scaled on every difficulty, with voice barks from the existing lines. Below is the history of milestones Q0–Q5, with what was measured; Q6 is at the end.

**Q0, groundwork (2026-12-13):**
- **The setting:** `g_squadAI` (on by default), `FRONTLINE_SQUAD_AI=0|1`, `NativeSquadAI()` (0 in Classic; the AI keeps it out of multiplayer). It goes through `FrontlineSetSquadAI` and the `squadAI` key, sent live. Toggles: the Mac Settings window's Enemies section, and the iOS/tvOS setup screen's Game section. In the AI, `nai::SquadOn()` is the enhanced AI plus the setting. Nothing acts on it yet.
- **New parts:** `game/ai/enhanced/NavGraph.cpp` (the world model) and `squad.cpp` (the squads; empty for now). `NavUpdate` builds the level's graph at the first director update: path nodes, links, pockets (union-find over links both ways) and cover points with their nearest node. `CAIFilterGlobal::CheckVisionLineToWorld` (native only) is the vision test against the static world, without mechanics.
- **`tools/nav_survey.py`:** per stage, path nodes, links, pockets, cover points (and those more than 5 from any node), node pairs within 60, enemies and allies. `--json` for tools; a stage name lists its pockets.

| Stage | Nodes | Pockets (biggest) | Cover | Pairs within 60 |
|---|---|---|---|---|
| 1_1 | 1,364 | 9 (395) | 109 | 233k |
| 1_3 | 5,380 | 8 (2,608) | 251 | 3.28M |
| 2_3 | 3,473 | 15 (900) | 78 | 1.81M |
| 3_2 | 1,387 | 18 (200) | 221 | 318k |
| 4_1 | 1,490 | 1 | 161 | 475k |
| 4_3 | 7,953 | 5 (6,686) | 115 | 3.50M |
| 5_1 | 2,264 | 24 (491) | 101 | 881k |
| 6_1 | 0 | 0 | 3 | 0 |
| 6_2 | 475 | 13 (72) | 36 | 91k |

- **The editor's Squad panel** (developer builds; `NativeSquadFillEditor` fills `NativeEditorFrame::squad`): the graph's totals, the probe's findings, and a table of enemy soldiers (squad, job, sees the player, attack token, free to move, distance). Over the picture: path nodes within 80 of the camera colored by pocket (grey when a dynamic obstacle disables them), their links, cover points (green, orange when taken) with their way out, and each soldier's job ring (thick with a token, a red dot when it sees the player). Until Q2 the jobs shown are the director's roles (hold, flank).

**What the scripts obey** (`bsdis.py` on SoldierA_Roamer, thread 0), for Q2–Q4's orders:
- **Cover lost** (event 0x3E) is handled in states 37 (to Alert, 16), 55 AttackFromCoverPoint and 58 AdvanceToCoverPoint (both to 38, then Attack, 39), and 65. Each leaves its cover (function `0x2C9`) and goes on to pick another through functions `0x6CC`/`0x7E4` (`AIChooseCoverPoint` x14 and x6), where `NativeAIChooseCover` scores the candidates. So "move to this cover" = cover lost + a score that prefers the ordered spot.
- **A heard noise** (event 0x34) is handled only in the unengaged states 12, 14, 15, 16 (Alert), 30 and 37. It moves idle and searching soldiers, not ones already attacking: search orders work, mid-fight moves go through cover.
- **Charge:** event 0x7A in Attack (39) and 45 enters ChargeTarget (59) when instance word 8 ("may charge") is set and global 25 is clear (as the Fist Fighters mod uses).
- **Run away:** state 54 calls `AISetRunAwayMovepoint`, already Rewritten's breadth-first search (cover.cpp), so fall-back spots can be chosen there.
- **Gun fire** comes from the Anim thread on the animation's fire marker (event 0x7D), gated by the script's own flags, not by sight. In practice they don't fire at a hidden player: on 1_1 Hard (290 s, walking into the fight) the probe counted 94 enemy shots at the player while seen and 1 while hidden. **Suppression needs a native lever (Q3):** for example, telling a suppressor's script the target is in sight while its aim goes to the player's cover edge.
- **Few candidates per cover pick:** the same run's trace shows the scripts' cover requests usually offering 1–5 candidates. That's why Q1's position search looks at every node and cover point in range for an ordered move.

**Sight tests off the game thread: not safe as they are.** `FRONTLINE_SQUAD_PROBE=1` times the static-world test on the game thread and counts enemy shots at the player while seen and hidden; a first version also repeated the tests on worker threads while the game ran.
- **Cost:** 4.4–5.6 µs a test on 1_1 and 3.6 µs on 4_3 (release, M5). A full node-to-node cache at two heights would take 2 s on one thread for 1_1 and 25 s for 4_3.
- **Mechanics** (doors, props) changed 0 of 500 results on 1_1 and 3 of 500 on 4_3, so the cache can be static-world only, with mechanics tested live where they matter.
- **Threads:** 8 workers disagreed with the game thread on 29,782 of 160,000 tests on 1_1. The cause is in `CCDBObject::TestCollision(const CLine3&)` (`cdbobject.cpp`): the line traversal marks each triangle group it visits by negating its count in the level's shared collision data, and flips them back after (`RestoreTriGroups`). Two tests at once corrupt each other's marks, and could corrupt the game's own collision. That worker part is removed: it had shown this, and could have damaged the run.
- **For Q1:** a native copy of the line traversal (`TestCDBBranchNodeCollision<CLine3>`) that keeps its visited groups in a per-thread set instead of the shared counts, checked against the game's test on the game thread. Then the cache can be built on worker threads at load and saved to disk; time-slicing on the game thread remains the fallback.
- **Checked:** `regress.py`: 0 dropped, 0 missing. Built: Mac debug and release, tvOS simulator (project regenerated for the new files). Headless release, Hard: 1_1 for 290 s with the probe (no crash; the graph and probe lines above), and 4_3's graph and timing.
- **Pitfall:** `std::thread` in the game image aborts at thread exit (its thread record is allocated with the image's `operator new` and freed by the C++ runtime with the system's). Use pthreads.

**Q1, the world model (2026-12-13):**
- **The AI's own world** (`sightcache.cpp`). The game streams compartments in and out as the player moves, so its live collision holds only some of a stage's 5–10. At the first director update the AI reads every compartment's `.cdb` (`GetCompartmentCDBNameFromIndex`, `FILESYS_*sync`) into the game's memory (`DWI_allocalign`, so a reboot reclaims it) and sets each up with `CCDBObject::Init`. No game code touches these copies.
- **A line test for any thread:** `CCDBObject::LineBlocked` (native only, `cdbobject.cpp`) is the collision tree's line walk without the visited marks (a group in several leaves may be tested twice, which can't change a yes/no answer). With `vision`, see-through triangles let the line pass, as in the AI's vision test. `nai::SightBlocked` runs it over the copies, skipping compartments whose bounds the line misses.
- **The sight cache:** for every path node, the nodes within 60 and whether the line between them is clear at standing (1.5) and crouching (1.0) eye height. Rows are sorted, with both directions stored. It's built on worker pthreads (the CPUs less one, `FRONTLINE_NAV_THREADS`) while the game thread waits at safe points (`NativeSpinWait`). It's saved as `nav_<mission>_<stage>_<key>.bin` in `NativeCacheFolder()`: `~/Library/Caches/FrontlineRewritten` on the Mac, the app's Caches on iOS/tvOS, or `FRONTLINE_NAV_CACHE=<folder>` (`=0` turns the disk cache off). The key hashes the compartments' bytes and the node positions.
- **The threat map** (`threat.cpp`, every 0.2 s):
  - **seen:** the player's nearest node (heights count triple, for floors) and its row at standing height. Up to 24 nodes within 10 of him get a live test instead, with doors and props.
  - **watched:** seen, and within about 40° of where he looks.
  - **soon:** the rows of up to 32 nodes within 8 of him along the graph.
- **Priced routes:** while the Squad AI setting is on, each step of an enemy soldier's A* costs `length × exposure × e`. The `exposure` weight is a new profile column: 1 / 2 / 3 / 3 for easy / medium / hard / unfair, tunable as `FRONTLINE_AI_TUNE=exposure=…`. `e` is the mean of the step's two nodes: 1 watched, 0.75 seen, 0.35 soon, 0 otherwise.
  - **Hooks:** `NativeAIStepCost` in `CSearchNode::Setup`, plus `NativeAIPathBegin` and `NativeAIPathEnd` around `ComputeAStarPath`. Begin raises the search's cost limit by the same factor.
  - **Search sizes:** natively, the search node pool is 32,768 (4,096) and the search heap has its own 32,768 slots instead of the scratchpad's 4,096. The original pool had no check for running out.
- **The editor's Squad panel** shows the sight cache's size and time, and the threat map: a red ring when seen, a filled red dot when watched, an orange ring when seen soon.
- **Measured** (M5, release, headless, Hard):

| Stage | Nodes | Pairs | Compartments | Built | Read back | Cache file |
|---|---|---|---|---|---|---|
| 1_1 | 1,364 | 233k | 7 | 0.18 s | 0.10 s | 0.47 MB |
| 4_3 | 7,953 | 3.50M | 10 | 1.78 s | 0.9 s | 7.0 MB |

  - **The test against the game's:** on the compartments loaded at the time, `LineBlocked` agreed with the game's `TestCollision` on all 16,000 tests on 1_1 and on 4_3. Over all compartments, no line the game's live world blocks was clear in the AI's world.
  - **Speed:** 1.3–1.5 µs a test (the game's live test took 3.5–5.6 µs).
  - **Routes**, 1_1 for 260 s walking into the fight: `FRONTLINE_AI_TRACE=1` compares each priced search with a plain shortest route between the same two nodes on the same threat map. Over 40 searches, the priced routes were 613 long with 169 in the player's sight. The shortest routes were 565 long with 275 in sight: 8.5% further for 39% less time in view. Most short moves come out the same; the detours show where the open stretch is.
  - Enemy shots on that run: every one at a seen player, none at a hidden one (Q0's finding stands).
- **Checked:** `regress.py`: 0 dropped, 0 missing. Built: Mac debug and release, tvOS simulator (project regenerated). Headless runs on 1_1 and 4_3: no crash; the second visit to each stage read its cache.
- **Not done here:** unit tests in `tests/aitest`. The parts are game-bound (the collision tree, the graph), so the probe checks them against the game itself on real data instead. Memory: on 4_3 the cache takes about 21 MB of the game's arena (row indices and bits) plus the compartment copies; fine on the Mac's 200 MB arena, not yet tried on a device.
- **Pitfall:** the game thread mustn't run long without safe points: the interrupt queue (256) overflows in about a second. Loading and laying out the cache call `NativeSpinWait` as they go.

**Q2, squads (2026-12-13):** `game/ai/enhanced/Squad.cpp`, while the Squad AI setting is on. With it off, the director's old flanking roles come back, and the squads let their soldiers go (`SquadOff`).
- **Fireteams:** every `squadThink` (1 / 0.6 / 0.35 / 0.2 s for easy / medium / hard / unfair), enemy soldiers are grouped within one pocket of the path graph.
  - **Joining:** a loner joins the nearest team with room whose middle is within 15, or starts one; a team of one merges into a neighbour within 25. Teams hold up to `teamSize` (2 / 3 / 4 / 4).
  - **Leaving:** past 25 from the team's middle, or in another pocket. On stages with no path nodes (6_1) every soldier counts as one pocket.
  - **Leader:** a Roamer where the team has one.
- **Squads:** teams within 40 of each other in one pocket, up to `teamsPerSquad` (2 / 2 / 3 / 3); a team leaves past 55.
- **Bookkeeping:** membership lives in each soldier's `nai::State` (`team`, `squadId`, `job`), because the state table moves entries when soldiers are removed. Deaths count as squad losses, including a soldier removed before the squad saw him die (`NativeAIRemoved`).
- **What a squad knows:** where the player was last seen by any member and when, who sees him now, members alive and the most it has had, and losses.
  - **Sharing:** members fighting the player who can't see him get the squad's latest sighting in `m_lastSeenPosition`, which their aim and their scripts' searches use. Members not yet fighting are called out wherever they stand in the squad; the director's radius callouts still run too.
- **States**, decided every think:
  - **unaware / alerted:** never seen; alerted once a member fights.
  - **engage:** a sighting within `searchAfter` (12 / 10 / 8 / 6 s).
  - **assault:** the player is reloading or hurt (`PlayerPressed`) within 25 of the squad's middle, with two members at least. Not on Easy (`assault` 0). Kept for 6 s.
  - **fall back:** in a fight already under way, after heavy losses (two at least, and as many lost as are left). Each new loss sends it back again; kept for 10 s.
  - **search:** no sighting for `searchAfter`; back to alerted after 60 s.
  - Q2 only decides these states. Assault, fall back and search act in Q4.
- **Jobs:** in engage, a squad with `flankMin` members (4 on Easy, else 3) sends up to `squadFlankers` (1 / 1 / 2 / 3, never all) of its Roamers furthest off to the side round the player. The rest hold. Flankers keep the job 12 s before it's chosen again. Jobs map onto the cover scoring's roles, and cover.cpp now takes the flank angle from the soldier's own squad (`SquadCenterOf`).
- **The editor's Squad panel:**
  - **Tables:** a squads table (state, teams, alive / most, how many see the player, last sighting), and each soldier's squad.team.
  - **Overlay:** each squad's state over its middle, and a cross where it last saw the player.
- **Tunes:** `FRONTLINE_AI_TUNE` takes `squadthink`, `teamsize`, `teamspersquad`, `squadflankers`, `flankmin`, `assault` and `searchafter`. The trace (`FRONTLINE_AI_TRACE=1`) logs team and squad changes, state changes with alive / most / lost, flank picks, squad callouts and losses.
- **Checked:**
  - Headless, release, 1_1 Hard for 260 s: one squad of one fireteam formed at the opening fight. Its members fought the Allied soldiers first; two died and replacements merged in.
  - That run found a fault: the first sighting sent the squad straight from unaware to fall back, counting losses from the fight with the allies. Fixed by the rule above. On Unfair it then went unaware → engage (first sighting) → search (6 s unseen) → alerted (60 s) → engage, with flank picks in engage.
  - `FRONTLINE_SQUAD_AI=0`: no squad lines. No crash in any run.
  - `regress.py`: 0 dropped, 0 missing. Built: Mac debug and release, tvOS simulator.
- **Not seen yet:** more than one squad at once, and the squad-wide callouts reaching a soldier who wasn't already fighting (on 1_1 one soldier was called out every 8 s and never took the player as target). Headless walks reach only 1_1's opening fight; a playtest on bigger stages will show more.

**Q3, fire and maneuver (2026-12-14):** `squad.cpp` (jobs, orders, bounds, suppression), `tactics.cpp` (where to go), with the Squad AI setting on.
- **Orders:** a move is a cover point.
  - **How it's given:** the soldier is told its cover is lost (event 0x3E), its script picks cover again, and `NativeAIChooseCover` hands it the ordered one (`OrderedCover`, when it's free and still covers from the threat).
  - **No charging:** while ordered, the script's charge roll (`t0:0x30B`) is forced to "don't charge" (`SquadChargeVerdict` in `script_bias.cpp`).
  - **Ending:** the soldier arrives (overwatch), or gives up after 8 s plus the walk at 2.5 a second and avoids that cover for 20 s. Moves are called off when the squad leaves engage.
- **Where to go** (`tactics.cpp`):
  - **Routes:** a Dijkstra search from the soldier's node prices every reachable node (walking distance, plus exposure as the priced A* sees it).
  - **Scoring**, every cover point in reach from the squad's last sighting of the player:
    - +8 if he can see it when crouched; +3 if it can't fire at him standing (+6 for a flanker);
    - the route's exposure, and its length a little;
    - crowding by squadmates' spots and orders;
    - a bound gains ground by the profile's `advance`, and stays out of 12;
    - a flank goes at least 60° round the player from the squad's middle, on the flanker's side, 10–30 from him.
  - **Left out:** taken, claimed or the wrong team's; outside 8–45; not covering from his last spot (`ProvidesCover`).
- **Jobs in engage:**
  - **overwatch:** at cover and seeing or suppressing him;
  - **bound:** a Roamer settled at cover for `boundHold` (8 / 6 / 4 / 3 s) goes to cover that scores at least 2 better, a little sooner while the player reloads or isn't looking that way. Up to `maxBounders` (1 / 1 / 2 / 3) at once, only while a squadmate sees or suppresses him (Easy doesn't wait: `boundNeedsCover` 0), never while a flanker is moving, never the last one watching;
  - **flank:** the Roamers furthest off to the side (as many as `squadFlankers`) are sent to flank cover on their own side; a flanker rests 15 s before it's picked again;
  - **hold:** everyone else.
- **Suppression:** when no member sees the player within 5 s of the last sighting, up to `suppressors` (0 / 1 / 2 / 3) members fighting him, whose node sees his last spot at standing height, keep firing there.
  - **Seeing:** `NativeAISuppressing` in `CheckLineOfSightModeObject` tells their scripts they see him, without copying his real position; aim.cpp keeps them "seeing" the same way.
  - **Aim:** it goes to the last spot, wandering 0.9 across and 0.5–1.5 up every 0.3–0.6 s.
  - **Kept apart:** they take no attack tokens, don't count as seeing him for the squad or the director's callouts, and learn nothing of where he is.
- **Assault, fixed:** it's now an event (the player reloading or badly hurt, seen by a member), with 12 s between assaults. Before, a hurt player kept squads in assault, so engage tactics never ran.
- **Editor:**
  - **Overlay:** a line to each ordered spot, and a dotted red line from each suppressor to where it fires.
  - **Soldier table:** "suppr." in the Sees column.
- **Trace:** orders (`bound: to cover N, D away`), arrivals, give-ups, call-offs, ordered cover taken, suppression, each position search with why covers were left out, and each engaged squad's line ending in why no bound was sent.
- **Tunes:** `boundhold`, `maxbounders`, `boundneedscover`, `suppressors`.
- **Headless test stages:** 2_2 and 5_1 reach a fight at about 60 s from `FRONTLINE_WARP` (1_1's opening fight doesn't always come). Unfair was a poor profile for checking cover tactics: until 2026-12-24 it biased the scripts to charge 73–100% of the time.
- **Checked**, 2_2 for 220 s walking into the fight, release:
  - **Hard:** flanks of 7–43 sent round the side, arriving in 4–11 s; one gave up. Bounds of 10 and 30. Suppression: 13 enemy shots at the hidden player's last spot (against 202 while seen and 22 while hidden).
  - **Medium:** 2 bounds, 3 flanks, 10 suppressing shots, ordered cover handed over 26 times.
  - **Why bounds held back** (2_2 Medium): mostly nobody settled at cover (248 thinks) and the squad not engaged (155). Soldiers there move between cover and the open a lot. This is the first thing to tune by playing.
  - No crash in any run. `regress.py`: 0 dropped, 0 missing. Built: Mac debug and release, tvOS simulator.

**Q4, assault, flush, fall back and search (2026-12-14):** `squad.cpp` acts on the squad states Q2 decides, with the scripts' own levers. Before sending an event, `BSEventFindDeclaredState` (the engine's own lookup) says whether the soldier's current state, or a parent, handles it, so each order uses a lever that state takes.
- **Assault:**
  - **When:** a member sees the player within 2 s of his starting to reload or becoming badly hurt (the moment `PlayerPressed` turns on), or within 5 s of a flush grenade. Not on Easy. It lasts 6 s, 12 s apart.
  - **Who:** the closest Roamers fighting him, up to `chargers` (0 / 1 / 2 / 3), always leaving one member; only soldiers whose state takes the charge or cover-lost event.
  - **How:** their charge roll always charges (`SquadChargeVerdict` +1), they take no cover (`SquadCharging` in `NativeAIChooseCover`), their "may charge" word (8) is set and their attack distance (word 21) cut to 6, both put back after. Each second they're sent the charge event (0x7A) where their state takes it (Attack, 39, and children such as 41), else cover lost (0x3E, the cover states, which then go through Attack's roll).
  - **Gave up:** when the script's charge finds no way to him, it sets its "gave up" global (25) for 15 s (scaled by difficulty); that soldier stops rushing.
- **Flush:**
  - **When:** the player hidden for `flushAfter` (10 / 6 / 4 / 2.5 s) while the squad still engages; one every 12 s.
  - **Who:** the nearest Roamer 10–30 from his last spot that is ready to throw (Anim thread global 30) and has a grenade (word 32), preferring one whose Anim state handles event 0xAA (the throw check, at once: states 227, 339, 448, 513 and their children).
  - **How:** it's told to throw (Anim global 31, which the throw check `t1:0x3C7` takes instead of its roll) and sent 0xAA; otherwise its next attack loop runs the check. The throw still goes through `SetupGrenadeShot` and GP13's gate (cap, cooldown, range, a clear arc). Not thrown within 4 s, the flag is cleared. The suppressors keep watching his last spot.
- **Fall back:**
  - **Who:** half the squad's Roamers at a time (at least one), the furthest forward first, once per fall back.
  - **Where** (`tactics.cpp`, job fall back, reach 40): cover at least 5 further from the player than the soldier is now, the further (up to 20 more) the better. A cover that doesn't face his last spot will do, at +4, if he can't see a crouching soldier there (2_2's rear covers mostly face the other way).
  - **Cover:** the rest keep firing, and suppression runs in fall back too. No member charges while the squad falls back. Fall-back moves may finish after the squad returns to engage.
- **Search:**
  - **Where** (`SearchSpots`): a search over the graph from his last spot, as far as he could have walked (6 + 1.5 a second since the sighting, 10 to 40). It keeps the nodes no member can see from where it stands (standing height) and away from spots already searched, then spreads them out: each the furthest from his last spot and from those already picked, until they're closer than 6.
  - **Who:** one spot per Roamer, up to `searchSpots` (1 / 2 / 8 / 8); each spot goes to the nearest searcher. One member keeps watching his last spot (a non-Roamer if there is one, else a Roamer who sees it).
  - **How:** a searcher fighting him gets the spot as where he was last seen. One in Alert or another unengaged state hears a noise there (0x34). One still attacking runs there the way the scripts hunt a hidden player, by a charge at where he was last seen (the assault's words and nudges, no cover). Its "gave up" flag is cleared, since the spot is a new place to run to.
  - **Done:** a spot within 6, not reached in 8 s plus a second per 2 away, or one its charge can't reach, is marked searched (16 remembered) and another given, at most every 2 s.
- **Profile columns:** `chargers`, `flushAfter`, `searchSpots`, tunable as `chargers`, `flushafter`, `searchspots`.
- **Editor:** jobs assault and search show in the soldier table; a searcher's line goes to its spot.
- **Trace:** each rush and its re-sends, "can't reach the player", flush orders and whether the grenade left, fall-back searches and orders, search plans (hidden spots found and picked), each searcher's spot, and why it was let go. Each engaged squad's line counts its rushing and searching members.
- **Checked**, 2_2 for 220 s, release, four rounds of Hard, Medium, Unfair and Hard with the player stepping back out of sight (`FRONTLINE_INPUT` with `SDOWN`), plus Easy and the setting off:
  - **Assault:** 16 rushers over 9 assaults in the last three rounds. Rushers reached ChargeTarget (59), but on 2_2 the script's charge often finds no way to the player: 7 stopped on its "gave up" flag.
  - **Flush:** 3 of 5 flush orders became grenades in Medium's best round, 1 of 2 in Hard's last. The others met the throw gate (cooldown, cap or no arc) or an animation state with no throw check in 4 s.
  - **Fall back:** before cover facing away was allowed, both fall backs on 2_2 found nowhere; after, 6 orders over three runs. The soldiers took the ordered cover, but none arrived within the 10 s. The scripts keep restarting the walk after each interruption (losing sight, throwing).
  - **Search:** squads fanned out to 2–3 separate spots from 10–51 hidden candidates and found the player again in 2–8 s.
  - **Easy:** fall back and search, no rushes or flushes inside the run. **Setting off:** no squad lines. No crash in any run.
  - Built: Mac debug and release, tvOS simulator. No shared-source change in Q4 (the decomp is untouched), so `regress.py` stands from Q3.
- **For the playtest:** whether rushes feel like a rush (they depend on the script's path to the player), whether fall-back walks complete in real fights, and the flush timing.
- **Pitfall** (zsh): `"$IN:q4a_hard"` applies zsh's `:q` modifier, the same trap as `$st:hard`. Run multi-job headless sets from a bash script.

**Q5, voice barks and the difficulty profiles (2026-12-14):**
- **Barks** (`squad.cpp`), from the soldier scripts' own lines: event 37 moves a soldier's voice thread (thread 2) to the state its data names, which plays one category of line through AEMS. Each state has its own gate, a thread-2 global a timer re-arms, so a soldier doesn't repeat a line:

| What | Voice state | Category | Gate (global) | Re-armed after |
|---|---|---|---|---|
| combat shout | 8 | 3 | 6 | 8–12 s |
| moving to cover | 11 | 4 | 9 | 3–4 s |
| grenade | 13 | 5 | 10 | 10 s |

  - **When:** a combat shout on first contact, on finding the player again after a search, and on an assault (the nearest member who sees him, or the nearest rusher), tried for 2 s. "Moving to cover" from a soldier sent on a bound, flank or fall back. "Grenade" from a flusher.
  - **Limits:** one per squad every `barkRest` (5 / 4 / 3 / 2.5 s), and only from a soldier whose voice thread takes event 37 and whose gate is open, so the squad's turn is never spent on a line that wouldn't play. The scripts' own shouts (starting an attack, taking cover, throwing) still play as before and close the same gates, so a squad bark doesn't double one.
- **Profiles:** checked against the plan's table: think rate, fireteam size, teams per squad, route exposure, bounding, flankers, assault and search fan-out all match. New column `barkRest` (`FRONTLINE_AI_TUNE=barkrest=…`). The full table is in squad-ai-plan.md.
- **Faster first visits in debug builds:** the sight cache's build (`sightcache.cpp`) and its line walk (`cdbobject.cpp`) are compiled with `-O2` in every configuration (`game/CMakeLists.txt`). 1_3, the slowest stage, built in 11.6 s in the debug build and now 4.3 s (2.7 s in release). The build happens once per stage per machine; later visits read the disk cache.
- **Checked**, 2_2 for 220 s, release: 19 barks over Hard, Medium and Hard with the player hiding: 13 moving to cover (flanks and bounds), 3 grenade (flushes), 1 contact and 1 assault shout. Contact shouts are few because the scripts' own attack shout has usually just closed the gate. Unfair had none: the headless player died every 25 s or so, before any order. Every single-player stage (19) loads and runs 45 s with a sight cache built from nothing (0.06–2.7 s, release). Built: Mac debug and release, tvOS simulator (project regenerated). No shared-source change.

**Q6, the user's check and docs (2026-12-14):** the user approved Q0–Q5 ("Checks out") without tuning changes. squad-ai-plan.md is now the final design as built, and ROADMAP's GP9 is marked ✅. Seen only headless so far: fall-back walks that rarely arrive and rushes that often find no way to the player on 2_2, and a first-visit cache build not yet tried on a device (the plan's "Possible follow-ups").

### Rewritten weapons (Rewritten; ROADMAP GPM1–6, done 2026-12-14)

The final design is [rewritten-weapons-plan.md](rewritten-weapons-plan.md). These are the milestones' notes as they happened: W0 switch and survey → W1 magazines and N+1 → W2 fire rates (then retuned at your request) → W3 renames → W4 shotgun → W5 partial reloads (you approved every cut from frame strips) → W7 docs. There was no W6 tuning pass: you approved the build as it stood.

**The switch (W0).**
- The "Rewritten weapons" switch is on by default in Rewritten. It lives in the Mac Settings window's Weapons section and the iOS/tvOS setup screen.
- **Plumbing:** `g_rewrittenWeapons` in `platform/src/settings.cpp`, `FRONTLINE_REWRITTEN_WEAPONS=0|1`, `NativeRewrittenWeapons()` (`frontline/hooks.h`), `FrontlineSetRewrittenWeapons` (bridge), and the `rewrittenWeapons` key.
- **What it covers:** the older gun changes too, by your choice. Off restores the original rates, the held-trigger semi-automatics and the Garand's empty-only reload.
  - The Garand's script patch (`script_patches.cpp`) follows the switch from the next stage loaded. The rest is live.
  - Full Auto Springfield and the scoped rifles' crosshair keep working whatever the switch says.
- `NativeRefireRate` now returns a float, so rates can be fractional (W2's MG42).
- **Checked:**
  - The headless survey ran with the switch off. Holding the trigger emptied the pistols and the Garand, the original behaviour; with it on, a hold fires once.
  - GameCube build unchanged (`regress.py`: 0 dropped).
  - Not yet: the toggle in the app, or the iOS/tvOS build.

**Weapon tables** (`tools/weapon_survey.py`, every stage and difficulty).
- Every type number and CRC Rewritten keys on is the same in all 81 tables.
- Clip size and refire rate are the same at every difficulty. Spread and damage change with difficulty: the player's shotgun pellet does 4, 3 and 2 on Easy, Medium and Hard. So W4 scales pellet damage rather than setting it.
- **Types:** Thompson 20 (player) and 18 (allies); MP40 21 and 19 (enemies); silenced pistol 8; shotgun 29 and 28 (enemies); MG42 26 (soldiers' nests) and 27 (the player's mounts).
- **The Browning:** type 43, the player's `MGGun1` mount. It is only on 1_1, which is also the only stage with `mg30_cal.msh`.
- **Names:** the silenced pistol's and the shotgun's are only in the message tables (`chars.bum`, `shell.viv`). No texture or level file names them on screen. (`--names` lists them.)

**Reloads** (headless trace of the player's gun animation opcodes, 1_1, 1_2, 2_1, 2_3, 3_3).
- Every gun has a single reload animation, state 8002. It plays identically whether the clip is empty or not. Positions are in ticks, 60 a second.
- The finish opcode `0xC900` ends the state with the event the script gave (0x1A, `PlayerFinishedReloading`, which refills). It comes about 9 ticks before the end. A cut for GPM5 must stop before it.
- **The magazine guns** have three reload sounds (`0xC806`: out, in, then the slide or bolt) before the finish:

  | Gun (type) | Sounds at | Finish | Length |
  |---|---|---|---|
  | Colt (6) | 28, 68, 104 | 156 | 165 |
  | P38 (7) | 16, 56, 96 | 144 | 154 |
  | Silenced pistol (8) | 24, 60, 104 | 156 | 165 |
  | Garand (14) | 24 | 88 | 97 |
  | Springfield (15) | 8, 36, 88, 124, 184, 208 (a round at a time) | 248 | 257 |
  | G43 (16) | 28, 72, 112 | 196 | 205 |
  | Thompson (20) | 32, 96, 172 | 228 | about 237 |
  | MP40 (21) | 40, 96, 172 | 227 | 237 |
  | StG 44 (24) | 28, 76, 127 | 208 | 217 |
  | BAR (25) | 44, 116, 176 | 232 | 241 |

- **The shotgun** (corrected in W1 and W5): it refills all at once at its 0x1A like the others. Its 8002 raises script event A7 (`0xC80A`, at 56) once, which marks the gun to be pumped (8017 instead of 8001) when it's next drawn. Its firing state 8004 fires at 0 (`0xC804`, event 0x7D), and the pump sound plays at 28; it finishes at 44.
- **Mechanism for GPM5:** `AnimChanProcess` advances each channel with `AnimSeqGrow`, which runs the user opcodes. `_ParseForFrame` already has a skip mode that sends them to the skip callback (nothing acts on them). A native skip inside `animseq.cpp` can jump a reload past its bolt segment silently, stopping before `0xC900`.

**The shotgun's hammer.**
- The mesh skins the hammer to its own joint, `Hammer_01` (168 vertices), so the skinning isn't the cause.
- `CPlayerWeaponObject::m_bones` keeps that joint still, even while firing, so the bob isn't visible there. It comes from the animation frames themselves. W4 found the cause: the idle (8005) keys it cocked and the walks (8003, 8006) down.

**Tank MGs.** `GunVehicle` thread 3 has `GetRandomInteger(1, 3)` at t3:0x0148 (state 7 entry) and t3:0x0160 (state 7 on 0xF1). These are the frames between shots, and they're the same on all five tank stages (1_1, 2_1, 3_2, 3_3, 4_2).

**W1: magazines and N+1 (done 2026-12-14).**
- **Clip sizes:** `NativeClipSize` (`weapons/RewrittenWeapons.h`, `game/weapons/RewrittenWeapons.cpp`, `kClips`) gives each type its size, whoever holds it:
  - the Thompson (20, and the allies' 18): 30;
  - the silenced pistol (8): 10;
  - the shotgun (29, and the enemies' 28): 5.
- **N+1:** `NativeClipLimit` adds one to the player's closed-bolt guns while they have rounds in them (`kChambered`).
  - The closed-bolt guns: Colt, P38, silenced pistol, Springfield, G43, StG 44 and shotgun.
  - The Thompson, MP40, BAR and Garand stay at N.
- **Where it's used:**
  - `CWeapon::DoneReloading` and `ReloadSingle` fill to the limit.
  - `Init` and the ONCE path's free reload fill to the plain size. The weapon pool reuses weapons, so `Init` could otherwise see a past owner's rounds.
  - `GetPlayerAmmo` 0x1000, which the reload button reads (it reloads with reserve and not full), is `clip >= limit`.
- **How a reload behaves:**
  - A partial reload gives N+1.
  - A gun at N+1 counts as full, so there's no reload loop.
  - A gun at exactly N (just reloaded from empty) can be topped off to N+1, as a real one can.
  - The HUD prints the clip as a number, so 31 or 6 shows with no HUD change.
- **The shotgun** reloads like the others: one animation, refilled at its 0x1A. Event A7 only toggles global 15, which picks the closing pump (8017) afterwards. That pump after a partial reload is W5's.
- `FRONTLINE_WEAPON_TRACE=1` logs the player's shots (clip, frames to the next) and reloads.
- **Checked headless** (2_1 and 2_3 Easy, `FRONTLINE_GIVE_GUNS=1`):
  - **With the switch on:**
    - New guns: Thompson 30, silenced pistol 10, shotgun 5, StG 44 30, P38 8.
    - After a shot and a reload: Colt 8, P38 9, silenced pistol 11, StG 44 31, Springfield 6 (topped off from 5), shotgun 6 (topped off from 5).
    - Thompson 25 → 30.
    - A second reload press at N+1, or at the Thompson's 30, was refused.
  - **With it off:** Thompson 20, Colt 7, and the full Springfield's reload refused, as in the original.
  - GameCube build unchanged (`regress.py`: 0 dropped).
  - **Not checked:** the G43 and BAR (not on those stages), and the enemies' and allies' 5- and 30-round guns in a fight.

**W2: fire rates (done 2026-12-14).**
- **A refire value isn't the gap between shots.** `CWeapon::Update` counts the wait down only on frames that don't fire, and the Player script's firing animation adds its own rhythm. The tables in this file and in `weapons.cpp` give the wait, not the gap.
  - Measured with `FRONTLINE_WEAPON_TRACE` and the new tuning knob `FRONTLINE_RATE=<type>:<value>` (any player gun).
  - Thompson 3: a shot every 4 frames, 900 rpm.
  - MP40 at 4, 5, 6 and 7: every 6, 6.9, 8.1 and 8.9 frames (600, 519, 446 and 403 rpm). The original's 5 already alternates 6- and 8-frame gaps.
- **MP40 (GPM1):** 6.5, 420 rpm measured: 100 rpm slower than the original (519 rpm, its 5), at your request (2026-12-14). Rewritten's earlier 4 was 600 rpm.
- **The player's mounted guns (GPM2):** `kRates` and `MG42MountRate`, through `NativeRefireRate`.
  - **No firing animation:** the Player script's mount states (20, 21) re-enter state 21 on each 0x15 and call `PlayerFireMyWeapon`. So a mount fires every wait + 1 frames, at 59.94 frames a second, as the Thompson measurement shows: the original 3 is about 900 rpm, and 4_2's trigger value 2 is about 1200.
  - **MG42 (27):** 200 rpm faster than the mount's own rate, at your request: wait = 3596 / (rpm + 200) − 1. That's 2.27 (about 1100 rpm) on most mounts and 1.57 (about 1400) on 4_2.
  - **Browning (43, 1_1):** 5, about 600 rpm.
  - **Not measured in play:** mounting a gun headless needs walking to it. `FRONTLINE_RATE=27:<v>` or `43:<v>` tunes them.
- **Enemy MG42 nests (GPM2):** `NativeMMGFired` (end of `CSoldierObject::FireMMG`) and `NativeAnimChannelSpeed` (in `AnimChanProcess`).
  - **Original rate:** a nest fires on its firing animation's 0x7D, in bursts with gaps of 1, 4 and 8 frames in turn. A 1-frame gap is a real second bullet: the event and the gun's update run in the same frame. Bursts are 13 frames or more apart.
  - Measured by counting bullets (FRONTLINE_WEAPON_TRACE "nest bullet" lines) inside bursts: 801–804 rpm on 5_3.
  - **The change:** 200 rpm faster, at your request. While a soldier is firing a nest (up to 1 s after its last shot), the animation state that was playing at that shot runs `kNestSpeed` 1.215 times faster, so the bursts keep their rhythm, just quicker. `FRONTLINE_NEST_RATE` tunes the speed.
  - **Measured on 5_3:** 1.2 gave 990 rpm, and 1.25 gave 1023–1039 (the gaps became 1, 3 and 6 frames). 1.215 sits between them, at about 1000 rpm.
  - **Rejected:** the first W2 version added fill shots between the script's. When a burst ended, its last fill trailed after it and stretched the burst, so a fill rate of 1.3–1.8 gave only 886–925 rpm.
- **Enemy tank MGs (GPM2):** `NativeWeaponScriptRandom` (in `BIFunc_GetRandomInteger`). `GunVehicle` t3:0x0148 and t3:0x0160 roll 1–3 frames between shots; Rewritten adds 2, so 3–5 (about 900 rpm). Burst lengths are unchanged.
  - `tools/bsdis.py --check-sites game/weapons/RewrittenWeapons.cpp` passes on all five tank stages: 1_1, 2_1, 3_2, 3_3 and 4_2 (the table uses its layout).
  - **Not seen firing:** tanks are made by triggers mid-stage, and none came up headless in 4 minutes on 3_2 or 3_3.
- GameCube build unchanged (`regress.py`: 0 dropped).

**W3: names (done 2026-12-14).** With the switch on, the silenced pistol is the **High Standard HDM** and the shotgun the **Winchester 1897**.
- **The rule:** `NativeWeaponRename` (`kRenames` in `game/weapons/RewrittenWeapons.cpp`) swaps the names in any text, except "Shotgun Shells", which names the ammo.
- **Message tables** (`chars.bum`, `shell.viv`):
  - `game/ui/Prompts.cpp` now gives each rewritten message up to four versions: original or renamed names, each in a controller and a keyboard version. The slot is sized for the longest.
  - `NativePromptsUpdate` shows the right one whenever the device or the switch changes, so it follows the switch live.
  - **The six messages:** "Shotgun Found", "Silenced Pistol Found", "Silenced Pistol" (415), "Shotgun" (435, 436) and "Silenced Pistol Bullets Found". "Shotgun Shells Found" stays.
- **The HUD's gun name**, shown as you switch guns, comes from each gun's `levelfile.lfc` entry (`CPlayerWeaponObject::m_name`), not the tables. `NativeWeaponName` renames it at draw time (`UserInterface`, single player).
- **Checked headless** (2_3 Easy, 720p, frame dumps while switching guns):
  - Switch on: "High Standard HDM" with 10 rounds and "Winchester 1897" with 5. The trace listed the six renamed messages in both tables.
  - Switch off: "Silenced Pistol" (7) and "Shotgun" (8).
  - GameCube build unchanged (`regress.py`: 0 dropped).
  - **Not seen on screen:** a "… Found" pickup line, which needs a real pickup, and the stats screens.

**W4: the shotgun (done 2026-12-14).**
- **The hammer bug:** the animations key `Hammer_01`'s x angle (1/65536 turn), read from `m_anim.m_frame.jointData` each frame:
  - Idle (8005): cocked, wobbling 5181–6478 (28–36°).
  - Walks forward and back (8003, 8006) and the draw (8000): 0, down.
  - Firing (8004): it falls from about 5100 to 0 at the shot and stays down through the pump.
  - So the hammer flipped about 30° each time the player started or stopped walking.
- **The fix:** `NativeWeaponPose`, in `CPlayerWeaponObject::BeginUpdate` right after the animation, before anything reads the pose. With the switch on:
  - The hammer holds at 6478 (cocked) while the gun holds a round.
  - During 8004, until the pump (28 ticks), it follows the animation's fall.
  - An empty gun's hammer stays down.
- **Range:**
  - The player's shotgun spreads up to 0.065 rad instead of 0.1309 (`NativeWeaponSpread` in `FireBullet`): about 0.65 m at 10 m instead of 1.3 m.
  - Its pellets (bullet type 17, only the player's shotgun fires it) do 1.5 times the table's damage (`NativeBulletDamage` in `CProjectileBullet::GetDamage`): 6, 4.5 and 3 on Easy, Medium and Hard (4, 3 and 2), so 72, 54 or 36 for all 12 pellets.
  - No falloff with distance, as in the original. The enemies' shotgun (28) only gets the 5-round tube.
  - The values are `kShotgunSpread` and `kPelletDamage`.
- **Checked headless:**
  - Pose trace on 2_3 Easy (stand, walk forward and back, fire): the hammer held at 6478 in 8000, 8003, 8005 and 8006. It fell 5129 → 0 at the shot and was cocked again 0.43 s later at the pump.
  - Frame dumps: at close range the pellet impacts land as a tight cluster, and a reload from empty gives 5.
  - The trace reads the pose the skinning draws, but I haven't looked at the hammer on screen.
  - **Damage not seen in play:** 28 shots walking into 3_3 Hard hit nobody. Checked statically: a pellet's `m_type` is the table's bullet type (17).
  - GameCube build unchanged (`regress.py`: 0 dropped).

**W5: partial reloads (done 2026-12-14; you approved every gun's cut from before/after frame strips).**
- **How it works:** with rounds still in the gun and the switch on, the reload (8002) passes its bolt or slide step quickly and silently.
  - `NativeAnimChannelSkip` sits in `AnimChanProcess`, where each channel advances.
  - It passes the segment with `AnimSeqSkip`, a native copy of `AnimSeqGrow` (`animseq.cpp`) that runs the program in the parser's skip mode, so that segment's events (the bolt sound) don't happen.
  - Each segment ends before the finish (0xC900, which refills).
  - The table is `kTacticalReloads` in `game/weapons/RewrittenWeapons.cpp`; the speed is `kSkipSpeed` 8 (0 makes it a hard cut).
- **Picking the segments:**
  - `FRONTLINE_RELOAD_SPEED=0.1` plays the player's reload ten times slower, so a dump each second lands about every 6 ticks. The trace logs the reload's tick.
  - A dump's game time is its display retrace count ÷ 59.94. The headless loop's second count runs several seconds behind the game clock.
  - **The pattern:** every magazine gun seats its new magazine, then dips while a hand works the bolt or slide (the third reload sound), then rises to ready.

  | Gun | Cut (ticks) | Finish | Reload | Partial |
  |---|---|---|---|---|
  | Colt | 99–152 | 156 | 2.75 s | about 2.0 s |
  | P38 | 75–140 | 144 | 2.57 s | about 1.6 s |
  | HDM | 88–152 | 156 | 2.75 s | about 1.8 s |
  | Gewehr 43 | 101–192 | 196 | 3.42 s | about 2.1 s |
  | Thompson | 158–222 | 228 | 3.95 s | about 3.0 s |
  | MP40 | 158–222 | 227 | 3.95 s | about 3.0 s |
  | StG 44 | 113–204 | 208 | 3.62 s | about 2.3 s |
  | BAR | 158–228 | 232 | 4.02 s | about 3.0 s |

- **Kept whole:** the M1 Garand (en bloc) and the Springfield (stripper clip and bolt).
- **The shotgun:** loads shell by shell with no bolt step. Its reload raises event A7 (at 56), which marks the gun to be pumped when it's next drawn (global 15; state 12 plays 8017 rather than 8001). A partial reload passes those 2 ticks, so a chambered shotgun isn't pumped on its next draw.
  - Neither the original nor Rewritten pumps right after a reload; checked headless.
- **Checked headless:**
  - Slowed dumps before and after the cuts on 2_1, 1_2, 2_3 and 3_3.
  - Every partial reload still refilled to N+1 (closed-bolt guns) or N.
  - GameCube build unchanged (`regress.py`: 0 dropped).
  - **Not seen at full speed:** how the 8× dip looks in motion.

### Slam fire (Rewritten; ROADMAP GPM7, built 2026-12-21, not yet seen in the app)

The design is in [rewritten-weapons-plan.md](rewritten-weapons-plan.md), "Slam fire (GPM7)". A live setting, off by default: held, the player's Winchester fires each time its pump closes. The Mac's Settings window has the toggle, and O flips it in play.

- **Measured headless** (2_3 Easy, `FRONTLINE_WEAPON_TRACE`): held, a shot every 41 frames without it (0.683 s, 88 rpm) and every 22 with it (0.367 s, 163 rpm). Taps 1 s apart fire one shot each, either way.
- **The pump finishes first:** at each slam-fire shot, the previous firing animation stood at 45 of its 44 ticks (a temporary trace, removed). Without slam fire it's restarted at 42.
- **The HUD name** "Winchester 1897 (Slam Fire)" checked in a frame dump; the subtitle font has the parentheses.
- **Not yet:** the O key and the toggle in the app (key events can't be sent from the shell), the doubled pump at full speed, and its sound.

### Color palette (Rewritten; ROADMAP GR7, built 2026-12-14, not yet seen in the app)

Design, decisions and tuning: [color-palette-plan.md](color-palette-plan.md). In short:
- **The setting:** Color palette, Original or Vivid; Vivid by default and live. Rewritten only. `FRONTLINE_GRADE=0|1|split|alternate`.
- **The grade:** once a frame, over the finished 3D picture. It comes before the first 2D draw, or at the frame's copy when there's no 2D (cutscenes). The HUD, fades, overlays, menus and movies stay as they were.
- **Where it's drawn:** `gx_metal.mm` `GradeScene`, with `gx_shader.cpp` `grade_fragment` reading the EFB through framebuffer fetch.
- **The values:** `content/levels/grade.json` (`platform/src/grade.h`), a shared default plus per-stage entries. D-Day's are "original".
- **Tuning:** in the level editor's Level window, Color grade section, or with `tools/grade_survey.py` (a before/after sheet for every stage).
- **Shared source:** `CDMRenderBin::Link` now calls `NativeDrawClass(NATIVE_DRAW_VIEWMODEL)` before its depth-clear copy, not after. That way the copy isn't taken for the frame's end.
- **Fast smoke:** its pass stop is now taken only at the weapon's copy, so a cutscene frame's smoke can't land after the frame's copy.
- **Checks** (the plan doc has the numbers):
  - every frame graded, none missed, in play and in D-Day's cutscene;
  - 0% on D-Day and in Classic;
  - `FRONTLINE_HFR_VERIFY` exact;
  - Modern with 4x MSAA fine;
  - about 0.15 ms of GPU at 4K with 4x MSAA;
  - `regress.py` 0 dropped.
- **Not tried** on iPhone, iPad or Apple TV.

### Enemy ranks and speech (GP9 extension, GP20; built 2026-12-20/21, on the back burner)

The approved plan gives enemies five ranks with matching looks, guns and squad behaviour (K0–K4), and a speech system built from the disc's own voice lines (S0–S5). The design as built, with what's still open, is in [squad-ranks-plan.md](squad-ranks-plan.md) and [speech-plan.md](speech-plan.md) (milestone D, 2026-12-21); below is each milestone's history.
- **The ranks:**
  - contractors: hostile workers and civilians, handguns only;
  - grunts (lower enlisted): any gun;
  - guards: as grunts, but they hold their spot;
  - NCOs: team leaders, MP40 only;
  - officers: squad leaders, handguns only.
- **The user's decisions:**
  - Grenades by rank: grunts, guards and NCOs carry one; contractors and officers none. GP13 stays parked.
  - Specialists fold in: MG gunners and snipers are guards, Panzerschreck men grunts.
  - A lost leader costs coordination only (no retreat).
  - Contractors wear the disc's work clothes plus borrowed civilian clothes.
  - For speech: every line is tagged by voice by ear; lines play where they fit; calm soldiers chat until they notice the player; disc audio only.

**K0 (2026-12-20): the rules and their survey.**
- **`content/levels/ranks.json`:**
  - each stage's branches (army, SS, air force, navy, from the headgear its enemies wear);
  - the dress of every body and uniform (field, officer, worker, civilian, off duty, special, allied; the ambiguous uniforms were checked in their textures: BT07a is an officer's tunic, BT12 in 2_3 a waiter's vest, BT61 a kitchen jacket, BT17 a lab coat);
  - headgear classes;
  - per rank, the dress:headgear looks that fit it, its gun rule and grenade;
  - the assignment rules.
- **`tools/ranks.py survey [STAGE] [--soldiers] [--json]`** applies the rules to every stage, reading the overlays as the game does (moved, deleted and cloned soldiers; an overlay's own kind or gun sets win). It reports ranks, look and gun changes, looks a stage lacks, and guns to import. `check` validates the file (0 problems; 55 enemy outfits classified).
- **What the rules give** (1,358 enemies on 19 stages):

  | Rank | Count |
  |---|---|
  | Contractors | 209 |
  | Grunts | 341 |
  | Guards | 499 |
  | NCOs | 212 |
  | Officers | 97 |
  | Kept as story or scene characters (rank given, look and guns kept) | 94 |
  | Left out: vehicle crews without a character look (20) and soldiers in allied dress (3) | 23 |

- **Changes:**
  - **Looks:** 277 changed, all from each stage's own records. Grunts trade side caps for helmets on the same uniform; NCOs take side or field caps; officers take officer caps and tunics.
  - **Guns:** 962 changed, mostly grenades added.
  - **Imports needed:** the MP40 for NCOs in 2_3, 4_2 and 4_3; the P38 in 3_2, 3_3 and 6_1.
  - **Looks missing** (K2 borrows them): officers on 3_1 (5) and 5_4 (3); an NCO and an officer on 6_1.
- **Groups and areas:**
  - Groups are the designers' category-1 group ids. 1,322 of the 1,381 placed enemies have one; most groups hold 2–5 soldiers, with a median spread of 13 m.
  - Areas are groups within 40 m of a seed group, seeds taken largest first, so areas don't chain across a level.
  - Every choice is seeded by crc32 of stage, soldier and purpose, so the game can make the same choices (the JSON output is the reference for K1).
- **The user's call (2026-12-20):** Luftwaffe ground crew and Kriegsmarine mechanics in overalls under a service cap are lower enlisted, keeping exactly the disc's guns (`assign.uniformedWorkers: "soldier"`). They become grunts, or guards if their script holds a spot, never NCOs or officers, and they get no grenade added. On 5_1, 35 enemies are contractors instead of 53; on 5_3, none instead of 17.

**K1 (2026-12-20): the game hands out ranks.**
- **Data path:**
  - The platform reads `ranks.json` into `NativeRankRules` (new contract `sdk/frontline/ranks.h`, `platform/src/ranks.mm`).
  - It reads an overlay's `"ranks"` block (hand-set ranks and branches) into `NativeLevelRanks`.
  - The overlay reader and writer, and the level editor's document, keep the block, so saving in the editor no longer drops it (the editor's picker comes in K4).
- **Game** (`game/ai/enhanced/Ranks.cpp`):
  - **`NativeRanksLevelStart`** (in `Gameloop_Init`, after the imports' `LevelStart`) reads `weapbul_hard.dat` from the disc. It imports each rank's primary gun the stage lacks: the MP40 for NCOs on 2_3, 4_2 and 4_3, the P38 on 3_2, 3_3 and 6_1, each from 1_1, whose gun bank plays the shots.
  - **`NativeApplyRanks`** (in `LoadPropertyData`, right after `NativeApplyLevelOverlay`) works out the ranks on the records as patched (the overlay's moves, deletes and clones applied). It writes each enemy's kind (0x48) and guns (0x98, 0x9C, 0xA0), so `CreateGerman` makes soldiers with them unchanged. A restart reuses the records.
  - **`NativeRankOfRecord`** serves the rank to later milestones.
- **Same choices as the tool:**
  - The game mirrors `tools/ranks.py`: same order, same crc32 seeds, numeric group order, clones numbered as `NativeOverlayCloneOrdinal` counts them.
  - `FRONTLINE_RANK_TRACE=1` logs each soldier's choice (`[rank]`) and each spawned soldier's kind and held guns (`[rank-spawn]`, from a hook in `CreateGerman`).
  - `tools/ranks.py compare LOG` checks both against the tool.
- **Switches:** `FRONTLINE_RANKS=0` turns ranks off; `=looks` or `=guns` writes only one of them (for bisecting).
- **Two findings, now rules:**
  - **Skeleton:** one character record on every stage, `BM37_20L` (`HelmetGerman`), is on `Human.skl`, not `Soldier.skl`. A soldier wearing it lacks the scripts' animation states. Looks are now only handed out from `assign.skeleton` (Soldier.skl), and a soldier on another skeleton keeps his look.
  - **Pistol animations:** pistol holders play animation states 2201–2249, and 2_2's and 6_1's animation files have none of them. A pistol-armed officer crashed 2_2 at about 60 s, calling the state callback table at -1. `guns.animationChecks` makes a gun available only where its state (2248) is in the stage's animations (the game asks `g_AnimDB`; the tool reads `emt_<stage>.emt`). So 2_2's and 6_1's officers keep their disc guns.
  - **Other gaps:** the other per-stage animation gaps belong to allied soldiers (states 2250–2284: M1 Garand, Mark II) or to set pieces.
- **Missing-state guard:** `CallStateCallback` (`game/anim/AnimState.cpp`) now skips a state the level's animations lack and logs it once, instead of crashing. Ranks avoid the known cases; this protects against unknown ones.
  - **Fixed 2026-12-22:** the end of a state had a call of its own without the guard, so a missing state still crashed, a moment after it was skipped. 1_1 did at the Browning, whose attackers have a soldier with a Panzerschreck (`content/levels/1_1.json`, record 98). His script is now told the state is over and goes on. He stands stiffly, which the user left for later (2026-12-22): it takes another stage's animations, or another gun.
- **Checked headless:**
  - all 19 stages match the tool for every soldier (1,358, 0 differences);
  - 19 spawned soldiers on 1_3, 2_2, 3_2 and 5_1 hold their rank's guns and wear its look;
  - a reboot into 2_2 (`FRONTLINE_WARP_AT`) gives identical ranks;
  - the 2_2 fight runs 100 s;
  - `tools/smoke.py` passes all 20 runs with no missing-state warnings;
  - debug and release builds are clean.
- **Not seen:** the looks on screen (the scripted walk left the camera on the sky) and anything in the app. The squad brain doesn't use ranks yet (K3).

**K2 (2026-12-20): borrowed looks and civilian clothes.**
- **Whole donor soldiers, not composed types.** The survey of every look on the disc found real outfits for every branch and leader rank: army, SS, Luftwaffe and U-boat officers in officer tunics and peaked caps, and side-cap NCOs in all four branches. So a stage short of a look borrows a whole soldier record from another stage (body, uniform, face and cap together, bound with the donor's own texture pack), rather than stitching parts together. A donor's pack is 0.4–0.8 MB. `soldier-types.json` isn't used.
- **What's borrowed** (`tools/ranks.py borrow`, the rules in its help):
  - A soldier who needs a new look is a need when his stage has none of his rank's `"borrow"` looks in his branch: an officer tunic with a peaked cap for officers, a field tunic with a side cap for NCOs, the whole list for other ranks.
  - Donor stages are picked greedily, at most `assign.donorBudget` (2) per stage: most soldiers helped first, then same mission, then disc order. Each need gets up to `assign.borrowPerNeed` (4) looks, and never more than the soldiers who need them.
  - A need no donor can meet falls back to the rank's whole list, then any branch, and is dropped where the stage has a lesser look of its own.
- **Contractors in civilian clothes:** the contractor's `"civvies"` rule dresses 30% of contractors in bare-headed work clothes in civilian clothes instead.
  - Bodies BM10, BM25, BM26, BM27 and BM40 only. BM24 looks like a dress and BM16 is a waiter.
  - Welders and cooks keep their masks and hats, which go with their scripts.
  - 24 contractors on 1_2, 1_3, 1_4, 2_3, 3_1 and 5_1 wear them.
- **Aprons (the user's report, 2026-12-20):** BM14 with BT08a is a soldier in a kitchen apron; 2_2's pub and 4_1 use it. An NCO in one turned up on A Rough Landing (2_1), borrowed from 2_2. `assign.neverHandOut` keeps it out of every pool, borrowed or not, and the NCO and officer ranks `"avoid"` it, so a leader the disc dresses in one gets a new look. The 22 grunts and guards the disc puts in aprons keep them.
- **Branch preference:** a soldier given a new look now prefers his own uniform in his own branch, then his branch, then his uniform. So an SS rifleman promoted to NCO wears an SS side cap, not an army one.
- **Data path:** `tools/ranks.py borrow --write` writes the per-stage list into ranks.json's `"borrow"` block. The game imports exactly what it lists, so the two can't drift; `check` fails when the list is stale.
  - **Level start:** `NativeRanksLevelStart` adds each listed record as a soldier import.
  - **Choosing looks:** `ReadLooks` adds those records to the rank's pool (and only that rank's).
  - **Voices:** borrowed soldiers keep the stage's own voice (`NativeImport.keepVoice`, new); 2_1's and 3_3's voice banks are their American allies'.
- **The result:**
  - Every enemy on every stage now has a fitting look (12 were missing).
  - 12 stages borrow 1–10 records each, from 2_2 mostly, plus 1_3, 2_1, 3_2, 4_1, 5_1 and 5_2.
  - 306 looks change, 96 of them to borrowed ones.
  - The ranks themselves are unchanged.
  - The gaps K1 left: 3_1's officers come from 3_2 and 2_2; 5_2's and 5_4's from 2_2 (SS) and 5_1 (Luftwaffe); 6_1's NCO and officer from 4_1.
- **Checked headless:**
  - all 19 stages match the tool for every soldier (1,358, 0 differences);
  - spawned soldiers wear borrowed looks with their rank's guns: a civilian contractor on 1_2, an officer on 4_3, an NCO and an officer on 5_4;
  - on screen, with a test overlay outside `content/` dressing 6_2's three starting GIs in an NCO look (2_2), an officer look (4_1) and civilian clothes (2_2), each renders with its home stage's textures; 2_2's BT01 tunic is a different texture from 6_2's BT01;
  - debug and release builds are clean.
- **Not seen:** borrowed looks in a real fight, and anything in the app.

**K3 (2026-12-20): squad leaders.**
- **Ranks reach the brain:** `NativeRankSpawned` (CreateGerman) passes each soldier's rank to his AI state (`NativeAISetRank`, new in `EnhancedAI.h`; `nai::State.rank`, -1 unranked).
- **Leaders** (`game/ai/enhanced/Squad.cpp`, `Lead`): every fireteam and squad keeps a leader, its most senior member: officer, NCO, then an acting leader (grunt, guard, contractor), a Roamer first among equals. A more senior soldier who joins takes over at once; a leader who drifts out of the squad is replaced at once.
- **Losing a leader:** a leader killed leaves his squad, and his fireteam, leaderless for the profile's new `regroup` time (Easy 12 s, Medium 8, Hard 5, Unfair 3; `FRONTLINE_AI_TUNE=regroup=`). Then the next most senior member is promoted. No retreat or flight (the user's choice).
- **Orders need a leader:**
  - A leaderless squad starts no bound, flank, assault, flush, fall back or search spot, and doesn't switch into assault or fall back.
  - A member of a leaderless fireteam gets no new move.
  - Moves under way finish, suppression and callouts go on, and everyone fights on through his own script.
- **Tempo by leader:**
  - **Officer:** orders every think; may run a flank and a bound at once.
  - **NCO:** orders on 4 thinks in 5 (`squadThink` x1.25); one maneuver at a time, as GP9.
  - **Acting leader:** orders on 2 thinks in 3 (x1.5); no flanks.
  - **Unranked** (`FRONTLINE_RANKS=0`): as GP9, every think, one maneuver.
- **Trace** (`FRONTLINE_AI_TRACE=1`): each soldier's rank, appointments, takeovers, losses and promotions; the squad summary line says who leads it, "no orders this think", or how long it has left to regroup.
- **Test switch:** `FRONTLINE_SQUAD_KILL_LEADER=<s>[,<s>...]` shoots the leader of the led squad nearest the player at those times (a 1000-damage hit through his script's own hit event, so he dies as if shot).
- **Checked headless** (2_2 Hard, walking forward at 60 s):
  - squad 1 is led by a guard until its officer arrives and takes over (58 s); an NCO takes over a fireteam from a guard;
  - the officer shot at 65 s: squad and fireteam leaderless, no orders for 5 s (every summary line "bound: leaderless", no moves), then an NCO promoted at 70.3 s, who orders a flank at once; a grunt becomes the fireteam's acting leader;
  - that NCO shot at 80 s: the next NCO takes the squad at 85.3 s, a guard his fireteam;
  - with `FRONTLINE_RANKS=0`, every leader is unranked and orders go out every think;
  - `tools/smoke.py` passes all 20 runs; debug and release builds are clean.
- **Not seen:** leaders in a real fight with the player shooting, and anything in the app. The editor's Squad panel doesn't show leaders yet (K4).

**K4 (2026-12-20): behaviour by rank, and the editor.**
- **Each rank's `"ai"` in ranks.json** (the format is its `"aiNote"`; `tools/ranks.py check` validates it; `NativeRankRuleOf` serves it to the brain):

  | Rank | Moves | Flanks | Charges | Other |
  |---|---|---|---|---|
  | Contractor | no | no | no | aim error x1.6, reaction delays x1.5 |
  | Grunt | yes | yes | yes | |
  | Guard | no | no | no | takes cover only within 6 m of where it was placed |
  | NCO | yes | yes | yes | picked first to rush and to throw a flush grenade |
  | Officer | yes | no | no | bounds only when nobody else can; cover behind the squad's middle, gaining no ground |

- **Where it acts:**
  - **`Squad.cpp`:** bounds, fall backs and search spots need "move"; flanks "flank"; rushes "charge", and a rank that may not charge gets "don't" from `SquadChargeVerdict` for its script's own charge roll. NCOs sort first for rushers and flushers; officers bound last. A search's watcher is preferably one that may not move.
  - **`Cover.cpp`:** a guard's cover choice skips cover beyond its post (it stays put when there's none, logged every 5 s); an officer's scores cover nearer the threat than the squad's middle worse.
  - **`State.cpp`:** a rank's aim scale applies once to its inaccuracy, when its rank arrives; its reaction scale to its target-search and hearing delays (`NativeAIReactionFrames` now takes the soldier).
- **Editor** (developer builds):
  - **Inspector, Soldier section:** a **rank** picker: "by the rules (the rank the game gave it)" or a rank set by hand, which writes the stage overlay's `"ranks"` block (with undo; applies on Apply, like other edits; `Document::RankFor` / `SetRank`).
  - **Squad panel:** the squads table has a **Leader** column (its leader's rank, or "none, N s" while it regroups); the soldiers table has **Rank** and **Leads** (team or squad) columns; the 3D labels add the rank's letter (C, G, U for guard, N, O) and * for a team leader, ** for a squad's.
  - **`FRONTLINE_EDITOR_SQUAD=1`** opens the Squad window from the start (for display dumps).
- **Checked headless:**
  - 2_2 Hard: a seated guard found no cover within 6 m of his post and stayed; officers took cover behind their squads; the dump shows the Inspector's "rank: by the rules (guard)" and the Squad panel's Leader, Rank and Leads columns.
  - 1_3 Hard: contractors' inaccuracy is 0.84 against 0.52 for others (x1.6).
  - `tools/smoke.py` passes all 20 runs; debug and release builds are clean.
- **Not seen:** NCOs leading a rush or throwing a flush grenade, and contractors refusing a charge. No assault happened headless: the scripted reload never registered. Nothing has been tried in the app, including the rank picker.

**S0 (2026-12-20): speech groundwork.**
- **GP9's barks are silent (confirmed).** In 110 s of a 2_2 Hard fight, 1,346 voices started and none came from the VocBnk's ARAM range, so the soldiers' own pain and death shouts are silent too. Voice event 8 reaches only the VocBnk, a placeholder there.
- **Bigger sound memory:**
  - the emulated ARAM is 64 MB (`kAramSize`, `platform/src/audio.cpp`);
  - the animation pool moved to its top 8 MB (`ARGetSize() - 0x800000`, `game/anim/AnimDatabase.cpp`);
  - the sound pool takes everything below it (`snddrv.c`): 56 MB, where it was 8 (on the console's 16 MB the layout is unchanged).
  - Checked: borrowed lines start at ARAM addresses past 8 MB and play.
- **More bank slots:**
  - AEMS module bank slots 16 → 32 (`SNDAEMS_BANKSLOTS`, `aems.h`);
  - donors 8 → 24 (`AEMS_MAXDONORS`, `saems.c`; `kMaxBanks`, `Sounds.cpp`);
  - SND banks 16 → 32 (`caps.maxBanks`).
- **What the disc's voice lines are** (found by tracing; it corrects the plan):
  - **ScrBnk lines are event 7.** The category picks a group of the bank's samples, and the variant picks a sample within the group. Category 1 is the dialogue, about 0–45 per stage. Categories 2 and 3 are other samples (category 3 holds 2_2's radio). Neither number follows the samples' order in the file, so the subtitle order from `dump_text.py` is not a line number.
  - **LoadN banks are module bank 4014 (modules 4067 and 4071).** Event 7 never reaches them. The sound tables' "alt" entries send **event 0xE** (`{14, category, variant, …}` like event 7) to module 4071, whose table differs per bank. 2_2's Load9 holds the pub and truck dialogue at category 1, variants 5–17; most other banks hold a 9-entry stub.
  - **Event 15** (`{15, category 1–10, variant 1–13, azimuth, distance, 0–9}`, tracked on a soldier like voice event 8; no sound table sends it) reaches module 4067's larger table (171 entries in 3_1's Load8). The engine seems to pick within a category's range, so a variant is not one sample. 3_1's Load8 "Did you hear something?" is somewhere in there, not yet found.
  - So: 304 of the 384 subtitled lines are in ScrBnks and can be said now. The 80 LoadN lines need S1's catalog to read each bank's module tables first.
- **Borrowed speech banks** (`world/imports/Sounds.cpp`):
  - A new import kind, `NATIVE_IMPORT_SPEECH` (`bank` 0: ScrBnk, n: Load<n>.abk; added by game features only), loads a donor's ScrBnk or LoadN bank whole under its own bank id, as I5 does for gun banks.
  - A stage's own LoadN banks load the same way, since the one-shot slot holds whichever one a script wants.
  - `SpeechRoute(stage, bank)` gives the donor to route to.
  - The imports trace lists each donor's modules and the main memory it keeps. A ScrBnk keeps 13–21 KB, since its samples go to ARAM. A LoadN bank keeps all of its ~300 KB in main memory, which the S3 budget must count.
- **`frontline::speech::Speak(speaker, line)`** (`game/audio/Speak.h/.cpp`):
  - A line is (stage, bank, category, variant). It plays through `PlayScriptedSound` (event 7, or event 0xE for a LoadN bank), scheduled on the speaker so it follows him, and routed to its donor.
  - It also provides `NeedBank` (at level start), `CanSay`, and `Hush` (as the scripts' EndSound).
  - Subtitles and lip-sync come from the sample as on the disc. The subtitle's "optional" flag is the line's own, so overriding it for orders is left to S3/S4.
- **Switches:**
  - **`FRONTLINE_SPEECH_TRACE=1`:** lines said, subtitles shown, and whose face the lip-sync moves.
  - **`FRONTLINE_SPEECH_TEST=<s>:<m>_<st>:<bank>:<category>:<variant>[-<last>][,…]`:** at AI second s, the soldier nearest the player says the line. Its bank loads at level start. A range says one line every 1.5 s, or every `FRONTLINE_SPEECH_TEST_STEP` seconds: a sweep for finding lines.
  - The director's home is `game/ai/enhanced/Speech.cpp` (only the test so far), with `NativeSpeechLevelStart` in Gameloop_Init.
- **Checked headless on 2_2 Hard:**
  - A 2_2 soldier said 3_1's "Who's got a cigarette?" (ScrBnk 1:24) with 3_1's subtitle. He also said lines borrowed from 4_1, 1_3 and 3_2, and a line from 2_2's own Load9 (1:10) through event 0xE.
  - Lip-sync moved the speaker's face.
  - With five donors loaded (about 9 MB), the 3_2 and 3_1 lines started past the old 8 MB.
  - Sweeps mapped 3_1's ScrBnk category 1: variants 0–12, 19–33, 35 and 41 carry its 30 subtitled lines.
  - `tools/smoke.py` passes all 20 runs; debug and release builds are clean.
- **Not done:** LoadN lines reached only through event 15; heard in the app.

**S1 (2026-12-20): the line catalog and lines.json.**
- **How a line is addressed, now mapped for every stage:**
  - A ScrBnk's event-7 categories and a Load bank's event 0xE each pick a player table in the bank's module. The variant picks an entry, and the entry names a patch.
  - **Event 15 is the soldiers' voice set:**
    - each category draws at random from a range of patches (1 pain, 2 death, 3 shout, 4 cover, 5 grenade, 6 suspicious, 7 melee, 8 alarm);
    - every Load bank of a stage answers it;
    - each bank's set is a different recording (lengths and audio differ), so each Load bank is effectively one enemy voice.
  - So the enemy shouts are on the disc, in the Load banks, not the placeholder VocBnk. S4 can play them through event 15 (one random line per category) instead of the silent voice event 8.
- **Game: a catalog mode.** `FRONTLINE_SPEECH_CATALOG=<file>` (`game/ai/enhanced/Speech.cpp`) runs at the stage's first AI second:
  - It loads the stage's own Load banks as donors, then starts every address and records the patch the player picked:
    - the ScrBnk through event 7, categories 1–10 × variants 0–127;
    - each Load bank through event 0xE the same way, and through event 15, 16 draws × variants 1–13 per category.
  - Each event is ended at once, and the sound timer is run by hand, since speech modules update on the timer, not at event start (`SNDAEMS_NativeTick`).
  - `SNDAEMS_NativeLastPlay` (`saemsbnk.c`) records a bank player's patch. It only watches the probed bank, because soldiers' footsteps play meanwhile and once polluted the record.
  - A first warm-up probe (the first event after loading starts no player) and one retry per failed probe make it complete.
  - `_userdata_client` now skips lip-sync when no speaker is set.
- **`tools/speech.py catalog [STAGE…] [--rerun] [--list]`:**
  - Runs the catalog mode per stage (about 9 s each; raw output in `build/speech/raw/`).
  - Reads each patch offline from its tags: the subtitle (tag 0x14's SMUL chunk), the length, and the audio. Load banks keep their samples inside the header, so their offsets count from the bank's start.
  - Merges identical audio into one line with several sources, and marks the addresses the stage's own sound tables reach. Animation entries count only if the stage's emt fires their id (opcode 0xC80F, id | 0xE000).
  - Writes `build/speech/catalog.json`.
  - **Result:** 18 stages (6_1, with no lines, never reaches an AI think in time); 6,205 lines (374 subtitled, 5,831 unsubtitled voice-set shouts). **All 404 subtitled patches on the disc are reachable** (379 distinct texts per stage).
  - It agrees with the earlier 1_3 study: its idle chatter 16–21 is unscripted, and 10–13 fire only in 1_4.
- **`content/speech/lines.json`** (with `content/speech/README.md`):
  - It tags the 374 subtitled lines by id and audio hash, without copying their text (the catalog has it). Each line has a category, ranks, fit tags and speaker, plus a voice, empty until S2.
  - Categories:

    | Category | Lines |
    |---|---|
    | story | 52 |
    | reply | 45 |
    | civilian | 40 |
    | chatter | 36 |
    | suspicious | 32 |
    | opener | 22 |
    | work | 22 |
    | challenge | 18 |
    | melee | 18 |
    | pa | 15 |
    | taunt | 14 |
    | hold | 13 |
    | search | 11 |
    | alarm | 10 |
    | callout | 9 |
    | ack, contact | 4 each |
    | address, assault | 3 each |
    | grenade | 2 |
    | flush | 1 |

  - That leaves 267 usable by enemies; story, loudspeaker and civilian lines are never reused.
  - Also: each stage's fit tags; 33 of the disc's exchanges as conversations (speakers from subtitle colors); composed patterns (opener → reply, address → ack); and the 150 Load-bank voice sets.
- **`tools/speech.py check`:** checks that every id is in the catalog with its hash, and that categories, ranks, speakers, fit tags, voices, conversations, patterns and voice sets are valid. Every subtitled catalog line must be tagged. It passes with 0 problems.
- **Thin spots for S4:** only 1 flush line, 3 assault, 4 contact, 3 address and 4 ack. Combat speech will lean on the voice sets' shouts.
- `tools/smoke.py` passes all 20 runs; debug and release builds are clean.

**S2 (2026-12-20): the editor's Speech window.**
- **Window** (`platform/src/editor/editor_speech.mm`; developer builds, collapsed like the others):
  - Loads `content/speech/lines.json`, with subtitles from `build/speech/catalog.json` (run `tools/speech.py catalog` first).
  - **Lines tab:** filters by stage, category, untagged-only, usable-only (hides story, loudspeaker and civilian lines) and text search. Each row has a play button, the line id, subtitle, category, ranks and voice.
  - The selected line shows its subtitle, length, color, sources and "voice set only". You can edit its voice (any listed voice, "untagged: any voice", or a new one), category, rank checkboxes, fit tags and a note.
  - **The listening pass:** keys 1–9 give the selected line voice V01–V09 (the first nine voices), then select the next line the filters show and play it. Buttons do Play, Stop and Next.
  - **Voice sets tab:** each Load bank's shouts, with a button per category that plays a random shout of that category, and a voice for the whole set (each set is one speaker).
  - **Voices tab:** the voices, each with an editable description and how many lines and sets use it. New voice ids count up (V01…), and an unused voice can be removed.
  - Save, Undo, Redo and Reload. Each field edit is one undo step.
  - Saving rereads the file and writes back only these tags (lines' category, ranks, fit, voice and note; voice sets' voice; the voices list), so conversations, patterns, stages and voice sets stay as they were.
  - The file is written the way `NSJSONSerialization` writes it: keys sorted ignoring case, 2-space indent. `lines.json` is now stored in that form (`tools/speech.py` `editor_json`, byte-identical to an editor save), so a save changes only what was edited.
- **Auditions through the game:**
  - The window queues a request (`NativeEditorTakeAudition`, `sdk/frontline/editor.h`) that `EditorView.cpp` takes each drawn frame. `frontline::speech::Audition` plays the sample straight from its bank's SND bank (`SNDBANK_play`), so any line can be heard on its own, voice-set lines included.
  - A bank the level hasn't loaded is loaded first (`imports::LoadSpeechBankNow`, mid-level). Donor banks are now added inside the sound system's critical section.
  - No speaker face moves (`AEMS_ClearObject`). The result shows in the window ("game: playing 3_1:0:28 (borrowed)").
- **Switches:**
  - **`FRONTLINE_SPEECH_LINES=<file>`:** the lines file the window reads and writes (tests).
  - **`FRONTLINE_EDITOR_SPEECH=1`:** opens the window.
  - **`FRONTLINE_EDITOR_SPEECH_SELECT=<line id>`:** selects a line; with **`_PLAY=1`** it plays once the game runs, and with **`_SAVE_TEST=1`** it gets a new voice and the file is saved.
  - Headless builds the editor's frames only while the display is dumped.
- **Checked headless on 2_2:**
  - The window lists 374 lines with subtitles. Selecting 3_1's "Who's got a cigarette?" and playing it loaded 3_1's ScrBnk mid-level and played the line with its subtitle (display dump read).
  - A save test on a copy changed only that line's voice and the voices list, and `tools/speech.py check` passed on the result.
  - `tools/smoke.py` passes all 20 runs; debug and release builds are clean.
- **Not tried in the app:** clicking through the window, the 1–9 keys, and hearing auditions through the speakers. **The voice tagging itself is the user's listening pass.**
- **The category drop-down crash (2026-12-20, found by the user):**
  - Two app crashes followed a use of the Speech window's category drop-down: "Missing PopFocusScope()" at the end of a frame, then "Forgot to call Render()" at the next one. So an editor frame was being cut off midway.
  - Reading the code and scripted clicks headless (opening both category drop-downs and picking from them, with the usable filter on and off) didn't reproduce it.
  - **What changed:**
    - Each editor frame now runs inside `BuildUISafely` (`editor.mm`). A C++ or Objective-C exception from a panel is logged and the frame's ImGui state put back, so the frame still ends.
    - ImGui no longer stops the app on recoverable mistakes (`ConfigErrorRecoveryEnableAssert = false`). It repairs them and shows its error tooltip.
    - Its errors and any exceptions go to stderr and `~/Library/Logs/Frontline Rewritten/editor.log`, so the next occurrence names its cause.
    - `FRONTLINE_EDITOR_SPEECH=1` now focuses the window once; focusing it every frame closed its drop-downs.
    - The user narrowed it down: it happens when the app window loses focus with the category drop-down in use. Replaying that headless, both by stuck Cmd+Tab keys and by clicks outside the window, didn't reproduce it.
    - So `Encode` also ends a frame left unended before starting the next. That was the 20:19 crash, which no setting makes recoverable. It logs that it did so.
- **Missing subtitles (2026-12-20):** the window had read the catalog only once, so a read made while `tools/speech.py catalog` rewrote it left every line's text "?".
    - **Found (from `editor.log` and the 21:01 report):**
      - Core Animation delivered the display link's frame callback on the **main thread** (a deferred display link flushed with a main-thread transaction, around the window losing focus) while the display thread was presenting too.
      - So `FrontlinePresent`, the game's display and the editor's ImGui frame ran on two threads at once. The log caught a frame torn mid-row in the Speech window's lines table.
      - **Fix:** `apps/shared/Presenter.swift` presents one frame at a time. An update arriving while another presents is skipped, and its drawable goes unused.
      - The editor's guards stay as a backstop.
  - The tool now writes the catalog to a temporary file and swaps it in.
  - The window rereads the catalog when the file changes (checked once a second), and shows a warning while it has no subtitles.
  - **`FRONTLINE_EDITOR_SCRIPT=<frame>:m:<x>:<y>|<frame>:d|<frame>:u|<frame>:k:<code>|<frame>:K:<code>[,…]`:** scripted mouse moves, left-button presses and key presses (Mac key codes) at editor frames, for headless editor tests. With `FRONTLINE_DISPLAY_RATE=1` the editor draws about one frame a second.

**S3 (2026-12-20): the speech director's core.**
- **The user's tagging rules (2026-12-20):**
  - A number fit tag is a mission folder: "2" means only Needle in a Haystack's stages (2_x).
  - "chef" describes the speaker, not the stage: only cooks (a `Cook`/`Chef` script) say those lines.
  - Subtitled lines are interchangeable between voices: anyone whose rank and the stage allow a line may say it. Voices only matter for the voice-set shouts.
- **Data:**
  - `tools/speech.py addresses` writes `content/speech/addresses.json` from the catalog: each tagged line's length and sources (stage, bank, event, category, variant, and whether that stage's own script says it), plus each stage's Load banks with a whole voice set.
  - The catalog stays in `build/`; this small file ships. `check` now knows the number and chef tags, reports conversations with a story line as notes (never said), and fails when addresses.json is stale.
  - `platform/src/speech.mm` (`sdk/frontline/speech.h`, `NativeSpeechLinesFor`) reads both files and keeps the lines that fit a stage:
    - speaker "enemy", not story, pa or civilian;
    - every fit tag the stage's;
    - not said by that stage's own script.
  - The apps bundle `content/speech/*.json` in `Resources/speech`. Developer builds read the source tree; `FRONTLINE_SPEECH_LINES` points at another folder.
- **Level start** (`game/ai/enhanced/SpeechDirector.cpp`; single player unless `FRONTLINE_SPEECH=0`; off in catalog mode):
  - **Voices:** 4 of the stage's voice-set Load banks, spread over its list, are loaded as donors. Only the stage's own: every Load bank of a stage lays its event-15 table out the same way, which the scripts rely on.
  - **Lines:** the stage's own ScrBnk is free. Up to 6 more banks are picked greedily by how many lines they add, combat categories weighted ×3 and alert ones ×2. Each line is said from its first loaded source.
    - Typically 92–99 of the ~130 lines that fit can be said, from 6 borrowed ScrBnks.
  - **Cost on 3_3:** 11 donors (cap 24); about 1.6 MB of main memory for the voice banks, ~80 KB for the ScrBnks, ~14 MB of the 56 MB sound pool.
- **Voices per soldier:**
  - Each hostile soldier gets the voice fewest living soldiers within 20 m have, then fewest in the level.
  - `BIFunc_AEMSEvent` routes the soldier's own script shouts (event 15) to that voice's bank, so all his pain, death and combat shouts are one man's. Before, they came from whichever Load bank the script had loaded, the same voice for everyone at once.
- **Arbitration:**
  - **Scenes:** nothing new for 5 s after a script's own dialogue line (event 7 or 0xE, category 1, from `BIFunc_AEMSEvent` or `PlayScriptedSound`; the director's own lines are told apart by `speech::Speaking`).
  - **Limits:** at most 2 soldiers talking at once; a speaker rests 3 s after his line; a line waits 180 s before it's said again.
  - Refusals are traced with the reason.
- **GP9's barks replaced:**
  - With the director on, `Bark` and `SquadBarks` (`Squad.cpp`) ask it instead of sending voice event 37, which was silent outside 2_1 and 3_3.
  - **Contact:** half the time a contact or callout line his rank may say (when there's one), else a combat shout of his voice set.
  - **Assault:** combat shout. **Moving to cover:** cover shout. **Flush grenade:** grenade shout.
  - The squad's `barkRest` still spaces them. With `FRONTLINE_SPEECH=0` GP9's old path runs as before.
- **`speech::Shout`** (`Speak.cpp`): event 15 {15, category, 1, azimuth, volume, 0} on a soldier, routed to a voice bank and tracked by the sound schedule, as the scripts send it.
- **Test switch:** a `FRONTLINE_SPEECH_TEST` entry ending in `!` is said as a script's own line would be (it sets off the scene hold).
- **`FRONTLINE_SPEECH_TRACE=1`** prints the banks borrowed, voices given, each line or shout said, why one wasn't, and (proof of the route) the sample the next play from the routed bank started.
- **Checked headless:**
  - **2_2 hard fight:** shouts played samples of the right category range from the soldier's own donor bank (bank ids 0xF001, 0xF003); script shouts went to each soldier's voice, consistently.
  - **5_1 hard:** a guard said 2_3's contact line from the borrowed 2_3 ScrBnk (patch 19, as tagged). A test scene line held a contact shout back ("a scene is talking").
  - `FRONTLINE_SPEECH=0` on 2_2: GP9's bark path, no director.
  - `tools/smoke.py` passes all 20 runs; debug and release builds are clean.
- **Not done or not seen:**
  - Not heard in the app.
  - Once, a shout's event didn't start (`AEMS_BeginEvent` -1); the bark went to the next try.
  - Leaders' orders and acknowledgments are S4; idle chatter and conversations S5.

**S4 (2026-12-20): combat speech through leaders.**
- **Moments** (`Squad.cpp` `SpeakFor` and the order sites; the director's `kIntents`):
  - **Alerted squad:** the member nearest the player says a suspicious or challenge line (70%), else a suspicious shout.
  - **First contact:** 1.5 s after the contact shout the squad's leader raises the alarm, an alarm line or an alarm shout, once a squad.
  - **Orders, by the squad's leader only:**
    - **hold:** when the first suppressors of a spell start, at most every 30 s;
    - **search:** on starting a search;
    - **assault:** a line, else a combat shout;
    - **flush:** a line only.
  - **The player just hid:** the member who lost sight of him last says a callout, at most every 15 s a squad.
  - **Taunts:** grunts only, at most every 20 s in the level: 25% of near misses, and half the times the player starts reloading or is badly hurt in a grunt's sight.
  - **Acknowledgments:** 30% of order lines, by a squadmate within 25 m of the leader, 0.3 s after the order ends.
- **Orders follow the voice:** `SpeechOrder` says how long the move waits: 0.7 s after a line starts, 0.3 s after a shout, 0 if nothing was said. The assault's rush and the flush throw wait for it, and the rushers' battle shout waits for the rush.
- **Arbitration:**
  - Orders and alarms may be a third voice.
  - Queued lines (alarms, acknowledgments) wait up to 4 s for a busy speaker.
  - Leaderless squads give no orders and raise no alarm: they only call contact, call out, sound suspicious and taunt.
- **Lines come from lines.json ranks:** hold, search, alarm and assault lines are NCOs' and officers'. So an acting leader (a grunt or guard) mostly can't give a spoken order, and his order is silent (traced as "has no … line"). Flush has one line on the disc (5_4's), heard only where the director borrowed its bank.
- **Test switches:**
  - **`FRONTLINE_SPEECH_ORDER_TEST=<s>:<alarm|hold|search|assault|flush>[,...]`:** the leader of the nearest squad gives that order at AI second `<s>`, and every order line is acknowledged.
  - **`FRONTLINE_AI_PRESSED_TEST=<s>[,...]`:** the player counts as reloading for 3 s from each second, and not otherwise. Headless, the player reads as "pressed" from 1.2 s and never stops, so before this switch no assault or taunt edge could happen headless. That's why GP9's assaults were never seen headless.
- **Checked headless on 2_2 hard:**
  - The officer raised the alarm 1.6 s after contact with 2_3's line.
  - At a forced reload: a grunt taunted (3_2's line), the officer said 5_3's assault line, the rushers set off 0.7 s later and shouted, and a grunt acknowledged with 1_2's line.
  - A second assault with no free line: the officer shouted and the rush followed 0.35 s later.
  - The order test: a search line (5_3's) and an acknowledgment (1_3's) 1.4 s later. Flush had nothing to say there (5_4's bank not borrowed).
  - A squad whose officer was shot before contact gave no alarm. After the NCO's promotion, he gave the assault order.
  - `tools/smoke.py` passes all 20 runs; debug and release builds are clean.
- **Seen but not fixed:**
  - Two soldiers sharing a voice can't start a shout at the same moment (the second `AEMS_BeginEvent` gives -1). The bark goes to the next try, about 0.4 s later.
  - With 4 voices, squadmates sometimes share one.
- **Not heard in the app.**

**S5 (2026-12-20): idle chat.**
- **Who** (`SpeechDirector.cpp` `ChatThink`, every 2 s):
  - Calm soldiers: no target, squad unaware, and not a scene's actor. A new lines.json list, `"sceneScripts"`, names the scene actors (the pub, the card players, interrogations, the disguise checks, …).
  - Only within 30 m of the player, seen or not, so chat stops once he's noticed.
- **What:**
  - **A group** (partners within 6 m; one exchange at a time):
    - 60% of the time, a written exchange whose lines their ranks may say (the first two may swap slots);
    - else a composed one from `"patterns"`: opener then reply, address then ack, and the new work then work.
  - **A lone soldier** (or a group nothing fits) mutters a chatter line every 40–90 s; a contractor may say work talk instead.
  - **A cook's contact** was meant to be a cleaver threat (a melee line). Corrected 2026-12-21: all 15 exist only inside voice sets, so none can be called and cooks say an ordinary contact line.
- **Turns:** each starts 0.3–0.8 s after the last ends. The scene hold and the two-voice limit apply; the speakers' rest doesn't apply between turns. Afterwards they keep quiet 60–120 s.
- **Interruption:** anyone in the exchange alerted or killed cuts it off. The line playing stops (`speech::Hush`), and he (else the speaker) says a suspicious line.
- **Heads don't turn** to each other: the game's head tracking only follows the player, so this part of the plan is dropped. The lines' lip-sync still moves the faces.
- **Data:**
  - The platform now passes the conversations whose every line fits the stage, the patterns and the scene scripts. The director keeps the conversations whose every line it can say.
  - Bank picking counts a written exchange's line one more.
  - Loaded per stage (trace): 2_2 has 22 chatter, 10 opener and 20 reply lines and 12 written exchanges; 1_3 has 11 exchanges; 3_1 has 9.
- **Checked headless (the player standing at the start):**
  - **2_2:** two guards played 2_3's two-line exchange 2 s in, then muttered a chatter line each after their rest.
  - **1_3:** two contractors traded a composed opener and reply.
  - **3_1:** the stage's own scripted dialogue held the director off, and no calm group was in reach.
  - **Interruption on 2_2:** a fight starting during the exchange ended it after its first line. That guard said a challenge line; then his partner called contact and the officer raised the alarm.
  - `tools/smoke.py` passes all 20 runs; debug and release builds are clean; `tools/speech.py check` passes.
- **Worth listening for:**
  - Composed exchanges pair any opener with any reply, so some won't follow on in meaning. Retagging a line (opener, reply or chatter) in the Speech window changes what it's paired with.
- **Not heard in the app.**

**Soldiers' own lines (2026-12-21, after S5; the user's request, modeled on the rank picker).**
- **Overlay:** a stage's `"speech"` block (`platform/src/overlay.h`) gives soldiers their own lines.
  - Soldiers are named as in `"ranks"`: record, class and disc position, or a clone's ordinal.
  - Each entry has `"lines"` (lines.json ids, up to 16), `"only"`, `"voice"` (a Load bank of the stage) and `"note"`.
  - The game matches entries to soldiers with `NativeRecordIs` (`Ranks.cpp`), factored out of the hand-set ranks' match so both use one rule (a moved record by its move edit's "at").
  - Each soldier now keeps its placement record (`NativeAISetRecord`, from `CreateGerman`).
- **Director:**
  - **Reserved:** an assigned line is his alone in the stage; no one else picks it, in a moment or an exchange.
  - **What he says:** his own lines go first in every pick: orders, contact, taunts, chat and so on, by their category's moment. A line whose category has no moment (story, pa, civilian, …) is said as a calm mutter. "only": he says no other lines (his shouts still play).
  - **Tags don't apply:** an assigned line is said whatever the stage's fit tags, its category, its ranks, or whether the stage's own script says it.
  - **Banks:** an assigned line's bank is borrowed before the usual 6, up to 6 more.
  - **Voice:** "voice" pins his shouts to that Load bank, added as a voice if it isn't one (up to 8).
- **Editor:**
  - **Inspector:** under a soldier, after the rank picker, an "own lines" section lists his lines with play and remove buttons. It has "only these lines", a "shouts" voice picker, a note, and a filtered list (category and text) to add lines from.
  - **Speech window:** the selected line's details show which soldiers of the open stage have it, and "Give to the selected soldier" adds it.
  - Undo and Save as other overlay edits; applies on Apply (stage restart).
  - **`FRONTLINE_EDITOR_SPEECH_GIVE=<line id>`** (with `FRONTLINE_EDITOR_SELECT`, `FRONTLINE_EDITOR_SHOW=1`, `FRONTLINE_DISPLAY_DUMP` and `FRONTLINE_DISPLAY_RATE`): gives the selected soldier the line and saves the overlay (headless tests).
- **Checked headless on 2_2** (a scratch overlay via `FRONTLINE_OVERLAYS`):
  - The two guards by the start (records 267 and 268) matched their entries.
  - 267 ("only", a 1_3 story line that names Gotha) stayed out of group chat and muttered that line from a 1_3 ScrBnk borrowed for it.
  - 268 got his pinned Load8 voice.
  - The give test added a line to 268's entry and saved the overlay, keeping the rest.
  - `tools/smoke.py` passes all 20 runs; debug and release builds are clean.
- **Not seen:**
  - The Inspector section's layout: it sat below the panel's fold in the frame dump.
  - Clicking through it in the app.

**D (2026-12-21): the docs.** [squad-ranks-plan.md](squad-ranks-plan.md) and [speech-plan.md](speech-plan.md) describe the design as built. Checking the code and data for them turned up gaps, listed under "Open" in speech-plan.md and not fixed yet:
- 52 of the 244 usable lines exist only inside voice sets and can't be called, the cooks' among them;
- nobody speaks on 6_1, which has no voice sets;
- near-miss taunts come from soldiers who haven't found the player yet;
- a pinned voice can also go to other soldiers;
- voice tags aren't read by the game.

The user put the rest, including giving lines to specific soldiers stage by stage, on the back burner.

**GP24 (2026-12-23): death taunts.** An enemy taunts the player as he dies, in missions 1–5. The design is in [speech-plan.md](speech-plan.md#death-taunts).
- **How D-Day does it:** `Player_6_1`, a script class only 6_1 has, plays sound 40 (the call for a medic) right before `PlayerDeath`. Every other stage's `Player` only calls `PlayerDeath`, so the hook is in `BIFunc_PlayerDeath`.
- **Found on the way:** loading a bank mid-level takes 20–36 ms whatever its size, so the next phrase is drawn and loaded as the level starts and at each restart.
- **Subtitles outlived a restart:** they show for 5 s and nothing took them down. `ClearSubtitles` does now.
- **Checked headless:**
  - all eleven recordings: the right sample and subtitle;
  - two deaths in each of the 19 stages: a taunt each time in missions 1–5, from an enemy when one was within 30 m and at the player otherwise; none in 6_1, which still played its medic line, or 6_2;
  - eleven deaths in a row: all nine phrases before one came back;
  - loudness: a line from 28.5 m starts about 3 dB below one at the player, and walls take 2.5 dB more;
  - frame dumps: the subtitle fades with the screen and is gone after the restart;
  - the ten test programs and `tools/smoke.py`.
- **Not heard by the user yet.**
- **22 more phrases (2026-12-24),** written by the user: the nearest German recording plays under the user's own subtitle. Checked headless: every new recording's sample and subtitle, ten random deaths, all the banks in one stage, the ten test programs and `tools/smoke.py`.

**GP23 (2026-12-24): walking while aiming.** Aiming no longer roots the player in single player: he walks at half pace instead of leaning. The design and what was measured are in [iron-sights-plan.md](iron-sights-plan.md#walking-while-aiming-gp23).
- **Found on the way:** `FRONTLINE_INPUT`'s `@FORWARD`, `@BACK` and `@LEFT` turned the mouse instead of pressing the keys, since the script's mouse codes shared their numbers. Fixed in `pad.cpp`; the app was never affected.

## Next

1. Playtest with mouse and keyboard and list the game behavior issues left from Phase 1.
2. ~~The mode switch~~: done (the setup screen).
3. ~~Key remapping in Settings~~: done.
