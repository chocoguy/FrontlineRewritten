# The menu system (ME0 to ME4): analysis

> **Superseded the same day:** the 3D scene was dropped. The old 4:3 menus and their scripts stay, with new text, art, HUD, briefings and a controls screen: [menu-plan.md](menu-plan.md) and [0016](../architecture/0016-text.md). What follows is the record of how the old menus work, which still holds; its "keep, replace, drop" was for the 3D scene.

Written 2026-12-24, before anything was built. The question was what to replace and what to keep, now that the new menu will be a 3D scene with new models that look as close as possible to the original.

**The user's decisions so far:** a 3D rendered scene; new assets, close to the original's looks; none of the old menu textures, except the loading screens, victory screens and briefing slides.

## In short

- **Keep** the three places, the objects and how they react, the sounds and music, the paper look of the pages, and the rules in C++ (progress, stars, medals, saves).
- **Replace** the script system that runs the menus, every painted background and label, the disc's fonts, the GameCube controller screens, and the blocking slide show.
- **Drop** what nobody can reach or what does nothing: the gallery screen as it is, the reward screen, the codename screen, the memory card screens and the attract timer.

## What there is

| | |
|---|---|
| Shell screens | 43 scripts, 1 MB (`shell.viv`), 17 of them journals. Two more run in levels: the pause menu and D-Day's opening |
| Pictures | 430 files, 427 different, all compressed (CMPR). Full screens are 640 x 448 |
| Fonts | 15 in the shell; each level brings its own for the HUD |
| The runtime | `game/ui/studio/`, 4,600 lines, and `ControllerConfig.cpp`, 710 |
| Messages from scripts to the game | 83 handled in `game/ui/GameMessage.cpp` |
| Sounds | 29 different numbers, sent as message `0x212`; `ShellBnk.abk`, and the music in `Shell1.asf` |

The shell is always 4:3: widescreen is set after a level's loading screen (`game/core/Main.cpp`). It does render at the chosen resolution, so it's the paintings that are soft, not the picture.

## The places

The menu is one building, seen from fixed cameras. That's what makes it feel like somewhere.

| Place | Seen in | What's there |
|---|---|---|
| **The war room desk** | Main menu, Personal Records | Map of Europe, OSS folder, wooden case, film cans, headphones, toy soldiers, pistol, pencil, the sign that names the choice |
| **The radio table** | Options | Enigma machine, speaker, four panels of radio gear, papers and a notebook, a wall map with notes pinned to it |
| **The projector table** | Gallery, **which nothing opens** | Projector, box, open film cans, desk lamp, green telephone |
| **The briefing wall** | Behind every briefing slide | The slides hang in a frame on a green wall, with a green lamp and a red telephone |

Personal Records isn't a new place: the camera moves to the case, and the sign and the film can are still at the edges.

**The projector table is a find.** It's a finished painting no player has seen on this disc. It suits Credits, which is only a slide show opened from the film can, and briefings, which could be projected.

## How the objects react

| Choice | Object | What it does | Pictures |
|---|---|---|---|
| Play | Folder | Opens, its shadow moving across the desk | 4 |
| Next Mission | Pistol | Its slide racks back and forth. Only there with a game under way | 7 |
| Personal Records | Case | Lid lifts | 7 |
| Credits | Film can | Lid comes off | 6 |
| Options | Headphones | Turn pale, as if lit | 4 |
| Multiplayer | Toy soldiers | Change pose and turn pale | 4 |

Each plays a sound of its own. On the radio table the objects only light up, and the sign cross-fades to the new name. The main menu's script also has a 30-picture smoke loop in the top left corner; I couldn't make it out in the pictures.

## Screen by screen

| Screen | Verdict | In the new menu |
|---|---|---|
| Main menu | **Remake** | The desk in 3D. Same objects, same order, same sounds |
| Mission Log | **Remake** | A page in the folder: missions with their ribbons, stages with their stars, what each star takes. Room for loadouts (ME6) and day or night (ME7) |
| Journals (17) | **Remake** | Pages with real text from `content/text/briefings.json`, and new pictures. D-Day has none |
| Briefing slides | **Keep the photos and voice, replace the player** | On the projector. Crop the photo out of its painted wall |
| Difficulty | **Remake, new words** | A page. What it says about healing is wrong now (below) |
| Choose controller, layouts, custom layout | **Replace with one** | A controls screen with the device in use. No GameCube controller |
| Controller options | **Merge** | Into settings: invert, crosshair, grenade cooking, rumble |
| Audio, Subtitles | **Merge** | Into settings. Stereo, surround and mono still work, but shouldn't say Dolby |
| Options | **Remake** | The radio table, as the way into settings, passwords and bonuses |
| Passwords | **Keep the idea** | The Enigma, typed on the keyboard too. It's the only way to get the bonuses |
| Bonus | **Remake** | A page, beside the app's mods, which are the same sort of thing |
| Personal Records, medals | **Remake** | The case, with medals in relief. Empty places stay visible |
| Career stats | **Remake** | A page in the case |
| Performance evaluation | **Remake** | A page, straight after the victory screen |
| Save, Continue, Replay, War Room | **Merge** | Buttons on the evaluation. "Save" matters less since autosave |
| Save and Load | **Keep, restyle** | Ours already (`SaveScreens.cpp`), but on black. They need the page look |
| Multiplayer setup, map and weapon set, battle report | **Remake last** | The biggest script (168 KB, 269 controls), and per player in split screen |
| Pause menu | **Replace** | Same words and checkboxes. Add restart stage, last checkpoint and settings |
| D-Day's opening | **Replace the player, keep the poem** | Same timing. It holds the level still and starts its sound |
| Loading screens | **Keep the painting** | Crop it (about 640 x 245), then our title and bar |
| Victory and return screens | **Keep** | 512 x 256, with words painted in. Where those overlap the art, retouch or leave them |
| Credits | **Keep the slides** | On the projector |
| Gallery | **Drop the screen, keep the place** | Its films aren't on the disc |
| Reward movie | **Drop** | Only opens the evaluation |
| Codename typewriter, memory card screens | **Drop** | Never open since E3 |
| `start.gsh` | **Drop** | Says "Licensed by Nintendo" |

**Two paintings on the disc are never used:** `defeat.gsh` ("Honor the Fallen, Mission failed") and `final.gsh` ("Victory! Let's bring 'em home"). The program names neither. The second would suit the end of the last mission.

## What the new menu must still do

The scripts hold rules, not just pictures. These were traced in runs or read in the code.

1. **Ask for a stage's results once** (`GetLevelStats`, message `0xA0`). Asking adds the stars, medals and career totals, and asks for the autosave.
2. **Pick the first screen after a level.** `ShellInit` does it by why the level ended:

   | Ended by | Opens |
   |---|---|
   | Finishing a stage | Evaluation, then Save/Continue/Replay |
   | Finishing a mission's last stage | Reward (nothing), then the same |
   | Finishing D-Day's first stage | Save/Continue/Replay. It gets three stars and no evaluation |
   | Quitting | Save/Continue/Replay |
   | Multiplayer | Battle report |

3. **Start a mission** as `0x82` does: mission and stage, multiplayer off, difficulty and controls marked as chosen, which controller plays. Then turn the shell off (`0`). `main()` already does this for warps, and is the model to copy.
4. **Reset for New Game** (`0x154`) and tell the save system (`CampaignChanged`).
5. **Keep `CShellMenu`'s 0x18E0-byte block.** It carries progress across the reboot between levels.
6. **Set the difficulty through `Set_currentDifficulty`:** Easy also turns the crosshair on.
7. **D-Day's opening** sends `4` (start the sound), `0x29A` (fade) and `3` (done). The HUD and input wait on that state (`Pause::field_0x88`).
8. **Pausing** stops music and sound and remembers which controller paused. The HUD, input, regenerating health and quick save all ask `bIsGamePaused`. F4 works while paused, so loading has to close the pause menu.
9. **Pause-screen codes:** two button sequences (bullet shield, invincible).
10. **Exit Game** watches for the old main menu (`game/entry/ExitGame.cpp`).

## Already wrong or dead

- **Difficulty** says Easy "heals fully between levels" and Hard has "no healing". Since regenerating health every stage starts full.
- **The gold star** asks for 75% health at the end. With regenerating health that means waiting a moment.
- **Buttons are mapped twice:** the app maps a pad to GameCube buttons, then the game's layout maps those to actions. So the old controller screens can't show what a real pad does.
- **Nothing reads the attract timer** that several messages reset.
- **`PlayGalleryMovie`** names films the disc doesn't have. It holds three: logo, title and intro.
- **Seventeen messages** the scripts send get no answer, most of them the memory card's.

## Drawing it in 3D

The scene API (`sdk/frontline/scene.h`) doesn't need a level, so the shell can use it. What's missing:

| Need | Today |
|---|---|
| **Models that stand by themselves** | Ours hang on a disc gun's skeleton: joints by name, within 2 m, 16 pieces, 65,536 vertices (`platform/src/model_file.h`) |
| **The painted light** | Three directional lights an object; point lights only with corrected lighting on. A material is one color or one picture |
| **Shadows from what moves** | None but the blobs under characters. The renderer can make the depth a shadow map needs, but nothing uses it (GR4) |
| **A camera and widescreen** | The shell has neither |
| **Sharp text** | The disc's fonts. CoreText already draws the key icons (`platform/src/key_icons.mm`) |

**Recommended: bake the light.** The originals look like rendered stills with one warm lamp. Light and shadows worked out in Blender and stored in the textures get closest to that, and cost almost nothing to draw on a phone. Only what moves needs live light: the folder, the lids, and the choice being lit.

- **Match the camera first.** Put the original picture behind the Blender camera and line up the desk's edges. At 4:3 the new scene should sit on top of the old one.
- **Widescreen shows more room,** not a crop: the height stays and the sides are new. The painting has nothing there, so we invent it.
- **Light the choice instead of turning it to glass.** The pale look was a second picture faded in.
- **Move the camera between places,** quickly, and let a button press skip it. The original cut.
- **Pages end up flat and facing the camera,** so text is drawn over them at the display's own resolution, not bent onto a model.
- **Settings are a plain panel** with the radio table out of focus behind. There are too many for dials.

## The models

| Place | Easy: boxes, sheets, cylinders | Hard: needs a modeller |
|---|---|---|
| Desk | Desk, wall, map, folder and pages, case, film cans, sign, pencil, game logo | Headphones and cord, toy soldiers in two poses, pistol, ten medals |
| Radio table | Table, wall map, notes, panels, speaker, papers | Enigma |
| Projector | Table, wall, box, cans, frame | Projector, telephones, lamp |

- **The easy ones can be scripted,** as the carrot rifle was. Blender isn't installed on this Mac.
- **The disc has a desk, chairs and a Colt,** made for 2002. They'd do as stand-ins.
- **Nothing painted may come from the disc** if the files go in the public repo: the map, OSS stamp, Patterson's photo and medals have to be drawn again, or read from the player's disc as it runs.

## A possible order

Each step leaves a working game. The old menu stays behind a development switch until the last.

| Step | What |
|---|---|
| M0 | Text and interface layer at display resolution (ME0): focus, Back, controller, mouse, keys, touch |
| M1 | Pause menu, and one settings list. The first real use of M0 |
| M2 | Controls screen, in place of the four GameCube ones |
| M3 | Models that stand by themselves, the camera, widescreen in the shell; a grey-box desk matched to the original |
| M4 | The desk finished: main menu, folder, Mission Log, journals, difficulty |
| M5 | Results, victory, loading, briefings on the projector, credits |
| M6 | The case (records, medals) and the radio table (passwords, bonuses) |
| M7 | Multiplayer; D-Day's opening; then the old system goes |

The HUD (ME2) and hints (ME4) can use M0's layer from then on. M3's grey box is the moment to judge the idea, before any detailed model is made.

## To decide

1. **Multiplayer:** hidden in the first version, or on the old screens until M7?
2. **Patterson's photo, the map and the medals:** drawn again, or read from the player's disc?
3. **The logo on the desk:** the original's, or Frontline Rewritten's?
4. **Who makes the hard models?**

## How this was checked

- **Scripts:** all 43 taken apart (controls, pictures, strings, messages, links), and the interpreter read.
- **Runs:** headless, release build, with pictures or message logs. Seen: nearly every single-player screen, the multiplayer join screen, pause, D-Day's opening, finishing 1_1, 1_4, 5_4 and 6_2, and quitting 1_1.
- **Not seen running:** the multiplayer map and weapon set screen, the battle report, the layout picker in Options and its custom layouts, Load, 16 of the 17 journals, finishing D-Day's first stage (read in the code), dying, and the menus on iPhone and Apple TV.
- **Not measured:** what the scene will cost to draw.
- **Links between screens** come from numbers in the code, so a screen opened some other way could be missed. That Gallery is never opened rests on this, and on no run opening it.
