# E5: native audio and atmospheric sound

Hand-maintained. Plan approved 2026-12-22. One mixer of ours replaces the emulated GameCube sound chip (AX) and EA's CPU mixer. EA's event system (AEMS) stays: it holds the levels' sound design.

**The user's choices**
- Surround means real 5.1 where the output has it, folded to stereo otherwise.
- Effects: reverb by place, muffling through walls, distant gunfire. No dialogue ducking.
- The effects are always on in single player; developer switches turn them off for comparing. Multiplayer gets the mixer only.
- No Spatial Audio or head tracking.

## Steps

| Step | What | State |
|---|---|---|
| E5.0 | The survey, a kept build with recordings, Surround's lost sounds | done 2026-12-22 |
| E5.1 | The new mixer, beside the old ones, compared with them | done 2026-12-22 |
| E5.2 | Switch over; AX and EA's mixer go | done 2026-12-22 |
| E5.3 | Real 5.1 | done 2026-12-22, not heard on real speakers |
| E5.4 | Sounds stay put when the player turns | done 2026-12-22 |
| E5.5 | A stage's speech banks load up front (left from E4) | done 2026-12-23 |
| E5.6 | Walls and distance; enemy guns are where they are | done 2026-12-23 |
| E5.7 | Reverb by place | done 2026-12-23 |
| E5.8 | Tuning by ear, docs ([0009](../architecture/0009-sound.md)) | done 2026-12-23; D-Day's own tuning comes later |

The user commits after each step.

## E5.0 (2026-12-22)

### What the disc's sounds are

`tools/audio.py` reads every bank and stream header, and what drives each sound player in the banks' modules.

| Where | Format | Rate | Mixed by |
|---|---|---|---|
| Banks, except speech (4,680 sounds) | DSP ADPCM | 32 kHz, 626 at 22 kHz | AX |
| Speech banks, `*Load<n>.abk` (7,326) | EA-XA | 16 kHz | EA's CPU mixer |
| Music, `.mus` (363 parts) | EA-XA, stereo | 22 kHz, one at 44 kHz | EA's CPU mixer |
| Dialogue and ambience streams, `.ast` (175) | EA-XA, three PCM16 | 22 kHz | EA's CPU mixer |
| Shell streams, `.asf` (7) | PCM16, one EA-XA | 44–48 kHz, one at 22 kHz | AX, one by the CPU |
| Movies, `.mpc` (3) | EA-XA, stereo | 48 kHz | EA's CPU mixer |

**What it means for the mixer**
- **Three formats are enough:** DSP ADPCM, EA-XA and PCM16. Nothing uses MicroTalk, and only 101 sounds loop.
- **No sound asks for an effect.** In all 2,074 players the reverb and high-pass are 0, the time stretch is 1, the low-pass is above what the 32 kHz output can hold, and the dry level is full. No sound has an envelope or a time-stretch table. EA's filters, reverb and stretching can go without replacement.
- **The patches' reverb sends say nothing:** every bank sound has 127. How much a sound echoes has to come from what it is (E5.7).
- **A voice never learns its distance:** that input is always 0. The modules turn the event's distance into volume themselves. Walls, distance and reverb need the event's own position (E5.4's tag).
- **Speech banks stay in main memory,** not in the sound pool as the plan assumed. A stage's eleven at most come to about 4 MB (E5.5).

### Surround's lost sounds

With the menu's Surround setting EA's library places sounds between left, right and one speaker behind, and nothing played the third. `audio.cpp` now adds it to both sides, 3 dB down each. Stereo and Mono never use it.

- **Checked:** in 40 seconds of 6_2 in Surround, what had been lost peaked at 1.76 times full scale. In Stereo that bus is exactly 0, so stereo sound is unchanged.
- **Not checked:** by ear.
- A changed setting takes hold when the next level starts, as before.

### Kept for comparing

The release build from before E5 (`58b6088`) is in `build/e4-reference`, with 45-second recordings of four stage starts in `audio/`. Runs differ (the game's random numbers), so they're for listening and levels, not for comparing sample by sample. E5.1 does that inside one run.

| Stage | Most AX voices | Loudest, before the limiter | Seconds the limiter worked |
|---|---|---|---|
| 1_1 | 8 | 1.47x full scale | 2 of 46 |
| 3_3 | 6 | 1.28x | 2 of 46 |
| 6_1 | 6 | 1.46x | 11 of 46 |
| 6_2 | 7 | 2.12x | 41 of 46 |

### Switches

- `FRONTLINE_SOUND_MODE=mono|stereo|surround` overrides the menu's setting. A stage started with `FRONTLINE_WARP` skips the shell, which reads the options, so it's always in stereo without this.
- `FRONTLINE_AUDIO_LOG=1` also gives the surround speaker's peak.
- In zsh, write `FRONTLINE_WARP="${stage}:hard"`: `$stage:hard` is a modifier and mangles the name, and the game then sits in the intro.

## E5.1: the new mixer, beside the old ones (2026-12-22)

`FRONTLINE_MIXER=old|new|both` picks what runs. **The default is still `old`** until E5.2.

### How it's built

- **`platform/src/sound/`** is the mixer: plain C++, float, no game code. `mixer.cpp` has the voices and queues, `decode.cpp` the two codecs, `resample.cpp` the resampler, `native.cpp` the game's calls and the comparison.
- **`sdk/frontline/sound.h`** is what the game sees: start, stop, volume, pan (per speaker, six), rate, a stream's packets, and whether and where a voice is.
- **`game/audio/VoiceDriver.cpp`** maps EA's voices onto it. `snddrv.c` hands over to it when the new mixer runs.
- **Two threads at most:** the game's calls become commands in a queue; the mixing side reads them and publishes each voice's position. Nothing waits or allocates. For now both still run on the game's side, on the 5 ms clock at 32 kHz; E5.2 gives the mixer the device's thread and rate.
- **Streams are decoded as they're fed,** into a ring of 8,192 samples a channel, so the mixer never holds the stream library's memory. A sound's channels take their packets together, because the library frees one when the last channel asks for the next.
- **Resampling** is a 48-tap windowed sinc. Its cutoff follows the rate down, so nothing folds back.
- **Cost:** 56 voices at 48 kHz take 0.17 ms for a 10.7 ms buffer.

### How it compares

`both` plays the old mixers and gives the new one the same commands. Every 5 ms the new one's voices (resampled linearly, like the old ones') are subtracted from the old ones'.

| 40 s of | Effects (AX) | Difference | Streams and speech (EA's mixer) | Difference |
|---|---|---|---|---|
| 1_1 | -24.3 dB | -77.6 dB | -15.0 dB | -77.0 dB |
| 3_3 | -24.9 dB | -78.0 dB | -18.7 dB | -82.8 dB |
| 6_1 | -12.6 dB | -77.1 dB | -16.5 dB | -78.7 dB |
| 6_2 | -9.9 dB | -78.3 dB | -9.1 dB | -67.0 dB |

- **Every sound ended together** (one speech line of 213 sounds a frame apart), and no position the game asked for differed by even a sample. AEMS ends lines and raises script events from those.
- **What's left in the effects** is the old mixer's rounding to whole numbers, and now and then a sound's very last sample.
- **What's left in the streams** is three samples or so around each packet's start. EA's decoder writes the packet's stored start over the last two samples of the packet before, and in 1_1's music those are 76 off on average (560 at most). The new one keeps the decoded ones.
- **In 6_2 with Surround** the streams differ more (-47 dB): EA's mixer cuts music off at full scale, where it reaches 1.3 times that. The new one leaves it to the limiter.

### Found on the way: clicks in loud effects

The old AX mixer's resampling overflowed 32 bits between two samples far apart, so loud effects had clicks as loud as they could be. That was the port's own, not the console's. **Fixed in the old mixer too**, as it still runs. The recordings in `build/e4-reference` have the clicks, and so do the peaks in E5.0's table: 1_1 goes from 1.47 to 1.01 times full scale, 3_3 from 1.28 to 0.89.

### What sounds different with `new`

- **Effects start at once.** On the console's DSP a sound's volume came up over 10 ms, after up to 10 ms of silence, so the very start of a shot was lost. EA's own mixer never did that. Shots should hit harder.
- **Clearer highs, less grit,** from the resampler. Levels stay the same (within 0.1 dB in 6_2).
- **Stopped sounds fade over 2 ms** instead of being cut.

### Checked

- **`tests/mixertest`:** the codecs, loops, pitch, ramps, stops, streams, resampling quality and the queues with two threads; also under the Thread Sanitizer (`frontline_mixertest_tsan`). Six faults put in on purpose were each caught. (The sanitizer can't see `memcpy` here, so the ring copies in a loop.)
- **A level change mid-run** (1_1 to 6_2) with `new`.
- **The ten test programs, and `smoke.py`** (the menus and all 19 stages) with `old` and with `new`.
- **Not checked:** by ear, in the app.

### Switches

- `FRONTLINE_MIXER_TRACE=1` names each frame that's off by more than 8 (of 32,768).
- `FRONTLINE_MIXER_DUMP=<prefix>` records both mixers side by side (`native.cpp` has the format). It writes about 1.5 MB a second.
- `FRONTLINE_RESAMPLE=linear|sinc` overrides the resampler.

## E5.2: the new mixer alone (2026-12-22)

The game plays through the new mixer, on the output device's own thread and at its own rate. The emulated sound chip, EA's CPU mixer and everything only they used are gone: 63 of the sound library's source files and their headers. The switches to compare the two (`FRONTLINE_MIXER` and its like, `FRONTLINE_RESAMPLE`) went with them; `build/e5.1-reference` still has both.

### How it runs

- **`output.cpp`** opens Core Audio's output unit. Its thread asks for each buffer as the device needs it, and the mixer makes it there and then. Nothing is queued ahead, so a busy game or a slow frame can't leave a gap.
- **`engine.cpp`** is what that thread runs: the mixer, the fold to two speakers, the limiter, and the recording and log.
- **`clock.cpp`** gives EA's library its tick on the game's side, 100 times a second.
- **When no device asks for sound** (headless, or it's gone or stalled for 200 ms) the clock mixes instead, unheard. Sounds have to go on ending, because scripts wait for them.
- **Another device or rate** (headphones, AirPods): the unit is set up again on a queue of its own. A Mac that starts without any output gets sound once there is one.
- **One lock** keeps apart a render, a change of rate, and letting go of a bank's samples. The game holds it for microseconds, and it lends the holder the waiting thread's priority. The game's ordinary calls don't take it.
- **`snddrv.c`** is the whole driver now. Any of 64 voices plays any sound: before, speech, music and streams shared 8 and the other effects had 48.
- **The limiter** works in float at any rate, with one gain for up to six channels. Same ceiling, lookahead and release as before.
- **`aram.cpp`** keeps the sample memory, which animations use too.

### Measured

| | Before | Now |
|---|---|---|
| Waiting in our own code | 50 ms of buffer, 5–10 ms for the mixer | 5 ms on average, 11 at most |
| Output rate | 32 kHz, converted by the system | the device's (48 kHz here) |
| To mix a 10.7 ms buffer | | 0.1–0.3 ms, on the device's thread |

The device's own buffer (10.7 ms) and the limiter's lookahead (1.5 ms) come on top. Movies' sound should also sit closer to the picture, since the game never knew about those 50 ms.

### Checked

- **On the real output device, silenced:** 1_1 and 6_2 for 30 s each, 94 buffers a second without a late one; a level change in each of four runs; and the output reopened in the middle of a level.
- **Loudness** against E5.1's new mixer: within 0.2 dB in 1_1 and 6_2.
- **`mixertest`** also runs the engine with a pretend device: four rates, a rate that changes under a sound, a device that stalls and comes back, and samples freed while it mixes. Under the Thread Sanitizer too, which does notice when the lock is taken out.
- **`limitertest`** at 32 to 192 kHz and one to six channels.
- **The ten test programs, and `smoke.py`** on the menus and all 19 stages.
- The iOS and tvOS output compiles; it hasn't been run.
- **Not checked:** by ear, and really changing devices (plugging in headphones, connecting AirPods).

### Switches

- `FRONTLINE_AUDIO=silent` runs the output device but plays silence; headless too, which otherwise opens none.
- `FRONTLINE_AUDIO_LOG=1` now says how long new sounds waited, and how steadily the device asked. `FRONTLINE_AUDIO_TRACE=1` prints each sound's start.
- `FRONTLINE_AUDIO_DUMP=<file.wav>`, `FRONTLINE_NO_AUDIO=1` and `FRONTLINE_LIMITER=off` work as before. The recording is at the device's rate.

## E5.3: real 5.1 (2026-12-22)

With the menu's **Surround** and an output that has speakers in front and behind, the game plays in 5.1. Otherwise Surround sounds exactly like Stereo: sounds are panned for two speakers, not mixed down from six.

- **Which outputs count:** those whose channels the system labels as left, right and a surround pair (`PlanOutput`, `platform/src/sound/speakers.cpp`): 5.1 in any order, 7.1 (its side pair), and four speakers, where the center's share goes to left and right. HDMI devices say so themselves; others are set up in Audio MIDI Setup → Configure Speakers. A studio interface with many plain channels stays stereo.
- **Placed sounds** go between the two nearest speakers at constant power: center 0°, front pair ±30°, back pair ±110°.
- **Everything else stays in front:** music, movies and other stereo sounds in left and right; menus and the player's own gun between those two, not in the center speaker. They're the ones at azimuth 0 exactly, until E5.4 tags sounds properly.
- **The subwoofer channel is silent.** Receivers send it the bass they take from the other speakers.
- **The setting takes hold at once** now, in the middle of a level too, and so does a change of device. EA's library itself always works in stereo; `snddrv.c` places the sounds.

### Checked

- **A test sound around the player** in 1_1, recorded in six channels, at eight angles. The level's own sound is taken out:

  | Degrees to the right | L | R | C | Back L | Back R |
  |---|---|---|---|---|---|
  | 45 | 769 | 15235 | 0 | 0 | 5193 |
  | 90 | 266 | 5799 | 0 | 0 | 19572 |
  | 135 | 0 | 521 | 0 | 5899 | 20482 |
  | 180 | 0 | 814 | 0 | 15240 | 15242 |
  | 225 | 940 | 944 | 0 | 20729 | 5972 |
  | 270 | 6373 | 521 | 0 | 19923 | 0 |
  | 315 | 16130 | 0 | 0 | 5256 | 0 |

  Dead ahead it's between left and right, being at azimuth 0.
- **`mixertest`:** seven speaker layouts and five that must stay stereo, the pan all the way round, and what each speaker gets with six, without a center, and with two.
- **Core Audio** takes a channel for each speaker: tried on a temporary four-channel device made of this Mac's two outputs.
- **Switching to Surround** in the middle of a level.
- **The ten test programs, and `smoke.py`** on the menus and all 19 stages; 1_1, 3_3, 6_1 and 6_2 again in 5.1; and 6_2 with Surround on this Mac's own output, which stays stereo.
- **Not checked:** on real 5.1 speakers. This Mac has only stereo outputs.

### Switches

- `FRONTLINE_SPEAKERS=6`, headless: the output has 5.1. With `FRONTLINE_SOUND_MODE=surround` the game uses it, and `FRONTLINE_AUDIO_DUMP` records six channels.
- `FRONTLINE_SOUND_CIRCLE=round` plays an impact 5 m from the player every second, going round him to the right 45° at a time; a number keeps it at that many degrees. In the app it's a speaker test.

## E5.4: sounds stay put (2026-12-22)

A sound's direction was worked out once, when it began. Dialogue and other tracked sounds had it renewed every frame, but shots, impacts, footsteps, reloads and explosions turned along with the player. Now they stay where they happened as he turns and walks. Single player only: with more players, each sound has the nearest as its listener, and stays as it was.

`game/audio/Placement.cpp` remembers where each event's sounds are, by the event's handle, and where the player is. The driver (`snddrv.c`) works the voices' azimuths out again 100 times a second.

**What the modules do with an event's azimuth** (from the disc's module graphs) decides how a voice is treated:

| The voice's azimuth | Whose | Now |
|---|---|---|
| the event's own | nearly all: 1,710 of 2,036 bank players | at its place: follows turning and walking |
| the round's, ±55° | a shot's round | turns only |
| sweeping from one to the other | a bullet's whiz | keeps its sweep, and turns |
| always 0 | layers kept in the middle | never moves |
| ±55° of nothing | the player's own gun | never moves |

- **Tagging:** what places a sound calls `PlaceNext` where it called `GetAzimuth`; a script's own event with a direction only turns. Events without a direction (the menus', the player's) aren't tagged, so in 5.1 those are now what stays in front, instead of whatever is at azimuth 0.
- **Tracked sounds** (`SoundSchedule`) give their place every frame, so they move smoothly between frames too.

### Checked

- **Turning** 18° each way while a test sound played in 1_1: it moved 18° the other way, within 2° (the trace rounds to degrees). Its recording leaves the center speaker as it should. **Walking** past moves it too.
- **Every kind in the table but the whiz** seen in play, in 2_1, 2_2, 3_3, 4_3, 5_1 and 6_2: none of 59 shots of the player's turned with the world, and all of the others' that were heard did. (Corrected in E5.6: some of those 59 were enemies'. Their ordinary guns had no direction at all until then, so they didn't stay put either; the ones that did were thrown weapons.)
- **The ten test programs, and `smoke.py`** on the menus and all 19 stages, and 3_3 and 6_2 again in 5.1.
- **Not checked:** by ear; a whiz; multiplayer.

### Switches

- `FRONTLINE_SOUND_TRACE=1` prints each mono sound as it starts and whenever it's panned again: the azimuth it was given, which kind it is, and where it is now.

## E5.5: speech banks load with the level (2026-12-23)

Each `Load<n>.abk` holds one man's shouts (pain, death, combat, ...) and sometimes a few lines. The game had room for one. Triggers along the way took the next (`LoadOneShotSoundBank`), which read it from the disc during play, and until it was in, the enemies had no shouts. Now a stage's banks all load with it.

- **`LoadSoundBanks`** (`game/world/imports/Sounds.cpp`) loads every `Load<n>.abk` the stage has, as donors beside the ones borrowed from other stages. That's up to 11 (4_1 and 4_2; the plan said ten).
- **`UseSpeechBank`** (`game/audio/Sound.cpp`) is what a trigger calls now: it only notes the bank. Events 14 and 15 are routed to it when they begin, unless a line or the speech director has already chosen one.
- **What changes in play:** a new bank's shouts are there at once, and a shout from the bank before finishes. It used to be cut off.
- **Restarting** after a death stops what the banks play and forgets the one taken, as before, without waiting for a load.
- **Level saves** keep the bank (`speechBank`), since the trigger that took it may be behind the player.
- **Pausing:** the pause event mutes a bank's modules through the stage's own bank of that kind, and no speech bank is that any more. So `saems.c` now sends such events and values to the donors even when the stage has no bank of the kind.
- **Limits:** donors 24 → 40, bank slots 32 → 48, sound banks 32 → 48, routed handles 64 → 256 (every shout is routed now).
- **Gone:** the asynchronous bank loaders (`saemsmbf.c`, `sbasync.c`) and the game's 510 KB of buffers for them.
- **Cost:** at most 4 MB of the 256 MB arena, and 0.1–0.3 s of the level's loading.

### Checked

- **The disc:** every bank a stage's triggers name exists (122 triggers, 19 stages).
- **Every bank of every stage** taken in turn, and its eight kinds of shout played: all played, each from the bank taken, in the build before and after.
- **Walking for 45 s in every stage:** no bank is read once the level has loaded. Before, triggers were still reading them 40–46 s in (5_4, 6_2).
- **Pausing** in the middle of a 7-second line in 4_1: silent, and playing goes on afterwards.
- **Restarting** after dying (1_3, 2_2): the bank is forgotten, the triggers take it again, nothing is read.
- **A level save** with a bank other than the stage's first came back in seven stages.
- **The ten test programs, and `smoke.py`** on the menus and all 19 stages, and 3_3 and 6_2 again in 5.1.
- **Not checked:** by ear.

### Found on the way

- **A paused sound holds its last sample,** so the output rests at some constant level while paused, not at 0 (up to a third of full scale). A constant can't be heard, but the steps into and out of it can click. The original mixer did the same (`build/e4-reference`). Fixed in E5.8.
- **The speech catalog stopped at Load10,** so 4_1's and 4_2's Load11 are in neither `catalog.json` nor `addresses.json`, and the speech director doesn't know them as voices. The catalog now covers every bank; `tools/speech.py catalog --rerun`, then `addresses`, would add them. What the two hold, and which is worth adding, is in [speech-plan.md](speech-plan.md) under Open.

### Switches

- `FRONTLINE_SPEECH_BANKS=1` takes each of the stage's banks in turn and plays its shouts, saying what played.
- `FRONTLINE_SPEECH_TRACE=1` also prints the banks scripts take, and every event 14 and 15.
- `FRONTLINE_DISC_TRACE=1` prints every read of the disc and when.
- The build from before this step, with these switches, is in `build/e5.4-reference`.

## E5.6: walls and distance (2026-12-23)

Single player only, as places are. `game/audio/Surroundings.cpp` has the rules and the numbers; `Placement.cpp` keeps them for each event with a place; the driver gives them to the event's voices, 100 times a second.

| | What | Numbers (to tune in E5.8) |
|---|---|---|
| **Walls** | a blocked sound is duller and quieter | 1,200 Hz, 5 dB down; dialogue half of it |
| **Distance** | treble goes first | 20 kHz at 15 m, 10 at 30, 3 at 100 |
| **Late** | a shot or a blast takes its time | from 20 m, in full from 40: 117 ms there, 0.5 s at most |

- **How blocked:** a line from the player's eyes to the sound. If that's blocked, three more: over the top, and past it on both sides. So a low wall or a doorpost takes less away than a house. The object that makes the sound doesn't block it.
- **Which lines:** the AI's for seeing (`CheckVisionLinePast`), so what a soldier sees through, sound goes through, and what 6_2 hides doesn't count.
- **When:** as a sound starts (a gun's next shot takes the last one's result), then five times a second while it's heard, moving over a tenth of a second. At most 8 lines a frame, and 24 for sounds starting.
- **Loud** is a gun's shot, a thrown weapon's blast, and the scripts' sounds 59 (guns), 61 (explosions) and bank 448. A late sound starts with silence, and also stops as much later, so bursts keep their length. Its voice stays taken till then; when a bank goes, `SNDDRV_stopnow` doesn't wait.
- **Sounds the disc fades less** (range below 1) are touched less, and those it doesn't fade at all (6_1's big guns) keep their tone and only come late.
- **The mixer** got `NativeSoundTone`: a low-pass of 12 dB an octave per voice, not run while it's open.

### Enemy guns were in the middle

`CWeapon::FireBullet` gives a shot a direction and distance only for thrown weapons and tank guns. For every other gun that isn't the player's, both are 0: heard in the middle, at full volume, from any distance. **The disc's program does the same** (0x800D55AC–D4 in the retail ELF), though the gun banks have a full distance curve for it, so it looks like a condition the wrong way round.

Now they're placed in single player. The curve falls from 0.72 at 1 m to 0.63 at 10, 0.43 at 30 and 0.03 at 60; from 30 m on, distance counts 0.4, so a gun 100 m off is still faintly there. `FRONTLINE_ENEMY_GUNS=middle` has them as they were.

### Checked

- **The mixer test:** the filter's levels (3 dB down at the cutoff, 24 two octaves above), open is exactly the same as without, a steady level stays steady while it moves, and a late sound is whole. Also under the Thread Sanitizer.
- **The same explosion at chosen places in 2_1**, recorded with the effects on and off:

| Where | Below 500 Hz | Above 6 kHz | Late |
|---|---|---|---|
| 8 m, clear | same | same | no |
| 25 m, behind a wall | −4 dB | −19 dB | 11 ms |
| 99 m, clear | same | −11 dB | 290 ms (0.28 s measured) |
| 120 m, behind walls | −5 dB | −19 dB | 350 ms |

  Cut off after half a second, it lasts as long near and far. (The room's own sounds are in these, so the real differences are a little larger.)
- **Enemies' shots in play** in six stages: 24 to 113 in each, 3 to 48 m away. The blocked ones in 1_1 and 5_1 were looked at: there are houses and walls in between.
- **Restarting** after deaths in four stages. (Its first version crashed there: scripts start sounds before the world is back.)
- **Cost:** 120 lines and 2.4 ms a second in the busiest stage; the worst second 6 ms.
- **The ten test programs, and `smoke.py`** on the menus and all 19 stages, and 3_3 and 6_2 again in 5.1.
- **Not checked:** by ear. Whether fights feel too quiet now that enemy guns have a distance is the first thing to listen for.

### Switches

- `FRONTLINE_OCCLUSION=0`, `FRONTLINE_DISTANCE=0`, `FRONTLINE_ENEMY_GUNS=middle`.
- `FRONTLINE_SOUND_TRACE=1` also prints `[air]` lines: what each placed event got, when that changes, and the lines tested each second. `[place]` lines have the volume.
- `FRONTLINE_SOUND_AT=<right>,<ahead>,<up>[,stop|,gun]` plays an explosion (or a rifle) every four seconds, that many meters from where the player starts.

## E5.7: reverb by place (2026-12-23)

Single player only, like the walls. The game measures the room around the player (`Room()` in `game/audio/Surroundings.cpp`), and the mixer echoes in it (`platform/src/sound/reverb.cpp`).

### Measuring the place

- **34 lines around the player's eyes,** two a frame, so all of them in 0.3 s: three rings at different heights, one straight up and one down, 45 m long. They stop at what blocks sight, as the walls' lines do.
- **What they give:** how much is open, how big it is (the middle distance, so a corridor is as wide as it is, not as long), and what it's made of.
- **Materials come from the disc.** Each collision polygon names its surface, for footsteps and impacts. Stone swallows 8% of the sound, metal 10, wood 15, earth 45, grass 55, and an opening all of it. Which number is which was worked out from where they are and what flies off them; the unsure ones are small and get 22%.
- **Length and strength** follow the usual formulas for rooms (Eyring's). The strength is squeezed, or a cell would drown and a street be dead.
- **Moving:** the echoes follow over about a second. Put somewhere else at once (a level's start), they do too.

| Where | Open | Size | Echoes | Last |
|---|---|---|---|---|
| 5_2, metal and stone rooms | 0% | 4 m | −6 dB | 1.6 s |
| 3_3, the tunnel at the start | 7–18% | 2–7 m | −5 to −9 dB | 0.5–1.2 s |
| 3_2, a room in a house | 28% | 4 m | −8 dB | 0.5 s |
| 6_2, a trench | 55% | 13 m | −12 dB | 0.7 s |
| 1_1, a street | 48% | 15 m | −14 dB | 0.5–0.9 s |
| 2_1, open country | 91% | 41 m | −33 dB | 0.6 s |
| 6_1, the beach | 100% | | none | |

(Against the sound itself, all the echoes together.)

### What echoes

The disc's sends are all the same, so it goes by the kind of event (`EchoOf` in `Placement.cpp`): guns and blasts in full, the player's own gun too; impacts 0.8; other sounds with a place 0.6; steps, reloads and dialogue 0.5; a passing bullet 0.3. Up to half more from 20 m away on, where more of what's heard is the room. Music, menus, pickups, movies and voices without a place have none.

### The reverb

- **A feedback delay network** of 16 lines, at the output's rate, in stereo or to 5.1's four corners.
- **Two rooms.** The lines' lengths are the room's size, and changing them would bend the pitch of what rings. So another size (a third bigger or smaller) is a second room: new sounds go there, and the first rings out.
- **A steady level doesn't ring,** so a paused sound's held sample (E5.5) doesn't either.
- **Cost:** 0.25% of one core with both rooms ringing.

### Checked

- **The mixer test:** the decay is within 15% of what's asked and the strength within 2 dB, from 3 to 25 m, at 44.1, 48 and 96 kHz; the echoes are dense; treble fades sooner; a sound that isn't sent is bit for bit as before; what rings isn't touched by a change of room; silence comes back exactly. Also under the Thread Sanitizer.
- **All 19 stages** walked, with sensible rooms in each (the table).
- **The player's shots** echo, in 1_1 19 dB below the shot.
- **Mono** is the same on both sides; **5.1** has the echoes in the four corners and none in the center.
- **Restarting** after deaths in four stages.
- **6_2's limiter** works 2% harder than without (0.73 against 0.75 on average).
- **Cost on the game's side:** with the walls, 170 lines and 2 to 3 ms a second; the worst second 8 ms.
- **The ten test programs, and `smoke.py`** on the menus and all 19 stages, and 3_3 and 6_2 again in 5.1.
- **By ear:** the user likes it (2026-12-23). `kEcho` in `Surroundings.cpp` is the overall strength.
- **Seen once:** with 19 copies started right after a build, one crashed inside macOS's own shader cache (`MTLCompilerFSCache`), before its stage had loaded. Not in the game's code, and not again since.

### Switches

- `FRONTLINE_REVERB=0` turns it off; `FRONTLINE_REVERB=only` plays the echoes without the sounds.
- `FRONTLINE_SOUND_TRACE=1` also prints `[room]` lines: what was measured, when that changes.

## E5.8: tuning by ear

### Louder guns, and D-Day's own mix (2026-12-23)

The user liked the echoes, wanted gunshots and explosions a bit louder everywhere, and D-Day much louder: it had become quieter.

**What was measured** (loudness as the ear weighs it, in LUFS; 1 is about a dB): the boat ride hadn't changed (−16). From two minutes into 6_1 the beach had lost 0.7 to 1.3, and 6_2 about 0.5, because enemy guns are at their real distance since E5.6. The limiter already held 6_2 down by 5 dB, so turning a gun up only turned everything else down.

- **`content/levels/sound.json`** has each stage's loudness, read as it loads (`platform/src/loudness.mm`). `"default"` is for every stage: guns and blasts +3 dB. 6_1 and 6_2 have their own: everything +6, guns and blasts another +6, and enemy guns heard from half as far again.
- **Guns and blasts** are told apart by event (`BoostOf` in `Placement.cpp`): event 1 but for the grenade's pin; and what's marked loud (thrown weapons' blasts, scripts' sounds 59 and 61, bank 448). With several players too.
- **The squeeze** (`platform/src/sound/master.h`) rounds the tops off before the limiter has to turn everything down: 3 dB everywhere, 6 on D-Day. Without anything asked, the sound is bit for bit as before. The menus have none of this.

| | Before | Now |
|---|---|---|
| 6_1, the boat ride | −15.6 LUFS | −9.6 |
| 6_1, the beach | −8.8 | −4.2 |
| 6_2 | −8.7 | −4.3 |
| 1_1, its loudest three seconds | −7.3 | −5.5 |
| 2_2 | −10.2 | −8.6 |
| 3_3 and 5_1, hardly a shot | −18.4, −19.3 | −18.3, −19.0 |

Runs differ by up to 1 on their own. Another 2 dB on D-Day gained 1 and was mostly rougher.

- **Checked:** the master's test (`tests/limitertest`); restarting after a death on D-Day; the ten test programs, and `smoke.py` on the menus and all 19 stages, and 3_3 and 6_2 again in 5.1.
- **Not checked:** by ear; multiplayer (warping into its maps crashes, as it always has).
- `FRONTLINE_LOUDNESS=<all>,<guns>,<blasts>,<squeeze>,<reach>` instead of the file.

### Muffled machine guns (2026-12-23)

The user: near the bunkers on D-Day the machine guns sound too muffled. **They muffled themselves.** A mounted gun is an object of its own, half a meter in front of its muzzle, so every line from the player to the gunner ended on it. In the first minute at the bunkers that was 44 of 69 shots, in full.

- **Now a shot is heard from its muzzle,** and what's within a meter of it doesn't block it (`How::clear`). It counts for every stage's mounted guns and firing slits.
- **6_1:** none of 38 shots is blocked in full, 4 in part. 1_1's gunners, 42 m off with houses in between, still are.

### Pausing (2026-12-23)

A paused sound held its last sample, so the output froze somewhere, in one try at 22% of full scale, and clicked in and out. A voice whose rate goes to 0 now fades out over 5 ms, and fades in where it was. In 1_1 and 6_2 a pause is silence, exactly.

### Left for later

- **D-Day's own tuning** (the user, 2026-12-23): `content/levels/sound.json` has its loudness; how much walls and distance take is the same for every stage so far (the top of `Surroundings.cpp`), and would have to become a stage's own if 6_1 and 6_2 need less. To listen for: the bunkers' guns again, and voices under the guns.
- **5.1 on real speakers, and multiplayer.**
- **4_1's eleventh speech bank** as a voice ([speech-plan.md](speech-plan.md), Open).
