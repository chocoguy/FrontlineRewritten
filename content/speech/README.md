# content/speech

`lines.json` tags the disc's own voice lines for the speech director
(`game/ai/enhanced/Speech.cpp`). It holds no audio and no subtitle text: each
line is named by the id `tools/speech.py catalog` gives it, and the catalog
(`build/speech/catalog.json`, built from the disc) has its subtitles, length
and where it plays. Check the file with `tools/speech.py check` after editing
it (the editor's Speech window, S2, edits it too).

## How the disc's lines are addressed

- **Line id** `<stage>:<bank>:<patch>`: the line's first source. Bank 0 is the
  stage's ScrBnk, n is its `Load<n>.abk`; the patch is the sample's number in
  that bank. Identical audio in several stages is one line (the catalog lists
  every source, and the game borrows the cheapest).
- **Hash**: the line's audio (the catalog's), so a stale id can't silently
  point at another sample.
- **ScrBnk lines** play as AEMS event 7 with a category and a variant; most
  Load bank lines as event 0xE. **Voice-set lines** (`"pool": true`) come from
  a Load bank's event-15 categories, which draw one of their lines at random:
  they can only be said through their voice set, not one by one.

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
  "patterns": [{"first": "opener", "then": "reply"}],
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
  the scene (docks, bridge, pub, lab, …) or a branch (navy, airforce).
- **speaker**: enemy, civilian, loudspeaker or scene.
- **voice**: a `voices` id, or "" until tagged by ear (S2). Untagged lines
  count as any voice.
- **pool**: a voice-set line (see above).
- **conversations**: the disc's written exchanges, in order; speakers A, B, C
  come from the subtitle colors. **patterns** compose new exchanges from
  categories (an opener, then a reply by someone else).
- **voiceSets**: each Load bank's event-15 voice set (shouts by category:
  pain, death, shout, cover, grenade, suspicious, melee, alarm, ...). Every
  Load bank of a stage holds its own speaker's set; `voice` tags it.
