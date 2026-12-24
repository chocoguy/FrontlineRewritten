# Text overrides

Rewritten's changes to the game's text, applied as it loads; the disc's files are never changed.
The files are UTF-8 JSON. Leave an entry out to keep the original.

- `strings.json`: the message table (`DATA/chars.bum`, one table for every stage): objectives
  and their "done" lines, HQ hints, pickup and action prompts, multiplayer messages.
- `subtitles.json`: the voice lines' subtitles (inside each stage's sound banks, `*.abk`).
- `briefings.json`: the briefings' pages, by the stage's disc folder. A page has its `text` and up to three
  `titles`; `\n` in the text starts a paragraph. They're sized to fit; keep a page under 600 characters
  (`game/ui/JournalScreen.cpp`). A stage left out shows the disc's own journal.

`tools/dump_text.py` writes every original string and subtitle to `build/text/`, in these files'
own format, so entries can be copied across. Run with `FRONTLINE_TEXT_TRACE=1` to log each
subtitle as it shows, and each replacement made.

## strings.json

```json
{
  "format": "frontline-text-strings", "version": 1,
  "strings": {
    "0x01D": "Secure the Submarine Fueling Roster",
    "0x022": { "text": "Fueling Roster Secured", "note": "why it changed (ignored by the game)" },
    "900":   "A new message, for a script to use"
  }
}
```

Keys are message numbers, in hex (`0x01D`) or decimal (`29`). A number past the table's end
adds a message (the ones between are empty). A message holds at most 255 characters; prompts
show about 49 on one line. Prompts naming controller buttons ("Press ACTION to...") are still
rewritten for the keyboard after an override, if they keep the same wording.

## subtitles.json

```json
{
  "format": "frontline-text-subtitles", "version": 1,
  "lines":  { "Did you leave your papers in your room, Sir?": "May I see your pass, Sir?" },
  "stages": { "4_1": { "Right this way, Sir! ": "This way, Herr Oberst." } }
}
```

A line is matched by its exact original text, as shown in the language chosen in the options
(spaces included: some originals end in one). `"stages"` entries, named by the disc folder
(`4_1` is `DATA/4/4_1`; folder numbers aren't the menus' mission order), win over `"lines"`.
An empty replacement hides the line. Lines wrap at about 76 characters, and four show at once
(`game/ui/SubtitleLog.cpp`), so keep one under 300.
D-Day (6_1) has no subtitles on the disc.

## Where the game reads them

The game reads the files again each time a stage starts (no rebuild needed): from
`FRONTLINE_TEXT=<folder>` if set, then this folder in developer builds (the level editor's),
then the app's `text/` resources, which the build copies these files into. The game's text is
Latin-1: typographic quotes, dashes and ellipses become plain ones, and other characters
outside Latin-1 become `?`.
