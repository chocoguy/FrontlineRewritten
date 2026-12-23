// The native mixer (platform/src/sound/; docs/port/native-audio-plan.md): what
// EA's sound driver (game/ea/snd/snddrv.c, game/audio/VoiceDriver.cpp) plays
// through instead of the console's DSP and EA's CPU mixer.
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

// Which mixers run: FRONTLINE_MIXER=old|new|both. Both plays the old ones and
// measures how the new one differs, from the same commands.
enum { NATIVE_MIXER_OLD, NATIVE_MIXER_NEW, NATIVE_MIXER_BOTH };
int NativeSoundMixer(void);

// Starts a voice, silent until its volume and pan are set; what it played stops.
void NativeSoundStart(int voice, const NativeSound* sound);
// Ramps are in 1/32000 s; 0 changes at once. A stop's fades the last sample out.
void NativeSoundStop(int voice, int ramp);
void NativeSoundVolume(int voice, float volume, int ramp);
void NativeSoundPan(int voice, const float pan[NATIVE_SPEAKERS], int ramp);
void NativeSoundRate(int voice, double rate);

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

// NATIVE_MIXER_BOTH: 160 frames the old mixers made of voices first..end-1, to
// compare with the new one's; a voice that ended in them; a position they gave.
void NativeSoundCompare(int first, int end, const int* left, const int* right, const int* surround);
void NativeSoundCompareEnd(int voice);
void NativeSoundComparePosition(int voice, int position);

#ifdef __cplusplus
}
#endif

#endif
