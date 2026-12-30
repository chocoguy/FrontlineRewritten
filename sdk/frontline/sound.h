// The native mixer (platform/src/sound/; docs/port/native-audio-plan.md): what
// EA's sound driver (game/ea/snd/snddrv.c) plays through. It runs on the output
// device's thread.
//
// A voice is a number below NATIVE_SOUND_VOICES, the library's own. It plays
// one channel: a sample in memory, or a stream the game feeds. Calls queue
// commands that the mixer carries out, in order, before it mixes its next
// block, so they come from the game's threads only (one runs at a time).
//
// A sample's memory must stay until the mixer has let go of it: stop its
// voices, then call NativeSoundRelease before freeing it.
#ifndef _NATIVE_SOUND_H_
#define _NATIVE_SOUND_H_

#ifdef __cplusplus
extern "C" {
#endif

#define NATIVE_SOUND_VOICES 64

enum {
    NATIVE_SPEAKER_LEFT,
    NATIVE_SPEAKER_RIGHT,
    NATIVE_SPEAKER_CENTER,
    NATIVE_SPEAKER_SUB,
    NATIVE_SPEAKER_BACK_LEFT,
    NATIVE_SPEAKER_BACK_RIGHT,
    NATIVE_SPEAKERS
};

enum {
    NATIVE_SOUND_ADPCM,   // DSP ADPCM: 8-byte blocks of a header and 14 samples
    NATIVE_SOUND_XA,      // EA-XA: 15-byte blocks of a header and 28 samples; doesn't loop
    NATIVE_SOUND_STREAM,  // fed by NativeSoundFeed; plays silence while it has nothing, until stopped
};

typedef struct {
    int format;
    const void* data;
    int samples;
    int start;               // the first sample played; below 0, that many of silence first
    int loopStart, loopEnd;  // loopEnd is the loop's last sample; below 0, no loop
    double rate;             // samples a second
    short coefs[16];         // ADPCM
    short loopHistory[2];    // ADPCM: the two samples before loopStart, the later first
} NativeSound;

// Opens the output (the first time) and from then on calls `tick` 100 times a
// second, as an interrupt on the game's threads. NULL: no more.
void NativeSoundClock(void (*tick)(void));

// Starts a voice, silent until its volume and pan are set; what it played stops.
void NativeSoundStart(int voice, const NativeSound* sound);
// Ramps are in 1/32000 s; 0 changes at once. A stop's fades the last sample out.
void NativeSoundStop(int voice, int ramp);
void NativeSoundVolume(int voice, float volume, int ramp);
void NativeSoundPan(int voice, const float pan[NATIVE_SPEAKERS], int ramp);
void NativeSoundRate(int voice, double rate);
// What's above `cutoff` (Hz) fades, 12 dB an octave; from NATIVE_SOUND_OPEN on
// nothing does, as when a voice starts.
#define NATIVE_SOUND_OPEN 20000.0f
void NativeSoundTone(int voice, float cutoff, int ramp);
// How much of the voice, after its volume, the room below echoes; 0 as it starts.
void NativeSoundSend(int voice, float send, int ramp);

// The room the sounds are in. A change is smooth, and what rings from the last
// one rings on.
typedef struct {
    float level;   // the echoes' power as an amplitude: 1 is as loud as the sound itself; 0 for none
    float decay;   // seconds till they're 60 dB down
    float bright;  // at 5 kHz, that much of it (0 to 1)
    float size;    // m between its walls
    int mono;
} NativeRoom;
void NativeSoundRoom(const NativeRoom* room);

// How loud a stage is (content/levels/sound.json; platform/src/loudness.mm).
typedef struct {
    float all;      // gain for everything
    float guns;     // for shots, on top; and for explosions
    float blasts;
    float squeeze;  // how far past full scale tops are rounded off, before the limiter turns all down
    float reach;    // enemy guns are heard from that much farther off
} NativeLoudness;
void NativeLoudnessFor(int mission, int stage, NativeLoudness* out);
// The mixer's part of it: the first and the fourth (1 and 1: as it comes).
void NativeSoundMaster(float gain, float squeeze);

// Asks for 5.1 when the output has the speakers for it, or for stereo (1999 mode
// is always in stereo). How many
// speakers there are now: 2, or NATIVE_SPEAKERS. That changes on its own, with
// the device; what plays keeps the pan it has, so set it again then. (A pan for
// six is folded where there are two.)
void NativeSoundSurround(int on);
int NativeSoundSpeakers(void);
// The six speakers' pan for a sound at an azimuth: 0 ahead, 0x4000 right.
void NativeSoundPanAround(int azimuth, float pan[NATIVE_SPEAKERS]);

// Streams: how many samples there is room for, and a packet of samples to play
// after those fed before: big-endian PCM16, or EA-XA (the two samples before it,
// the later first, then its blocks). It's decoded at once.
int NativeSoundSpace(int voice);
void NativeSoundFeed(int voice, const void* packet, int samples, int xa);

// Whether the voice's sound has played to its end, and the sample it's at (a
// stream's: how many it has played).
int NativeSoundEnded(int voice);
int NativeSoundPosition(int voice);

// Returns once no stopped voice's sample is read any more.
void NativeSoundRelease(void);

// The sample memory (ARAM) at an address.
const void* NativeSoundMemory(unsigned int aram);

#ifdef __cplusplus
}
#endif

#endif
