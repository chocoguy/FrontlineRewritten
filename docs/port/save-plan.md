# E3: the new save system

Hand-maintained. Plan approved 2026-12-22. The memory card goes; saves become readable, versioned files with an autosave, our own Save and Load screens, and a place for level state that checkpoints (GP15) will use.

## The user's decisions (2026-12-22)

- **Old memory card saves aren't converted.** The `Memory Card A` folder is ignored, not deleted.
- **Autosave plus as many named manual saves as wanted.**
- **New in-game Save and Load screens,** text and glyphs only, drawn through a small layer CoreText (GR8) can take over.
- **Checkpoints survive quitting, quick saves (GP1) don't:** those are a memory copy, gone on leaving the level.
- **E3 proves the level part with the player only.** Enemies, doors and scripts are GP15's and GP1's.
- With the plan: options are shared by all saves, and the first autosave after New Game or Load keeps the one it replaces ("Previous autosave").

## Steps

| Step | What | State |
|---|---|---|
| E3.0 | Trace the disc's save and load flow; a switch that finishes a stage | done 2026-12-22 |
| E3.1 | The store and its test | done 2026-12-22 |
| E3.2 | Campaign and settings, autosave, boot loads it | done 2026-12-22, tried by the user |
| E3.3 | The Save and Load screens | built 2026-12-22, for the user to try |
| E3.4 | The memory card deleted | |
| E3.5 | The level-state proof | |
| E3.6 | Docs, iOS and tvOS sources, full checks | |

The user commits after each step.

## E3.0: how the disc's menus save and load (2026-12-22)

Traced with `FRONTLINE_MENU_TRACE=1` through the routes below, with an empty card and with one save on it. Not traced: where the disc goes once its "Exit without saving?" is confirmed. Ours goes back to the screen it was opened from, which E3.3 has to try out.

**Screens stay loaded.** A menu opens another with "load, then activate", and doesn't unload itself. Loading one that's already there does nothing. So going back is only activating the earlier screen, which runs its activate handler again and refreshes it.

| Opened from | By | After it worked |
|---|---|---|
| Mission Log (38) | SAVE GAME → `Save_MEM_Main` (17) | Main menu (0) activated |
| Mission Log (38) | LOAD GAME → `Load_MEM_Main` (16) | Main menu (0) activated |
| After a stage, `SaveContinueReplay` (15) | Save → `Save_MEM_Main` (17) | Main menu (0), loaded first: it isn't there after a stage |

What that means for our screens (E3.3):
- Catch the load of 16 and 17. The "activate" after it finds no screen and does nothing.
- **Saved or loaded:** load the main menu if it isn't there, then activate it, as the disc does.
- **Cancelled:** activate the screen that opened ours.
- `Save_MEM_Main` also loads `Save_Main` (6), the codename typewriter, as it opens. Nothing else does, so it goes unused.

**Where results are counted.** After a finished stage the performance screen (14) asks for the level's stats once (message `0xA0`, `GetLevelStats`): that adds the stars, medals and career totals. D-Day's first stage goes straight to screen 15 without it. So the autosave runs on return to the shell, and again after `0xA0`.

**Play depends on the save.** With a game under way (`field_0x254`, message `0x1AE`), Play on the main menu goes straight to the next stage's journal instead of the Mission Log. It's part of the campaign and has to be saved.

## E3.1: the store (2026-12-22)

`sdk/frontline/save.h` is what the game uses, `platform/src/save.mm` keeps the files, `tests/savetest` checks them. The game doesn't call it until E3.2, so nothing saves differently yet.

**A section is described once.** One function names each value with its fallback and range, and both writes and reads it. What's missing, of another type or out of range becomes the fallback; the rest of the file still counts. The first such value is logged.

**Files** in the folder the app gives (`SetSaveFolder`; `FRONTLINE_SAVES` overrides it; none, and nothing is saved):

| File | What |
|---|---|
| `autosave.json`, `autosave-previous.json` | The game's own. The first autosave after `CampaignChanged` moves the old one to previous |
| `save-<8 hex digits>.json` | Manual saves. The name is inside |
| `settings.json` | The options |
| `<file>.bak` | The version before, read if the file is damaged or gone |

- **Writing:** a temporary file, flushed to the disk (`F_FULLFSYNC`), then swapped with the old one in one step (`RENAME_SWAP`), so there's never a moment without a whole file. A damaged file never takes the `.bak`'s place.
- **A newer version's files** are listed but not read. The player can't save over one; before its own saves the game moves it aside (as a manual save, or `settings-newer.json`).
- **Disk work runs aside** (`os::RunAside`), so sound goes on. The fields run on the game's thread.
- **"The campaign changed"** is the platform's to remember, because the reboot between levels clears the game's memory. It's forgotten on quitting, which is right: the autosave is then still the campaign that loads.

**Checked:** `frontline_savetest`, 222 checks: round trips, 20 kinds of unusable value, six kinds of damage, newer versions, rotation, a folder that can't be written, ids that try to leave the folder, and 60 kills in the middle of writing (none lost a save). Four deliberate bugs in a copy of the store each made it fail. A full disk isn't tested.

## E3.2: autosave and options (2026-12-22)

`game/core/SaveGame.cpp` describes both sections and decides when they're written. The Mac app keeps saves in `Application Support/Frontline Rewritten/Saves`.

**What the player notices**
- No memory card messages at startup, which is about four seconds shorter.
- A finished stage saves itself, and starting the game goes on from there.
- Options are the game's, whichever save is loaded: audio, subtitles, controls, multiplayer setup. New Game leaves them alone.
- If an autosave can't be written or read, a line says so at the top of the menu for six seconds.

**When it's written**
- The return to the shell and the results screen (`0xA0`) ask in the same frame, so one autosave covers both. D-Day's first stage has no results screen, and saves on the return.
- Options are compared with the file whenever the menu changes screens, and before a level loads. The file is only written if something changed.
- **A stage started by a warp** (the level editor's Apply, `FRONTLINE_WARP`) doesn't autosave, so trying out a level can't replace the campaign. It ends when a mission is started from the menus. With `FRONTLINE_SAVES` set, for tests, it saves all the same.

**Not in a save, on purpose:** the last stage's own results, who's playing in split screen, match results, and what the menus work out again (accuracy, best weapon). The language isn't either: the disc is English, and loading always set it back.

**Changed from the original:** New Game also clears what was carried out of each stage, which the original kept from the old campaign.

**Also fixed:** Exit Game (iPhone, iPad, Apple TV) didn't know the main menu while it showed Next Mission, which it now nearly always does (`game/entry/ExitGame.cpp`).

**Checked,** headless:
- Every byte of the original's save block comes back or is on the list of what isn't saved, with ordinary progress and with a save where every value was changed.
- Four shots in the first of two stages are four in the records after both.
- New Game, then a finished stage: the old campaign is `autosave-previous.json`, the options as they were.
- Options changed in the menu are in the file on leaving the screen, and a card load leaves the file alone.
- A damaged autosave, and a folder that can't be written: the notice shows, and the game goes on.
- Exit Game and starting again reads the saves again.
- `tools/smoke.py`, all 19 stages for 25 s and the menus; `frontline_savetest`, `ostest`, `datacheck`.

**Open:** passwords and bonuses turned on in Options are part of the campaign, so they're saved with the next finished stage, not at once.

## E3.3: the Save and Load screens (2026-12-22)

`game/ui/SaveScreens.cpp` is what they do, `game/ui/TextScreen.cpp` how text gets on the screen. The disc's memory card screens never open any more, so saves on the old card can't be loaded.

- **Load** lists the autosave, the previous one, then manual saves, newest first, with the next stage, the difficulty and the date in the player's own format.
- **Save** lists the manual ones under "New save". The name starts as the stage's title, or as it was when saving over one, which is also how to rename.
- **Names,** up to 32 characters, are typed on the Mac and picked from letters with a controller, whichever was used last.
- **Deleting and saving over** ask first, starting on No.
- **A damaged save or a newer version's** is listed, and says why it won't load.
- After saving or loading comes the main menu with a line saying which, as on the disc. It stays on Play, as the disc's did; Next Mission is one to the right.
- Loading the autosave itself isn't a change of campaign, so it doesn't push out the previous one.

**How it hooks in:** `UISInternalLoadScreen` asks `savescreens::Take` first. While ours is open the shell updates and draws it instead of the menus, which wait. Going back activates the menu it came from.

**The disc's own text:** leaving for the War Room after a stage asked "Continue without saving?". It says "Are you sure?" now (`savescreens::Reword`).

**For GR8 (CoreText):** a screen fills a `TextScreen` with styled lines and button glyphs in the update, and drawing hands them to a `TextPainter`: `LineHeight`, `Measure`, `Draw`, `DrawGlyph`. Today's painter uses three of the disc's Garamond fonts and its button icons. A CoreText painter replaces that one class. Text is Latin-1, which those fonts cover in full.

**Typing:** the game asks for text (`NativeTextEntry`), and the app then sends characters instead of its keys' actions (`GameView.type`, `Input.sendKeyboardMouse`). The key that ends it isn't an action until it's let go, so Return doesn't also press A in the menu behind.

**Checked,** headless with pictures: both screens from both menus, saving new and over, both ways to name, Esc and B at each point, deleting, loading each kind of save, 44 saves, an empty list, a folder that can't be written, and finishing a stage after loading the autosave (the previous one stays) and a manual save (the old autosave becomes it). All 19 stages, `savetest`, `datacheck`, `ostest`.

**Not checked:** real keys in the Mac app. Headless types straight into the game.

## Switches (development)

| Switch | What it does |
|---|---|
| `FRONTLINE_MENU_TRACE=1` | Logs the screens menu scripts load, activate and unload, and the messages they send the game with its answers (`game/ui/studio/MenuTrace.h`) |
| `FRONTLINE_SAVES=<folder>` | Where saves go, instead of the app's folder. Headless has none without it |
| `FRONTLINE_SAVE_CHECK=1` | After each autosave, reads it back and names every byte of progress and options that didn't come back |
| `FRONTLINE_FINISH_AFTER=<seconds>` | Finishes each single player stage after that much play, as its script would |

With `FRONTLINE_WARP=1_1:easy FRONTLINE_FINISH_AFTER=2` the performance screen is up in about 6 s; START at 10 s opens the Save, Continue, Replay menu.
