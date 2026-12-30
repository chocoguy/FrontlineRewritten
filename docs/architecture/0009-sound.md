# 0009: Sound

**Status:** accepted (2026-12-23) · **Covers:** ROADMAP E5. How it was built, measured and checked is in [native-audio-plan.md](../port/native-audio-plan.md).

## Problem

The game's sound ran on GameCube code. EA's event system (AEMS) picked the sounds, an emulated GameCube sound chip mixed most of them, EA's own mixer did the music, streams and speech, and it all came out as one 16-bit, 32 kHz stereo mix on the game's thread. Sounds behind the player were lost in Surround, sounds turned along with him, nothing echoed, and walls and distance hardly mattered.

## Decision

**EA's event system stays, with the levels' sound design in it. Everything below it is one mixer of ours.**

| Layer | Where | What it does |
|---|---|---|
| Events | `game/audio/`, `game/ea/snd/` | The game sends an event; the disc's modules turn it into voices |
| Places | `game/audio/Placement.cpp` | Where each event is, so its voices stay there as the player turns; what kind it is, for its echo and loudness |
| Surroundings | `game/audio/Surroundings.cpp` | What walls and distance do to it, and the room the player is in |
| Driver | `game/ea/snd/snddrv.c` | Gives all that to the event's voices, 100 times a second. The only code that calls the mixer |
| Mixer | `platform/src/sound/` | Voices in float at the device's rate, the room's echoes, the loudness and the limiter |

- **The seam is `sdk/frontline/sound.h`.** The mixer knows voices, volumes, speakers and a room, nothing of the game, so it's tested without it (`tests/mixertest`, `tests/limitertest`).
- **It runs on the output device's thread.** The game's calls are commands in a queue without locks; how far each voice has played comes back the same way. Mixing never waits or allocates ([0002](0002-threads-interrupts-and-time.md)). Without a device the game's clock runs it, since the game waits for sounds to end.
- **5.1 where the output has the speakers,** stereo otherwise. That can change while it plays.
- **1999 mode** puts each voice through an old console's low rate and 4-bit compression first (`platform/src/sound/crunch.h`), always in stereo ([0024](0024-1999-mode.md)).
- **Places are world positions,** kept by event. An event without one is in the player's ear: menus, music, his own gun.
- **Walls, distance and echoes are always on in single player.** With several players, each sound has another listener, so there's only the mixer and the loudness.
- **Every speech bank loads with the stage.** Nothing is read for sound effects during play.
- **How loud a stage is** is content, not code: `content/levels/sound.json`.

## Writing new code

- **A sound with a place:** `PlaceNext(position, player, how)` right before sending its event. `how` says what makes it (which doesn't block it), how near a wall may stand without counting, and whether it's loud, and so heard late from afar.
- **A new kind of event** needs its share of the echoes in `EchoOf`; without one it has none.
- **Freeing samples:** stop their voices with `SNDDRV_stopnow`, then `NativeSoundRelease`. A plain stop may still wait for a sound from afar.
- **Levels start before the world is there:** scripts play sounds while `g_scene.m_world` is still NULL.
- **A new effect** belongs in the mixer if it's about samples, and in `Surroundings.cpp` if it's about the level. The numbers to tune are at the top of that file.

## Checking it

- `frontline_mixertest` (also under the Thread Sanitizer) and `frontline_limitertest`.
- `FRONTLINE_AUDIO_DUMP=<file.wav>` records, headless too. Runs differ, so compare loudness and spectrum, not samples; the raw level hides a lot, since the limiter evens it out.
- `FRONTLINE_SOUND_TRACE=1` says where each sound is, what the walls do to it and what the room is. `FRONTLINE_AUDIO_LOG=1` has the mixer's health.
- To compare by ear: `FRONTLINE_OCCLUSION=0`, `FRONTLINE_DISTANCE=0`, `FRONTLINE_REVERB=0` or `only`, `FRONTLINE_ENEMY_GUNS=middle`, `FRONTLINE_LOUDNESS=0,0,0,0,1`.

## Rejected

- **Replacing AEMS:** the levels' sound design is in its modules, and would have to be made again by ear.
- **Spatial Audio and head tracking:** the user's choice. Each sound's position is known, so it could still be added in place of the panning.
- **Turning the music down for dialogue:** also the user's choice.

## Not covered

- **5.1 on real speakers** hasn't been heard: checked by recording only.
- **Multiplayer** hasn't been tested with any of it.
- **iPhone, iPad and Apple TV** share this code and play since 2026-12-30 ([0026](0026-iphone-and-apple-tv.md)). Surround on an Apple TV hasn't been reported on.
