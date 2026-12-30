# 1999 mode (P2)

Hand-maintained. Plan approved 2026-12-30, complete the same day. How it works, and what to mind in new code, is in [0024](../architecture/0024-1999-mode.md); this is how it was built. The game as a console of 1999 would have shown it, and with the health and the sound of then: a choice in the launcher, for the whole run, off by default.

## The user's decisions (2026-12-30)

- **The look is the prototype's,** nothing beyond it. Its pictures are in `build/ps1-mockups` (not in git: they show the disc's art).
- **The launcher only.** It can't change while the game runs.
- **Text and icons are the disc's,** at the low resolution, menus included.
- **Always 4:3.**
- **The old health:** packs, and none that comes back by itself.
- **Sound like a PS1's:** effects and voices at about 11 kHz in 4 bits, music and streamed dialogue at 18.9 kHz.
- **Left out:** simpler soldiers, 30 frames a second, splitting big walls so they bend less, sharp menus.

## Steps

| Step | What | State |
|---|---|---|
| N1 | The switch, the launcher, the picture | done 2026-12-30, seen by the user |
| N2 | The compass, the ammo, the disc's fonts and icons | done 2026-12-30 |
| N3 | The old health | done 2026-12-30, for the user to play |
| N4 | The sound | done 2026-12-30, approved by the user from the recordings |
| N5 | Docs and full checks | done 2026-12-30 |

The user commits after each step.

## N1: the switch and the picture (2026-12-30)

**`Mode1999()`** (`platform/src/settings.cpp`; `NativeMode1999()` for the game) is all there is to ask. The settings the mode goes without say they're off by themselves, through `Modern()` there, so nothing else has to know: ray tracing, HDR, ambient occlusion, blob shadows, flash and corrected lighting, bicubic filtering, MSAA, draw distance, widescreen, and the realistic sky, water and effects. The grade and the replacement textures ask for the mode themselves. What was chosen in the launcher stays, grayed out.

**The picture** is 320 x 224 (`RenderScale()` is 0.5). In the scene's shaders (`scene_shader.cpp`), by the function constant `k1999`:

- **Corners on whole pixels** (`Placed`), so things shake a little as they move.
- **Textures bend:** halfway between right and as if every triangle faced the player.
- **Small textures:** at most 64 texels a side, from the mipmaps there are, one by one and in 15-bit color. The sky has 128, and so has the GPU's, which a stage at another time of day keeps, since the disc has none for it.
- **Only the scene.** What's on the screen isn't touched.

**15-bit color with its pattern** is put on by the frame's last pass (`finish_picture`), so photos and picture dumps have it. **The window** shows squares, all as large, at any size (`display_pixels`). **Fog** is a tenth nearer (`NativeSetFog`). **Photo mode** saves each pixel as four by four: 1280 x 896.

**Checked,** headless, by the picture tour (a stopped stage from fixed places):

- **Off, nothing changed:** 1_1 and 3_1 as they come, 6_2 at 1080 lines with everything on but ray tracing, and 1_3 at 720 with that and HDR. The new build's views are as near to the old's as two runs of the old are to each other. What differs is what moves: the gun in hand, soldiers.
- **The launcher's settings don't get in:** 168 views of 1_3 with every one at its highest are the same as without, byte for byte.
- **Every stage** with `smoke.py --draw-check` in the mode, and a picture of each but D-Day's landing, which begins with its poem.
- **The four approved views** beside the prototype's; a night stage, split screen, a movie, a photo; the debug build with Metal's validation.

**A trap:** `FRONTLINE_FREEZE_AT` counts from the start of the run. With nine at once the stages were still loading, and two loading screens compare as equal.

## N2: the HUD, the fonts and the icons (2026-12-30)

Single player's; multiplayer keeps the disc's layout, in the disc's fonts.

- **The compass** (`UserInterface::ShowsCompass`, `CompassX`, `CompassY`): 1.4 times the disc's size, its middle at 92, 75. With it come the health ring, green, yellow and red, which blinks under 25, and the disc's red wedges for where hits come from. The arcs around the crosshair are off.
- **The ammo** (`DrawAmmoAtTop`): magazine, picture and reserve at the top right; under them, small, the grenades, and the gun's name while it's new in hand.
- **Hints** at the top are lower, just under the compass: the disc's font is wide, and 49 letters would run across it.
- **The disc's fonts** are what `CFont` draws whenever `NativeLettersReady()` says no. **They have one size each,** and `SetSize` does nothing: scaled down, they can't be read. So what we lay out ourselves has places of its own for them:
  - Subtitles have longer lines, farther apart (`SubtitleLog.cpp`).
  - Briefings use the smaller menu font, and a page that's too long goes on on a second sheet (`JournalScreen.cpp`).
  - Photo mode's help goes over as many rows as it takes (`FreeCamera.cpp`).
- **Sharp letters at half their size:** each letter starts on a whole pixel (`BoxOf`, `Font.cpp`), and the screen's pictures are read a mipmap level sharper than the GPU would (`flat_fragment`). Without that an "o" looked like an "a".
- **The disc's icons and logo:** `PictureFor` (`replace.mm`) passes ours over. Those asked for by name stay ours: the sun and the moon, for which the disc has nothing, and the loadout's ammo, whose disc pictures the menus don't load.

**Checked,** in pictures: every kind of HUD above, under real fire on 6_2 till the player dies; low health, papers, a gun change, a hint, subtitles in play and in a scene; the main menu, Mission Log, new game, difficulty, controls, saving, briefings, Day/Night, loadout, pause, photo mode and the evaluation; every stage with `smoke.py --draw-check`; the native tests. Off, a briefing's pages are the same byte for byte, and 3_1's views as near to the old build's as before.

**A trap:** the blinking ring takes a second, so a picture a second shows it always there or never.

## N3: the old health (2026-12-30)

`game/player/RegenHealth.cpp`, single player only.

- **Nothing comes back by itself,** and the red screen edges are gone: `RegenOn()` says no.
- **The packs are the disc's again:** the 320 placed ones, and what soldiers and 3_1's crates drop. The game's own code for them was never touched.
- **Between stages,** the disc's rule: all of it on Easy, at least half on Medium, what he had on Hard. Without the mode, a stage is now saved as finished with full health, as it would have come back, so a campaign that goes on in the mode doesn't begin nearly dead (`NativeFinishHealth`). Older saves keep what they have.
- **After dying at a checkpoint,** the same rule (`NativeHealthAtCheckpoint`), or one reached nearly dead would have him so every time. A quick load is exact.
- **Ammo crates stand where packs lay.** One that would be in a crate, or half, is laid on the floor beside it: before it, at an end or behind, where there's floor and nothing in the way, the disc's own props included (`crates::MakeRoomFor`). It's 16 packs in 11 stages.
- **Words:** the disc's on the difficulty screen; the launcher's for Unfair AI and the mode.

**Checked,** headless:

- **318 of the 320 packs** appear in their stages (`FRONTLINE_HEALTH_PACKS=2`). The other two, in 2_2, wait for something to be broken.
- **Taking one:** 50 more from a large one; none is taken at full health; a dropped one gives its 10.
- **Dying** at a checkpoint reached with 10: 100, 50 and 10 by difficulty. Quick loading. Beginning 1_2 through the menus after finishing 1_1 with 20: 50 on Medium, 20 on Hard.
- **The moved packs,** in pictures.
- **Every stage** with `smoke.py --rewind` and with `--draw-check`; without the mode, health comes back and there are no packs, as before.

**`FRONTLINE_HEALTH_PACKS=<s>`** makes every placed pack appear at that time. Otherwise they come group by group, as the player crosses areas and scripts open them, so standing where one lies shows nothing.

## N4: the sound (2026-12-30)

`platform/src/sound/crunch.{h,cpp}`: a stage each voice goes through in the mixer, in place of the one step from its own rate to the output's.

1. **Down** to 11,025 Hz for effects and speech, 18,900 Hz for streams: music, long dialogue and films.
2. **Through the PS1's compression** (SPU-ADPCM), 28 samples at a time: 4 bits each, by the best of its five filters. That's the grit.
3. **Up** to the output's rate with its interpolation, four samples under a bell curve. It matches the console's table to within a hundredth.

- **Before the walls, the distance and the room,** so those still do what they did, to the crunched sound.
- **A sound starts as soon as before.** It's read up to 2.5 ms ahead, so it ends a few milliseconds later, once all of it has been heard.
- **The limiter stays,** so big fights don't tear.
- **Always stereo.**
- **Quick saves carry it,** with the rest of each voice.
- **`FRONTLINE_1999_RATES=11025,18900`** tries other rates without a build.

**Checked:**

- **`frontline_mixertest`,** plain and under the Thread Sanitizer: every block against the format written out, the interpolation against the console's table, pitch and loudness at six output rates, loops, pauses, streams that run dry, ends without a click, going back to a quick save. 64 voices cost what they did.
- **Without the mode** the mixer gives what it gave before, bit for bit (24,000 random commands at three rates).
- **Recordings** (`build/1999-sound`, not in git) of a fight in 5_4, 3_1, the menus and the intro film: as loud as without the mode to within 1 dB, nothing clipped, next to nothing above 8 kHz.
- **Stereo** where six speakers are offered.
- **Every stage** with `smoke.py --rewind` and `--draw-check`.

## N5: docs and full checks (2026-12-30)

All native tests, the sound's under the Thread Sanitizer too, and every stage with `smoke.py --rewind` and `--draw-check`, each with the mode on and off.

## Limits

- **How hard it is** hasn't been played. The enemies are today's, not the disc's.
- **macOS only for now:** the other apps' setup screens have no switch for it.
- **Split screen** puts corners on halves of a line, since each view has half of them.
- **Brick walls up close** bend into a herringbone, as in the approved pictures.
