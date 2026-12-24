# 0007: Saves are readable files, described once

**Status:** accepted and done 2026-12-22 · **Covers:** ROADMAP E3, and the format GP15 (checkpoints) and GP1 (quick save) build on. The steps, checks and what's left for those two are in [save-plan.md](../port/save-plan.md).

## Problem

The game saved 6 KB of `CShellMenu`'s memory as it lay, into an imitated memory card. No value could be added or moved, a damaged save was lost whole, nothing saved by itself, and there was no place for anything inside a level.

## Decision

**A save is a JSON file whose sections the game describes in one function each.** The function takes an `Archive` (`sdk/frontline/save.h`), and the same code writes and reads:

```cpp
ar.Begin("campaign");
ar.Int("mission", mission, 6, 1, 6);  // fallback, then the range
ar.End();
```

- **A value that's missing, of another type or out of range becomes its fallback.** Many index arrays, and anyone can edit the file. So adding a value needs one line, and a fallback that suits older saves.
- **The version** only goes up for a change fallbacks can't cover. A newer version's file is listed, but never loaded or written over.
- **Values are named,** by what they mean and by stage ("1_2"), not by where the game keeps them.

| Section | What | Where |
|---|---|---|
| `campaign` | Progress, medals, bonuses, records | every save; `game/core/SaveGame.cpp` |
| the options | Audio, controls, subtitles, multiplayer setup, the last loadout | `settings.json`, shared by all saves; `game/core/SaveGame.cpp` |
| `level` | A level being played, so far the player's part | an autosave, developer switch only; `game/core/LevelState.cpp` |

**A level goes through a plain copy of its state,** never straight from the file into the game: capture, write, read, check, restore. A bad file can't leave a level half changed.

## The files belong to the platform

`platform/src/save.mm` keeps them, and nothing about them is in the game's memory. The reboot between levels clears that memory, and GP1's quick load will rewind it; neither may touch what's on disk.

- **Never without a whole file:** a temporary file, flushed to the disk, then swapped with the old one in one step. The one before stays as `.bak` and is read if the file is damaged.
- **The autosave** is written after each finished stage. The first one after New Game or Load keeps the one it replaces as the previous autosave.
- **No folder, no saves.** The app gives the folder; headless has none unless `FRONTLINE_SAVES` names one, so tests can't touch real saves.

## The screens

Save and Load are ours, not the disc's (`game/ui/SaveScreens.cpp`). A screen fills a `TextScreen` with lines and button glyphs in the update, and drawing hands them to a `TextPainter` ([0005](0005-update-and-drawing.md)). GR8's CoreText replaces the painter and leaves the screens alone.

## Rejected

- **Converting memory card saves:** not wanted. The old folder is left where it is.
- **Keeping the memory block, with a version:** each version would need the old layout kept in code, to read a file nobody can look into.
- **A binary format:** a save is a few KB, so there's nothing to win, and readable files made most of the tests possible.
- **Decided since (2026-12-24):** checkpoints are kept in memory only, as a copy of it ([0015](0015-rewind.md)). The `level` section stays a developer's proof, for checkpoints on disk one day.
- **A level save as a copy of memory:** it's full of addresses that mean nothing in another run. Fine for GP1, which stays in the same run, not for a checkpoint.
