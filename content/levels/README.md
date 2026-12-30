# Level overlays

Rewritten's edits to the levels' placed objects, one file per stage, named by the stage's disc
folder (`6_1.json` is `DATA/6/6_1`, D-Day's first stage; folder numbers aren't the menus' mission
order). The level editor (developer builds, F1) writes them; Rewritten applies them as each stage
loads, and Classic never does.

A file can also relight its stage (fog, sky, lights, tints; the `"level"` block). A
`<stage>.night.json` or `<stage>.day.json` is the stage at the other time of day than the disc has it
at: only its light and the date it opens with, everything else being the plain file's. The menus offer
it once the stage is finished. Its sky is `"<stage>.night"` or `".day"` in `sky.json`.
`tools/time_survey.py` puts the two side by side; how it works is in
[0023](../../docs/architecture/0023-day-and-night.md).

A file can also borrow from other stages (the `"imports"` block): soldier types, props, enemy guns
(with their fire sounds) and the player's first-person guns. They load from their home stage with
its textures and sounds, even in stages that lack them. `soldier-types.json`, when present, defines
composed soldier types: a base soldier with parts (body, uniform, face, headgear, voice) from any
stage, which a stage imports by name (D-Day's Rangers, who only needed another helmet). Placed soldiers use what's imported through their kind and gun
fields. The level editor's Imports window browses the stages and edits both files; `tools/assets.py`
lists what each stage holds, what an import pulls in, and checks the types file. The design and
format are in [docs/port/imports-plan.md](../../docs/port/imports-plan.md).

`grade.json` is Rewritten's color palette (ROADMAP GR7): the color grade every stage gets with the
Color palette setting on Vivid, each stage's changes to it, and `"original"` for the stages that keep
the original picture (D-Day). Its format is in `platform/src/grade.h`; the level editor's Level
window tunes and saves it.

`sky.json` is the skies the GPU draws as stages load (ROADMAP GR9): each stage's clouds, sun or moon,
and colors. An entry can also be another stage's name, for the same sky, or `"original"`; a stage
without one keeps the disc's. The format is in `platform/src/sky_file.h`, and what each field does in
`platform/src/render/sky.h`.

`water.json` is the water the GPU draws instead of the disc's (ROADMAP GR10): for each stage that has
some, its height (or heights), which of the disc's materials it replaces, the surf meshes to leave out, and its
look. An entry can also be another stage's name, or `"original"`; a stage without one keeps the
disc's. The level editor's Level window tunes and saves the look. The format is in
`platform/src/water_file.h`, and what each field does in `platform/src/render/water.h`.

`effects.json` is the muzzle flashes and explosions the GPU draws instead of the disc's pictures (ROADMAP
GR11): which of the disc's particle effects, by name, are drawn as what, and how big, bright and thick
they are. An entry can also be another effect's name; an effect without one keeps the disc's picture.
Those standing in a level have no name, so `"picture <hash>"` is all that show that picture.
The format is in `platform/src/effects_file.h`, and what each field does in
`platform/src/render/effect_looks.h`. Its `flashes` are the guns', by weapon type: `size` in the
player's hands, `world` in anyone else's (`platform/src/render/flashes.h`). The editor's Level window changes
it all as it's drawn (**Effects**), and `tools/effects_survey.py` checks it.

`shine.json` is what mirrors its surroundings with ray tracing (ROADMAP GR1): the disc's textures don't
say what's glass or metal, so it names those that are, by their picture's hash (as in
`build/textures/index.json`). Each has a kind (glass, steel, helmet, ...) whose numbers are at the top of
the file; a number of its own goes over its kind's, and `areas` marks the panes in a picture of a wall.
The editor's Level window has it under **Reflections**. The fields are in `platform/src/shine_file.h`; how
it works is in [0018](../../docs/architecture/0018-ray-tracing.md).

`sound.json` is how loud each stage is, in dB against the disc: everything (`all`), gunshots on top
(`guns`), explosions and the scripts' distant guns (`blasts`), how much of the loudest tops is
rounded off before the limiter turns everything down (`squeeze`: more is louder and rougher, up to
12), and how much farther off enemy guns are heard (`reach`, a factor). `"default"` is for every
stage; D-Day (6_1, 6_2) has its own, much louder. It's read as a stage loads, so a restart hears a
change. The code is `platform/src/loudness.mm`.

`ranks.json` gives enemies ranks (contractor, grunt, guard, NCO, officer) with looks and guns to
match: each stage's branches, the dress of every body and uniform, the looks and gun rule of each
rank, and how ranks are handed out. `tools/ranks.py survey` shows what it gives each stage's
soldiers, `tools/ranks.py check` validates it, and `tools/ranks.py compare` checks a game log made
with `FRONTLINE_RANK_TRACE=1` against it; the rules are in that tool's help. The game reads it each
time a stage loads (`game/ai/enhanced/Ranks.cpp`). A stage's overlay can set ranks by hand in a
`"ranks"` block (format in `platform/src/overlay.h`). Its `"borrow"` block lists, per stage, the
soldier records of other stages it borrows for ranks it has no fitting look for;
`tools/ranks.py borrow --write` writes it from the rules, and `check`
fails when it's out of date (after a rule or overlay change).

`stickers.json` puts unit patches and rank insignia on uniforms: the pictures (`content/stickers`, drawn
from the SVGs in its `src` by `tools/stickers/render.swift`), where on a body each goes, which are worn
together, and who wears them by uniform, body, stage and rank. The format is in
`platform/src/stickers_file.h`. A stage's overlay can give more to single soldiers in an `"insignia"`
block (format in `platform/src/overlay.h`; the editor's Inspector, "insignia" under a soldier, edits it),
as 1_1's sergeants and 2_1's Cpl. Barnes have. `tools/stickers.py survey` shows what everyone wears, and
`tools/stickers.py check` validates it all against the disc.

`beach.json` is the men who come from the boats on D-Day (`docs/port/dday-plan.md`): how many, what
share makes it, how they rush, where they take cover and stay, the bunkers' gunners, and the landing craft. It explains each number itself.
`tools/beach_survey.py check` looks at the places, and `tools/beach_survey.py` plays the landing.

`disguise.json` is the stages that can be played through in disguise (`docs/port/disguise-plan.md`):
when those who know the player have lost him, who is left alone while he's fooled, the men who come
when he's blown, who asks for his papers, who recognizes him and what they say, the men on patrol, and what ends it. It explains each entry itself. `tools/disguise_survey.py check`
looks at it, and `tools/disguise_survey.py` plays the rules.

`guns.json` is the player's guns (ROADMAP GPM9, ME6), by weapon type: which one each enemy gun gives
(`enemyGuns`, null for none), the rounds in a dropped one (`rounds`), the most a gun has in reserve (`most`,
a quarter of it to start with), the stage a gun is borrowed from
(`donors`), and for each stage the pair it starts with (`start`, or `"story"` for the stage's own start,
with at least the rounds in `least`), the guns finishing it unlocks, and its ammo crates (`at` in the
level, `yaw` in degrees). `tools/gun_survey.py survey` shows it beside what the disc has, and
`tools/gun_survey.py check` validates it. `skip` is the records of the disc's own starting guns, which
aren't made, `borrow` the enemies' guns the stage hasn't got for the player, and `looks` the guns it has but
whose textures its pack lacks, drawn as the donor's. The game reads it in `game/weapons/Slots.cpp`,
`Loadout.cpp`, `GroundGuns.cpp` and `AmmoCrates.cpp`; how it all works is in
[weapon-slots-plan.md](../../docs/port/weapon-slots-plan.md).

A stage's overlay can also give soldiers their own voice lines in a `"speech"` block (format in
`platform/src/overlay.h`; the editor's Inspector, "own lines" under a soldier, and the Speech
window's "Give to the selected soldier" edit it). Soldiers are named as in `"ranks"`. A soldier's
lines are his alone in that stage, said when their category's moment comes (a story line, which
has no moment, as a calm mutter) whatever the stage's fit tags; "only" keeps him to them, and
"voice" pins his shouts to one of the stage's Load banks.

The format and the rules (each edit names the record it was made for, and is skipped if the data
differs) are in `platform/src/overlay.h` and `docs/port/editor-status.md`. The files hold only
numbers and the editor's notes, none of the game's own data.
