# GP20: Enemy speech

Hand-maintained. **Built 2026-12-20/21 (milestones S0–S5, then soldiers' own lines); on the back burner since 2026-12-21 with the [open items](#open) below. Not yet judged by ear in the app.** This is the design as built. Each milestone's history is in [phase2-status.md](phase2-status.md) under "Enemy ranks and speech". The file format of the lines is in [content/speech/README.md](../../content/speech/README.md), and the ranks in [squad-ranks-plan.md](squad-ranks-plan.md).

Enemies talk, using only the disc's own recordings:
- calm soldiers near the player chat and mutter;
- soldiers call out contact and where he went;
- leaders raise the alarm and give orders, and the moves follow their voice;
- each soldier shouts in one voice.

Much of this dialogue is unused on the disc, or heard once in one stage. The director borrows it from any stage. It's always on in single player, and it runs inside the squad brain; multiplayer is unchanged.

## The user's decisions

- Disc audio only. A gap stays silent or takes the nearest shout.
- Lines play where they fit: anywhere when generic, otherwise only where the stage has their tags.
- **A number** as a fit tag is a mission's folder: `2` is only for 2_x, Needle in a Haystack.
- **Subtitled lines are interchangeable between voices.** Voices only matter for the shouts.
- Calm soldiers keep talking while the player can see them, until they notice him.
- A soldier can be given lines of his own in the editor, like his rank.

## How the disc's lines work

| Bank | Said by | Holds |
|---|---|---|
| ScrBnk (one a stage) | AEMS event 7 {category, variant} | scripted dialogue, one line at a time |
| `Load<n>.abk` (3–11 a stage) | event 0xE {category, variant} | a few more lines, one at a time |
| the same Load banks | event 15 {category} | a voice set: pain, death, combat, cover, grenade, suspicious, melee and alarm shouts, one drawn at random |
| VocBnk | event 8 | a placeholder except in 2_1 and 3_3, which is why GP9's barks were silent |

- Neither category nor variant follows the samples' order, so the game itself maps them (`tools/speech.py catalog`).
- Each Load bank's voice set is one man's recording: a **voice**.
- Subtitle and lip-sync ride on the sample, so a borrowed line brings both.
- **Some subtitled lines exist only inside a voice set.** They can come up as a random shout, but can't be called by name. The director can't choose them.

Usable lines by category, and how many the director can call:

| Category | Tagged | Callable | | Category | Tagged | Callable |
|---|---|---|---|---|---|---|
| reply | 43 | 43 | | taunt | 10 | 7 |
| chatter | 36 | 36 | | callout | 6 | 6 |
| opener | 22 | 22 | | contact | 4 | 4 |
| work | 20 | 20 | | address | 3 | 3 |
| challenge | 16 | 16 | | ack | 3 | 3 |
| hold | 13 | 7 | | assault | 3 | 3 |
| alarm | 11 | 11 | | search | 11 | 2 |
| suspicious | 27 | 8 | | flush | 1 | 1 |
| melee | 15 | 0 | | **all** | **244** | **192** |

The other 130 tagged lines are story, loudspeaker and civilian lines, never reused unless given to a soldier.

## Level start

1. **The stage's lines:** spoken by enemies, every fit tag matched, and not already said by the stage's own scripts. That's 116–144 a stage.
2. **Voices:** 4 of the stage's voice sets, plus any pinned to a soldier (8 at most).
3. **Banks:** the stage's own ScrBnk is free. Banks for soldiers' own lines come next (up to 6), then up to 6 more, picked by how many lines each adds. Combat lines weigh most, and a written exchange's lines a little extra. About 85–100 lines end up sayable.

On 3_3 this took 11 donor banks of the 24 allowed, about 1.6 MB of main memory for the voices, and about 14 MB of the 56 MB sound pool.

## Who says what

| Moment | Who | What |
|---|---|---|
| His squad is alerted | the member nearest the player | a suspicious or challenge line (70%), else a suspicious shout |
| First contact, or found again | a member who sees him | a contact or callout line (50%), else a combat shout |
| 1.5 s after first contact, once a squad | the leader | an alarm line, else an alarm shout |
| Suppression starts, 30 s apart | the leader | a hold line |
| A search starts | the leader | a search line |
| An assault | the leader, then a rusher | an assault line, else a combat shout; then a combat shout |
| A flush grenade | the leader, then the thrower | a flush line; then a grenade shout |
| A bound, flank or fall back | the one moving | a cover shout |
| The player just hid, 15 s apart | who lost sight of him last | a callout line |
| The player reloads or is badly hurt | a grunt who sees him | a taunt line (50%), 20 s apart |
| A shot passes a soldier with no target | that grunt | a taunt line (25%), 20 s apart |
| After an order line | a squadmate within 25 m | an ack line (30%) |

- **Orders lead the move:** the rush and the flush throw start 0.7 s after a line begins, or 0.3 s after a shout.
- **Ranks decide:** a line is said only by the ranks tagged on it. Hold, search and assault lines, and most alarm lines, are NCOs' and officers', so an acting leader usually orders in silence. A leaderless squad gets no orders or alarm.

## Death taunts

GP24, built 2026-12-23. When the player dies, an enemy taunts him. D-Day's beach (6_1) always had a line there: its own player script calls for a medic. No other stage had one.

- **Who:** the nearest living enemy within 30 m, from where he stands, with his face moving. With nobody that near, it's heard right at the player, as the medic line is.
- **Where:** missions 1–5. D-Day keeps what the disc has: the medic line in 6_1, nothing in 6_2 (the user's choice).
- **What:** 31 phrases in `lines.json` `"deathTaunts"`, whatever those lines' tags: nine of the disc's lines the user picked, and 22 written ones (below). They come from a shuffled bag, so all are heard before one repeats; a new level starts a new bag. "Die, Allied Pig!" has three recordings, one drawn at random.
- **Volume:** it fades with everything else over the 3 s of dying, as the medic line does (the user's choice). A line must be shorter than that (`check` says).
- **Banks:** loading one takes 20–40 ms, so the next phrase is drawn and its bank loaded as the level starts and at each restart. A loaded bank stays for the stage.
- **Subtitles** are taken down at the restart. They'd have stayed for 2 s of the new try. Most of the lines show theirs only with Subtitles on, as marked on the disc.
- It doesn't need the director, but keeps it quiet for the usual 5 s.

**Written phrases (2026-12-24):** the user's own 22 lines, a joke the disc has no German for. Each plays the nearest recording there is, and its subtitle is the written text instead of what's said: "Track him!  Track him!" is "Grab his wallet, Grab his wallet!", "The resistance was poor." is "He wasn't so strong after all."
- The text is `"text"` in `lines.json`, and shows even with Subtitles off, since the joke is nowhere else.
- `NativeDeathTauntSubtitle` gives it to the first subtitle from the taunt's bank after the taunt starts, so a line somebody else is saying keeps its own.
- The recordings are in 17 banks, up from 10. All of them load beside the director's in one stage (checked in 2_2, 3_3, 5_1 and 5_4).

**Lines from a voice set:** some of the phrases' recordings exist only there, where the disc's sound modules draw at random. `ShoutLine` (`game/audio/Speak.cpp`) starts the set's event and swaps the drawn sample for the one asked for (`SNDAEMS_NativePlayPatch`), so place, subtitle and lip-sync work as for any shout. Walls take only as much from it as from dialogue. The director's own uncallable lines (under [Open](#open)) could be said the same way: `addresses.json` now has their `"pool"`.

## Idle chat

Every 2 s the director looks for calm soldiers within 30 m of the player: no target, squad unaware, not in a scene (`"sceneScripts"`).

- **Two or three within 6 m** hold an exchange, one at a time in the level: a written one from the disc (60%, when one fits), else a composed one from `"patterns"` (opener and reply, address and ack, work and work).
- **A soldier alone** mutters a chatter line every 40–90 s; a contractor's may be work talk.
- Turns are 0.3–0.8 s apart. Afterwards they're quiet for 60–120 s.
- **An alert or a death** cuts the line off, and one of them says something suspicious.
- Heads don't turn to each other: the game's head tracking only aims at the player's camera.

## Taking turns

- Quiet for 5 s after a script starts a line of its own.
- At most 2 soldiers talk at once; a leader's order or alarm may be a third.
- A soldier rests 3 s after a line, and a line isn't repeated for 180 s.
- An alarm or acknowledgment waits up to 4 s for its speaker.

## A soldier's voice

Each enemy gets the voice that the fewest soldiers within 20 m have. His script's own shouts are routed to it too, so all his shouts are one man's.

## Soldiers' own lines

A stage overlay's `"speech"` block (format in `platform/src/overlay.h`) gives a soldier up to 16 lines.

- **His alone:** nobody else says them in that stage.
- **Said at their category's moment**, before any other line, whatever their fit and rank tags. A story, loudspeaker or civilian line has no moment, so he mutters it while calm.
- **"only":** no other lines. His shouts still play.
- **"voice":** pins his shouts to one of the stage's Load banks.

**Walking a stage:**

1. Run a developer build, open the editor (F1) and select a soldier by his marker.
2. In the Inspector, under his rank, open **own lines**. Play and add lines from the list, filtered by category or text. Use the note for who he is.
3. Or pick a line in the Speech window and press **Give to the selected soldier**. Its details show who in the stage has it.
4. Save, then Apply to restart the stage with it.

Clones keep their own assignments. Trust the selection over a record number read elsewhere.

## After a change

| Changed | Then |
|---|---|
| tags in `lines.json` (Speech window or by hand) | `tools/speech.py check`; restart the stage |
| lines added to `lines.json`, or a new catalog | `tools/speech.py addresses`, then `check` |
| the catalog is missing (`build/` cleaned) | `tools/speech.py catalog` (about 9 s a stage) |

A tool that writes `lines.json` should use `editor_json` from `tools/speech.py`, so the editor's next save changes only what was edited.

## Switches

| Switch | What it does |
|---|---|
| `FRONTLINE_SPEECH=0` | the director off; GP9's old barks run |
| `FRONTLINE_SPEECH_TRACE=1` | banks, voices, every line said or refused and why, and the sample that played |
| `FRONTLINE_SPEECH_ORDER_TEST=<s>:<order>[,...]` | the nearest squad's leader gives an order (`alarm`, `hold`, `search`, `assault`, `flush`); every order line is acknowledged |
| `FRONTLINE_AI_PRESSED_TEST=<s>[,...]` | the player counts as reloading for 3 s from each second, and at no other time |
| `FRONTLINE_SPEECH_TEST=<s>:<m>_<st>:<bank>:<cat>:<var>[-<last>][!]` | the nearest soldier says a line, or a range of them; `!` says it as a script would |
| `FRONTLINE_DEATH_TEST=<s>[:<phrase>[.<recording>]][,...]` | kills the player that long after each start; the taunt is that phrase (from 1, in `lines.json`'s order). Traced as `[death]` by `FRONTLINE_SPEECH_TRACE` |
| `FRONTLINE_SPEECH_TEST_STEP=<s>` | the time between a range's lines |
| `FRONTLINE_SPEECH_LINES=<file>` | another `lines.json` |
| `FRONTLINE_SPEECH_CATALOG=<file>` | writes the stage's line addresses (used by the tool) |
| `FRONTLINE_EDITOR_SPEECH=1`, `_SELECT=<id>`, `_PLAY=1`, `_SAVE_TEST=1` | the Speech window, for tests |
| `FRONTLINE_EDITOR_SPEECH_GIVE=<id>` | gives the soldier in `FRONTLINE_EDITOR_SELECT` a line and **saves the overlay**; point `FRONTLINE_OVERLAYS` at a scratch folder |

Headless, the editor draws only with `FRONTLINE_EDITOR_SHOW=1`, `FRONTLINE_DISPLAY_RATE` and an existing `FRONTLINE_DISPLAY_DUMP` folder.

## Where it lives

| File | Part |
|---|---|
| `content/speech/lines.json`, `addresses.json` | the tags; how each line is said (generated) |
| `tools/speech.py` | catalog, addresses, check |
| `sdk/frontline/speech.h`, `platform/src/speech.mm` | picks a stage's lines and assignments for the game |
| `game/ai/enhanced/SpeechDirector.cpp` | the director; its timings are constants there |
| `game/ai/enhanced/Speech.cpp` | the catalog and test modes |
| `game/ai/enhanced/DeathTaunt.cpp` | the death taunts |
| `game/ai/enhanced/Squad.cpp` | the squad moments that speak |
| `game/audio/Speak.cpp` | says a line or a shout on a soldier; auditions |
| `game/world/imports/Sounds.cpp` | loads and routes borrowed banks |
| `platform/src/editor/editor_speech.mm`, `editor_ui.mm` | the Speech window; the Inspector's own lines |

## Open

**Known gaps** (found reading the code and data for this document, 2026-12-21):
- **Cooks' threats never play.** The director looks for a melee line when a cook makes contact, but all 15 exist only inside voice sets.
- **52 of the 244 usable lines can't be called**, for the same reason: mostly suspicious (19), melee (15), search (9) and hold (6). `ShoutLine`, built for the [death taunts](#death-taunts), can say them; the director doesn't use it yet.
- **The editor still offers those lines** for a soldier. One given to him isn't said; the trace says so.
- **6_1 has no voice sets, so nobody there speaks**, not even subtitled lines. The director requires a voice before anything else. It still loads 6 banks there.
- **The near-miss taunt is on the wrong soldiers:** near misses are only noticed by soldiers who don't have a target yet, so a startled man taunts instead of one in the fight.
- **A pinned voice joins the stage's pool**, so other soldiers can get it too.
- **Any Load bank can be pinned**, including one without a full voice set (2_2's Load9), which would leave him nearly without shouts.
- **Voice tags do nothing in the game yet.** The Speech window saves them on lines and voice sets, but the director doesn't read them. None are set.
- **Never said anywhere:**
  - the exchanges `1_3-tarp` and `1_3-operation` (now story lines), `4_2-liar` (its `person:jurgen` tag is on no stage) and `5_1-machine` (only fits the stage that already says it);
  - 5 lines tagged with the speaker "scene".

**Not judged yet:**
- Anything by ear: volume, how often they talk, whether orders read as orders.
- Composed exchanges pair any opener with any reply, so some won't make sense together.
- The own lines section's layout, and using it in the app.

**Load11, which the director doesn't know** (found in E5.5, listed 2026-12-23): 4_1 and 4_2 have an eleventh Load bank. The catalog stopped at ten, so it isn't in `catalog.json`, `lines.json` or `addresses.json`. The game itself uses both: the last `LoadOneShotSound` trigger along each level takes its Load11.

| | 4_1's Load11 | 4_2's Load11 |
|---|---|---|
| Recordings | 50, 39 s | 31, 30 s |
| Pain, death | 12, 10 | 8, 8 |
| Shout, cover, grenade, suspicious, melee, alarm | 9, 4, 4, 5, 4, 5: a full set | 5, 2, 1, 2, 2, 1: thin |
| Subtitled | "I heard something..." | event 14 {1, 0–3}: "Who's that?", "Don't just stand there!  Kill him!", "Sorry to leave you behind!", "Enjoy the walk!"; {1, 4} is 1 s without a subtitle |

- (The counts include the 0.3 s filler, patch 0, that every set has in some categories.)
- 44 and 27 of the recordings are in no other bank.
- 4_2's lines sound like a villain leaving on the train at the level's end, perhaps Sturmgeist. Who says them isn't checked.
- **To add 4_1's as a voice:** `tools/speech.py catalog 4_1 --rerun` for a look, then the whole catalog and `addresses`. The game's catalog mode covers every bank now; `LOAD_BANKS` in `tools/speech.py` still stops at 10, which only leaves Load11 out of its count of subtitled samples.
- **Leave 4_2's out as a voice:** a soldier with it would have one grenade shout and one alarm.

**To do:**
- The user's walk through each stage, giving lines to specific soldiers.
- With 4 voices a stage, squadmates sometimes share one, and two men with the same voice can't start a shout at the same moment (the second tries again shortly after).
