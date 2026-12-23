// EA's sound driver over the native mixer (frontline/sound.h). snddrv.c's
// SNDPLATFORM_* calls come here when it runs; with FRONTLINE_MIXER=both the
// Mirror* calls send it what the old mixers were just given, in their terms.
#ifndef _GAME_VOICE_DRIVER_H_
#define _GAME_VOICE_DRIVER_H_

#include "ea/snd/sndi.h"
#include "ea/snd/snddrv.h"
#include "frontline/sound.h"

namespace frontline {
namespace voices {

inline bool Native() { return NativeSoundMixer() == NATIVE_MIXER_NEW; }
inline bool Mirroring() { return NativeSoundMixer() == NATIVE_MIXER_BOTH; }

// The driver's calls (`voice` is a sound's first).
void Init();
int Play(SNDIPATCHHEADER* header, void* bank, int voice);
int PlayPackets(int player, int voice, SNDSAMPLEFORMAT* format);
void SetGains(int voice);
void SetRate(int voice);
int Position(int voice);
void Stop(int voice);
// 100 times a second: feeds the streams, frees the voices whose sound ended.
void Serve();

// The DSP's voices: a start (its addresses, in nibbles), a rate as the DSP
// holds it, and a mix update.
void MirrorDspStart(int voice, AXVPB* p, u32 current, u32 loop, u32 end, bool loops);
void MirrorDspRate(int voice, AXVPB* p);
void MirrorDspVolume(int voice, int from, int delta);
void MirrorDspPan(int voice, const int from[3], const int delta[3]);
// The CPU mixer's voices.
void MirrorCpuStart(int voice, SNDIPATCHHEADER* header, void* bank, int channel);
void MirrorCpuStream(int voice);
void MirrorCpuRate(int voice, u32 pitch);
void MirrorCpuGains(int voice, const f32 gains[3]);
// A packet its stream decoder took, whole.
void MirrorPacket(int player, int channel, const u8* data, int samples, bool xa);
// MirrorCpuGains jumps to the gains it's given while a sound is being set up.
void MirrorStarting(bool starting);

}  // namespace voices
}  // namespace frontline

#endif
