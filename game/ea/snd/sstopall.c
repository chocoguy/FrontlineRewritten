#include "ea/snd/sndi.h"
#include "ea/snd/snddrv.h"

extern "C" void SNDstopall(void) {
    SNDSYS_entercritical();
    for (int i = 0; i < sndgs.numVoices; i++) {
        SNDDRV_stopnow(sndgs.voices[i].handle);
    }
    SNDSYS_leavecritical();
}
