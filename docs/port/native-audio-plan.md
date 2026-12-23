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
| E5.4 | Sounds stay put when the player turns | |
| E5.5 | A stage's speech banks load up front (left from E4) | |
| E5.6 | Walls and distance | |
| E5.7 | Reverb by place | |
| E5.8 | Tuning by ear, docs (an ADR, 0009) | |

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
- **Speech banks stay in main memory,** not in the sound pool as the plan assumed. A stage's ten at most come to about 4 MB (E5.5).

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
