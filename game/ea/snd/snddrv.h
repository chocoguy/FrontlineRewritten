// EA sound library driver (snddrv.c) over the native mixer (frontline/sound.h):
// what's left of the GameCube's is the queue of transfers to ARAM.
#ifndef _EA_SND_SNDDRV_H_
#define _EA_SND_SNDDRV_H_

#include "ea/snd/sndi.h"
#include <dolphin/ar.h>
#include <dolphin/os.h>

// What the mixer's voice of the same number plays.
struct SNDDRVVOICE {
    bool active;  // started, and not yet stopped or freed
    bool xa;      // a stream's packets are EA-XA, not PCM16
    s8 player;    // the packet player feeding it, or -1
    u8 channel;   // which of its sound's channels it is
    int freed;    // a stream's samples given back to its player
    int event;    // the AEMS event that started its sound, -1 none (audio/Placement.h)
    s8 place;     // which of the event's places it's at, -1 none
    u16 azimuth;  // as last panned
    float gain;   // what the walls and the distance leave of it, and how much louder it is made
    float cutoff;
    float echo;   // how much of it the room echoes
    int late;     // ticks its sound started late by; it stops as late
    u32 stopAt;   // sndgs.serverTicks to stop at, once asked; 0 not yet
};

// A queued ARAM transfer. size 0x40
struct SNDDRVDMA {
    /* 0x00 */ s32 id;  // -1: free
    /* 0x04 */ ARQRequest req;
    /* 0x24 */ u32 priority;
    /* 0x28 */ u32 src;
    /* 0x2C */ u32 dst;
    /* 0x30 */ u32 len;
    /* 0x34 */ u32 time;  // sndgs.serverTicks when posted
    /* 0x38 */ u8 unk_0x38[8];
};

struct SNDDRV {
    SNDDRVVOICE voices[64];
    OSThread thread;
    OSThreadQueue queue;
    s32 ticks;  // of the clock, not yet served
    u8 stack[0x8000];
    u32 dmaId;
    SNDDRVDMA dma[64];
    OSMutex mutex;
};

extern SNDDRV snddrv;

// The sound setting: mono, or stereo, or 5.1 where the output has it. At once.
void SNDDRV_setoutput(bool mono, bool surround);
// Stops a sound at once, a late one too: its samples are going.
void SNDDRV_stopnow(int handle);

#endif
