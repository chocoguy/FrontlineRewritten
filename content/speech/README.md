# content/speech

The system as a whole is described in [speech-plan.md](../../docs/port/speech-plan.md).

`lines.json` tags the disc's own voice lines for the speech director
(`game/ai/enhanced/SpeechDirector.cpp`). It holds no audio and no subtitle text: each
line is named by the id `tools/speech.py catalog` gives it, and the catalog
(`build/speech/catalog.json`, built from the disc) has its subtitles, length
and where it plays. Check the file with `tools/speech.py check` after editing
it (the editor's Speech window, S2, edits it too).

`addresses.json` is written by `tools/speech.py addresses` from the catalog
(don't edit it): how the game says each tagged line, and each stage's Load
banks with a whole voice set. The game reads both files
(`platform/src/speech.mm`); `check` says when addresses.json is stale (after a
new catalog, or lines added to lines.json).

## How the disc's lines are addressed

- **Line id** `<stage>:<bank>:<patch>`: the line's first source. Bank 0 is the
  stage's ScrBnk, n is its `Load<n>.abk`; the patch is the sample's number in
  that bank. Identical audio in several stages is one line (the catalog lists
  every source, and the game borrows the cheapest).
- **Hash**: the line's audio (the catalog's), so a stale id can't silently
  point at another sample.
- **ScrBnk lines** play as AEMS event 7 with a category and a variant; most
  Load bank lines as event 0xE. **Voice-set lines** (`"pool": true`) come from
  a Load bank's event-15 categories, which draw one of their lines at random.
  `addresses.json` has its `"pool"` (stage, bank, category, patch), by which the
  death taunts and the director say one by name. The director loads no bank for
  one, unless it's given to a soldier, so the rest come from the stage's own banks.
- **A character's own shouts** (event 15, variants 11 on) are in one Load bank of
  the stage, `addresses.json`'s `"characterSets"`: the four cooks' and
  Sturmgeist's (5_4). Their scripts' shouts always go there.

## Format

```json
{
  "format": "frontline-speech-lines", "version": 1,
  "categories": {"chatter": "said alone, while calm", ...},
  "stages": {"3_1": ["bridge", "water", ...], ...},
  "voices": [{"id": "V01", "description": "gravelly older man"}],
  "lines": [
    {"id": "3_1:0:28", "hash": "…", "category": "chatter",
     "ranks": ["grunt", "guard", "nco"], "fit": [], "speaker": "enemy", "voice": ""}
  ],
  "conversations": [{"id": "3_1-fog", "turns": [["A", "3_1:0:8"], ["B", "3_1:0:9"]]}],
  "patterns": [],
  "voiceSets": [{"source": "2_2:1", "shouts": {"pain": 12, ...}, "voice": ""}]
}
```

- **category**: one of `categories`. Calm: chatter, opener, reply, work,
  address, ack. Alert and combat: suspicious, challenge, contact, alarm,
  callout, hold, assault, flush, grenade, search, taunt, melee. Never reused:
  story (a scene's own line), pa (loudspeakers and radios), civilian.
- **ranks**: who may say it: contractor, grunt, guard, nco, officer (empty for
  lines never reused).
- **fit**: tags the stage must have (its `stages` entry) for the line to be
  said there; empty fits anywhere. `person:<name>` lines name someone (the
  player is always Patterson, so `person:patterson` may be given to any stage
  where they know him), `place:<name>` a town or site; the rest are things in
  the scene (docks, bridge, pub, lab, …) or a branch (navy, airforce). A
  number is a mission folder: `2` fits only DATA/2's stages (Needle in a
  Haystack; folders aren't the in-game order). `chef` is about the speaker,
  not the stage: only cooks say the line.
- **speaker**: enemy, civilian, loudspeaker or scene.
- **voice**: a `voices` id, or "" until tagged by ear (S2). Lines with
  subtitles are interchangeable between voices: the director lets anyone whose
  rank and stage allow it say one. Voices matter for the voice-set shouts.
- **pool**: a voice-set line (see above).
- **conversations**: the disc's written exchanges, in order; speakers A, B, C
  come from the subtitle colors, or from what's said where those give one man both
  sides. The `new-` ones put lines of different exchanges together. A work line
  that answers someone isn't said alone. **patterns** can compose exchanges from
  two categories (`{"first": "opener", "then": "reply"}`: any opener, then any reply
  by someone else). It's empty: random pairs seldom made sense.
- **sceneScripts**: parts of script names (any case) whose soldiers act in a
  scene of their own (the pub, the card players, interrogations, ...): the
  director never picks them for idle chat.
- **deathTaunts**: what an enemy says as the player dies: a list of phrases,
  each a list of its recordings' line ids (up to 4). Any tagged line under 3 s
  will do, voice-set lines too, whatever its tags. Up to 32 phrases. After
  adding one, run `tools/speech.py check`. For a phrase the disc has no
  recording of, `{"lines": [ids], "text": "Laid to rest!"}` shows `text` as the
  subtitle in place of the recordings' own, even with Subtitles off. Several
  phrases may use the same recording.
- **voiceSets**: each Load bank's event-15 voice set (shouts by category:
  pain, death, shout, cover, grenade, suspicious, melee, alarm, ...). Every
  Load bank of a stage holds its own speaker's set; `voice` tags it.
