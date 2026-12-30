# The HUD's pictures

Our own pictures for the ammo counter, and the game's logo. They stand in for the disc's of the same
names (`fakeID` is the ID papers).

- `src/`: the originals, as drawn.
- The PNGs beside this file: what the game reads. `swift tools/hud/clean.swift` makes them from `src/`:
  it peels off the pale fringe, cuts away what's empty and makes them at most 512 pixels (the logo 1024).
- `overrides.json`: which of the disc's textures each stands for. The game fits a picture into its texture's
  place without stretching it. The loadout screen asks for them by their `texture` names.

- `sun.png` and `moon.png` are the time of day screen's, and stand in for nothing of the disc's:
  `swift tools/hud/times.swift` draws them.

To change one of the others, replace the file in `src/` and run the tool. How deep it peels each picture is at its top.
