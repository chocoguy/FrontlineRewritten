# Menus, HUD and text (GR8, ME0 to ME4)

Hand-maintained. Plan approved and complete 2026-12-24. How it works, and what to know for new code, is in [0016](../architecture/0016-text.md). The old 4:3 menus and their scripts stay, with sharp text on top, the user's own art, a new HUD and text-only briefings. What the old menus do is in [menu-analysis.md](menu-analysis.md); its 3D scene was dropped.

## The user's decisions (2026-12-24)

- **Menus stay 4:3,** run by the disc's scripts. No upscaling of the loading, victory and return screens or the briefing slides.
- **EB Garamond through CoreText** for all real text. Painted labels stay, but for D-Day's poem.
- **The user's pictures** for the ammo icons, and their logo. The first "Loading" screen is black.
- **One controls screen** in place of the GameCube controller's, with rebinding in the game and the switches (Invert-Y, Grenade Cook, and by default Crosshair and Vibration).
- **Briefings are text only,** on the plain canvas (`Difficulty_master`).
- **No compass in single player.** It's only in 1999 mode (P2), at the top left ([0024](../architecture/0024-1999-mode.md)). Multiplayer keeps it.
- **Subtitles** at the bottom left: ">" before each message, about 76 characters a line, four lines.

The mockups are in `build/menu-mockups` (not in git: they show the disc's art).

## Steps

| Step | What | State |
|---|---|---|
| UI0 | The assets | done 2026-12-24 |
| UI1 | CoreText under `CFont` | done 2026-12-24, seen by the user |
| UI2 | Our pictures in place of the disc's | done 2026-12-24 |
| UI3 | The new HUD | done 2026-12-24, for the user to see in the app |
| UI4 | Subtitles | done 2026-12-24, for the user to see in the app |
| UI5 | Briefing pages, Save and Load on the canvas | done 2026-12-24 |
| UI6 | The controls screen | done 2026-12-24, for the user to see in the app |
| UI7 | Docs and full checks | done 2026-12-24 |

The user commits after each step.

## UI0: the assets (2026-12-24)

Nothing in the game reads them yet.

- **`content/hud`:** the nine icons, named after the disc's, and the logo. `tools/hud/clean.swift` makes them from the originals in `src/`: the pale fringe off, trimmed, at most 512 pixels.
- **`content/fonts`:** EB Garamond with its license. It has every Latin-1 character. At size 100 a capital is 65 high and an "x" 40; weights go from 400 to 800.
- **Both go in the apps.** The Mac app is now signed again when pictures, models or fonts change, not only levels, speech and text.

For UI2: **the logo is 1000 x 184,** a strip where the disc's is 240 x 134. Fitted to the same width it's 44 high.

## UI1: the text (2026-12-24)

`platform/src/render/letters.mm`, called through `sdk/frontline/letters.h`. The game's side is `CFont` (`game/render/Font.cpp`), which nearly all text goes through, so no screen had to change.

- **The disc's fonts stay loaded, as rulers.** Each says how high its capitals are, where a line stands and how much room a string took. Ours is made to match, so there's no table of sizes. EB Garamond is as wide for its height as the disc's own Garamond (0.61 of a capital a letter, against 0.59 to 0.62).
- **A line that's too long** is narrowed by up to a tenth, then made smaller. One or two letters never are.
- **The typewriter fonts** (hints, objectives, subtitles, the ammo) are the ones for text over the scene: every letter in them is as wide, which is how they're told apart. Ours is 12% larger there, may take a quarter more room, and has a soft shadow if it's light.
- **Drawn on whole pixels** at the render's resolution, with quarters of a pixel between letters. Text under 26 pixels is a little bolder.
- **In the same pass as the images,** in the order they're drawn, so fades and what's over what are as before.
- **D-Day's poem** is text now too. On the disc it's seven pictures, two of them empty.
- **The disc's fonts** are still what's drawn if the font file is missing. (`FRONTLINE_FONT=disc`, to compare, went with UI6.)

**For new code:** measure with `CFont::Measure`, never with `FONT_getrecta`, which knows only the disc's font.

**Checked:**
- `frontline_datacheck`: all 1,050 strings of the menus and messages in the 12 fonts for words, which is more than the game does. 43% are narrowed and 2.5% made smaller, the most to 78% of their size.
- Pictures of the old and new text side by side: Mission Log, difficulty, bonus, career stats, medals, evaluation, what follows it, joining multiplayer, pause, a hint, the ammo and the poem; 480, 1080 and 2160 lines, 4:3 and 16:9.
- All 19 stages with `--draw-check`, quick save and load on 1_2 and 6_1, the ten native tests, and Metal's validation.

**Not checked:** the app's window, split screen in play, subtitles (UI4 replaces them), and iPhone and Apple TV.

## UI2: our art (2026-12-24)

`content/hud/overrides.json` says which of the disc's textures each picture in `content/hud` stands for, by content key. One entry covers all 27 copies of an ammo icon. It's beside the pictures, not in `content/textures` as planned: the app's `textures` folder is where shipped replacements would go.

- **Always on,** and looked up before any replacement (`PictureFor`, `platform/src/render/replace.mm`). F2, `FRONTLINE_TEXTURES=off` and a missing texture dump don't change them.
- **Fitted, not stretched.** `Fit` puts a picture in the middle of a clear one with the shape its texture has on the screen, so no drawing code had to change. The logo is as wide as the old one and a third as high.
- **Left as the disc has them,** even if a replacement exists (`StaysAsItIs`): the loading screens and their bar, the victory and return screens, and the briefings' slides.
- **The start is black.** The picture that said "Loading" came before the EA logo (`CShellMenu::ShellInit`).
- The title film still shows the old logo: it's a film, not a texture.

**To add a picture:** put it in `content/hud/src`, run `tools/hud/clean.swift`, and copy the texture's `hash`, `format`, `width` and `height` from `build/textures/index.json` into an entry.

**Checked:** all nine icons over five stages and the logo at 480, 1080 and 2160 lines, with replacements off; plain red replacements for the loading, victory, return and slide pictures, which were turned away, and one for the logo, which ours beat; the first four seconds frame by frame; all 19 stages with `--draw-check`; quick save and load on 1_2 and 6_1; the ten native tests; Metal's validation.

**Not checked:** the app's window, split screen, iPhone and Apple TV.

## UI3: the new HUD (2026-12-24)

Single player only, in `game/ui/UserInterface.cpp`. Places and sizes were measured on the mockups. In 16:9 the game's grid is 800 x 448, two of a mockup's pixels a unit. The HUD goes out to 16:9's edges and no further.

- **Ammo** (`DrawAmmo`): `7 / 35`, or `7 + 1 / 35` with more in the gun than its magazine holds (`NativeClipSize`). Grenades show one number, the ID papers none. A round that's chambered while the magazine isn't full isn't told apart: the game keeps one count.
- **The picture** is at the far right, 37.5 units high by what's seen of it (`NativePictureSeen`), and the text ends just left of it.
- **The weapon's name** is on the line above, and fades as before.
- **The stamp** (`UpdateXFilesText`, `DrawXFilesText`): place, "2LT Patterson", time. It types and fades at the old speed. In a scene it's just over the lower black bar. The 17 dates in their new form are in `content/text/strings.json`.
- **No compass or health ring.** Its setting is gone from the Mac and iPhone apps, and so is `FRONTLINE_COMPASS`. The drawing stays, for 1999 mode. Hits always show as arcs, low health as the red edge, and a controller still rumbles at low health.
- **Text with a place of its own:** `CFont::SetSize`, `DrawOn` and `DrawEndingAt`, for UI4 to use too.
- **The console's pixels are square:** its 448 lines are the middle of 480. UI2's pictures and the hit arcs were made for narrower ones, and came out 7% too wide. Both are put right. `GrenadeIndicator.cpp`, which is parked, still has it.

**Checked:** the stamp and the ammo against the mockups (within a pixel or two at 1600 x 900); every ammo picture, in 16:9 and 4:3; a chambered round; the longest name; a stamp in a scene (4_1); hits from four sides; the disc's font; all 19 stages with `--draw-check`; quick save and load on 1_2 and 4_1; the ten native tests; Metal's validation.

**Not checked:** the app's window, mounted guns, iPhone and Apple TV, and multiplayer in play. A match needs two controllers; its drawing is as it was, less the single player branches.

## UI4: subtitles (2026-12-24)

`game/ui/SubtitleLog.cpp`, for single player, in place of the queue in `UserMessages.cpp` that cut lines at 25 characters. (The disc has no subtitles in the multiplayer levels.) `PopUpMessageHandler` no longer has any; its hints and objectives are as they were.

- **In play:** a log at the bottom left. Each message starts with ">", wraps at 352 units (about 76 characters) and shows whole. The newest is at the bottom. An older one that no longer fits in four lines is taken down. A soft shadow, no dark band. The left edge is the stamp's, 5 units further in than the mockup's, so a screen's round corner doesn't cut it.
- **In scenes:** in the lower black bar at the stamp's size, lines starting at the same place, the widest in the middle. Two sentences get a line each if both fit. Three lines at most, and a longer message is made smaller.
- **Over the stamp:** in play they sit above it while it shows, then slide down.
- **Time:** 5 seconds, or 0.06 a letter if that's longer (as before: 1.5 for each of the old lines). No sooner gone than the one above.
- **Always white,** as they were: the disc gives each a color, but the game never drew it.
- **Wrapped in Update, not as they come:** a sound brings them, which is no time to measure text. The log is plain game memory, so quick load brings it back.

`FRONTLINE_SUBTITLE_TEST="1:One.|5:Two."` shows lines of your own, seconds into the stage.

**Checked:** against both mockups (within a pixel or two, but for the left edge); the disc's longest line (235 letters) in play and in a scene; four lines in quick succession; one during the stamp; the scenes of 4_1 and 5_4, and the change from scene to play; 480 and 1080 lines, 4:3 and 16:9; all 19 stages with `--draw-check`; quick save and load on 1_2, 4_1 and 5_4 with subtitles showing; the native tests; Metal's validation.

`ostest` failed once beside three running games ("state 1" in `TestCancelAndRecreate`, which gives a thread 1 ms to start) and then passed 46 times, 20 of them with the processor busy. Nothing here touches threads.

**Not checked:** the app's window, a real firefight, iPhone and Apple TV.

## UI5: the briefing pages (2026-12-24)

- **One hook for our own screens:** `game/ui/OwnScreens.*`. A menu script loads a screen by its number, and `Take` opens ours instead. Save and Load and the journals use it; UI6's controls screen will. To add one: a `Screen` of five functions, in `kScreens`.
- **The journals** (`game/ui/JournalScreen.*`) take over screens 19 to 34 and 36. The disc's 17 scripts were the same but for their mission and pages, and ours does what they did: A or right for the next page, B or left back, B on the first to the main menu, A on the last or Start on any to begin (`0x82`, then `0`).
- **Text** in `content/text/briefings.json`, word for word the user's `MissionBriefings.json`, which is gone (it's in git). A stage it has nothing for shows the disc's journal.
- **Size:** the mockup's (22.4 units, the stamp's). A briefing with a long page is smaller on all its pages, so the size never changes while paging: 5_3 is the smallest. A last line of one word is avoided by narrowing the page a little.
- **Paper** (`Difficulty_master`) behind every text screen (`TextScreen.cpp`), in dark ink. Save and Load moved in from the edges, with five saves at once instead of six, as the bank note covers the corner.
- **The difficulty page** no longer says that health heals between levels, or doesn't: it comes back by itself, slower on Normal and slowest on Hard (`savescreens::Reword`).
- **Evaluation and what follows it** were looked at again and needed nothing.

**Checked:** most of the 50 pages by eye (not all of 1_1, 2_1, 3_1 and 4_1, which open with the film; the size is worked out so that every page fits); the journals through to their own missions; back, exit and again; from the main menu, the Mission Log and after the briefing film; Save, Load, delete, the letter grid and typing a name; all 19 stages with `--draw-check`; the ten native tests; Metal's validation.

**Not checked:** the app's window, New Game all the way (UI6 changes it), iPhone and Apple TV.

### The text's slips (2026-12-24)

Corrected at the user's word: spelling ("Gotah", "be be assigned", "Kleveburg, France"), full stops and dashes lost from the disc's text, and capitals. **The stamps follow the briefings' dates**, not the disc's: September 17 for mission 2, September 20 for 3_2 and 3_3, September 24 for mission 5 (`content/text/strings.json`). A date changed in a briefing has to be changed there too.

## UI6: the controls screen (2026-12-24)

`game/ui/ControlsScreen.*`, from "Controller" in Options, in place of the GameCube controller's three screens.

- **Rows:** every control with two places for a key or button, for the device used last; then Invert-Y, Crosshair, Vibration, Grenade Cook, and Reset (picked twice). A or Return takes the next press, X clears. A press that belongs to another control is taken from it, and the screen says so.
- **Giving up:** Esc on the keyboard. A controller's every button can be bound, so there it's 5 seconds without a press.
- **One set of bindings,** the app's (`Bindings.swift`, `PadBindings.swift`), as in the Settings window. `apps/macos/Sources/ControlsLink.swift` hands them over and does what the screen asks, through `sdk/frontline/controls.h` and `platform/src/controls.cpp`.
- **In the menus a controller's buttons are always the standard ones** (`Controllers.swift`), so rebinding can't lock anyone out of them. Before, A bound to something else was gone from the menus too.
- **Invert-Y** is the game's option for the sticks, and the app's for the mouse: the switch changes the one in use.
- **No layouts:** the game plays with its first one, and New Game doesn't ask. Someone who had another binds once.
- **Without an app that hands over bindings** (iPhone and Apple TV for now) the disc's screens and layouts are as they were, so `ControllerConfig.cpp` stays, drawing and all. Multiplayer picks its layouts as before.

**Testing:** `FRONTLINE_CONTROLS="K,ESC,F"` in a headless run is what's pressed when the screen asks, a second later each (`apps/headless/controls.cpp`); `none` brings the disc's screens. The screen: `16:RIGHT,16.7:RIGHT,17.4:RIGHT,18.5:START,20.5:RIGHT,21.3:RIGHT,22.2:START`, with `@MENU_RIGHT` and so on for the keyboard.

**Checked:** binding, giving up, a taken key, clearing, all four switches and that they're saved, reset, both devices; New Game from difficulty to D-Day; the disc's screens with no bindings; the app's own Swift code in a program with the running game (22 checks: a mouse button bound, moved, cleared and reset, Invert-Y, and the controller's rules); all 19 stages with `--draw-check`; quick save and load on 1_2 and 6_1; the ten native tests; Metal's validation.

**Not checked:** a real keyboard's keys and a real controller, the app's window, and iPhone and Apple TV.

## After UI6: the pause menu in widescreen (2026-12-24)

The user saw that the pause menu's dark layer stopped at the old 4:3 edges. It's a 640 x 448 picture in the disc's script, as is the black behind D-Day's poem. A script's picture that covers the 4:3 screen now covers all of a level's (`TibPolyDraw`, `game/ui/studio/PolygonControl.cpp`). Looked at in 16:9, 21:9 and 4:3, with D-Day's fade in 16:9; not in multiplayer's pause menu, which is the same script.

## UI7: docs and full checks (2026-12-24)

[0016](../architecture/0016-text.md) is the design, with what to know for new code. ROADMAP GR8 and ME0 to ME4 are marked done, ME1 as it was changed: the disc's menu screens stay.

**Checked, with everything in:** the ten native tests in the release and debug builds; the menus and all 19 stages with `--draw-check`; quick save, load, checkpoint and dying in all 19 stages with `--rewind`; Metal's validation in the menus, the controls screen, a level with subtitles and the pause menu; the debug build in 1_1, 5_2 and 6_1. Nothing failed.

**Still not tried:** multiplayer in play, and iPhone and Apple TV. From the steps above: a real controller on the controls screen, mounted guns, and subtitles in a real firefight, unless the user has.
