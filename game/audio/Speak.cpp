// Rewritten: speech lines said by soldiers (see Speak.h).

#include "audio/Speak.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio/Sound.h"
#include "audio/SoundSchedule.h"
#include "audio/SoundTable.h"
#include "math/Vector.h"
#include "world/Scene.h"
#include "world/imports/Imports.h"
#include "frontline/overlay.h"
#include "ea/real.h"
#include "ea/snd/aems.h"

extern SoundSchedule g_SoundSchedule;

namespace frontline {
namespace speech {
namespace {

enum {
    kScriptBankId = 2333,  // every stage's ScrBnk
    kPitch = 4096,        // 1.0, as the disc's dialogue entries
    kVolume = 30000,      // the disc's dialogue uses 26000-32000
    kRangeScale = 256,    // 1.0
};

int Trace(ISceneNode* speaker, const Line& line, int route, int handle) {
    if (Tracing()) {
        fprintf(stderr, "[speech] %p says %d_%d bank %d line %d:%d%s: handle %d\n", (void*)speaker, line.mission,
                line.stage, line.bank, line.category, line.variant, route >= 0 ? " (borrowed)" : "", handle);
    }
    return handle;
}

}  // namespace

bool Tracing() {
    static const bool on = [] {
        const char* env = getenv("FRONTLINE_SPEECH_TRACE");
        return env != NULL && strcmp(env, "0") != 0;
    }();
    return on;
}

void NeedBank(int mission, int stage, int bank) {
    NativeImport im;
    memset(&im, 0, sizeof(im));
    im.kind = NATIVE_IMPORT_SPEECH;
    im.fromMission = mission;
    im.fromStage = stage;
    im.weaponType = -1;
    im.bank = bank;
    imports::AddImport(im);
}

bool CanSay(const Line& line) {
    return imports::SpeechRoute(line.mission, line.stage, line.bank) != imports::kSpeechMissing;
}

int Speak(ISceneNode* speaker, const Line& line, int volume) {
    if (speaker == NULL || line.variant < 0 || line.variant > 127 || line.category < 1 || line.category > 10) {
        return -1;
    }
    int route = imports::SpeechRoute(line.mission, line.stage, line.bank);
    if (route == imports::kSpeechMissing) {
        if (Tracing()) {
            fprintf(stderr, "[speech] %d_%d bank %d isn't loaded: line %d:%d not said\n", line.mission, line.stage,
                    line.bank, line.category, line.variant);
        }
        return -1;
    }
    CVector3 pos;
    speaker->GetPosition(pos);
    CSoundTable::SSoundParms parms;
    memset(&parms, 0, sizeof(parms));
    parms.m_variantMin = (s8)line.variant;
    parms.m_variantMax = (s8)line.variant;
    parms.m_category = (s8)line.category;
    parms.m_altEvent = line.bank != 0;  // event 0xE: the Load banks' module 4071
    parms.m_positional = 1;
    parms.m_scheduled = 1;  // follows the speaker
    parms.m_randomMin = kPitch;
    parms.m_randomMax = kPitch;
    parms.m_volume = (s16)(volume > 0 ? volume : kVolume);
    parms.m_rangeScale = kRangeScale;
    // PlayScriptedSound makes the speaker the one whose face the line moves.
    imports::RouteNextSound(route >= 0 ? route : -1);
    return Trace(speaker, line, route, PlayScriptedSound(speaker, pos, parms, -1, NULL));
}

void Audition(int mission, int stage, int bank, int patch, bool stop, char* status, int size) {
    static int s_handle = -1;
    if (s_handle >= 0) {
        SNDSYS_entercritical();
        SNDstop(s_handle);
        SNDSYS_leavecritical();
        s_handle = -1;
    }
    if (stop) {
        snprintf(status, size, "stopped");
        return;
    }
    int route = imports::SpeechRoute(mission, stage, bank);
    if (route == imports::kSpeechMissing) {
        route = imports::LoadSpeechBankNow(mission, stage, bank);
    }
    if (route == imports::kSpeechMissing) {
        snprintf(status, size, "%d_%d bank %d couldn't be loaded (too many banks? restart the stage)", mission, stage,
                 bank);
        return;
    }
    int bankId = route >= 0 ? SNDAEMS_NativeDonorBankId(route) : kScriptBankId;
    MODULEBANK* found = NULL;
    for (int b = 0; b < SNDAEMS_BANKSLOTS && found == NULL; b++) {
        if (sndaems.banks != NULL && sndaems.banks[b] != NULL && sndaems.banks[b]->bankId == bankId) {
            found = sndaems.banks[b];
        }
    }
    if (found == NULL || found->rt == NULL) {
        snprintf(status, size, "%d_%d bank %d isn't among the sound banks", mission, stage, bank);
        return;
    }
    SNDPLAYOPTS opts;
    SNDplaysetdef(&opts);
    AEMS_ClearObject();  // no face to move
    SNDSYS_entercritical();
    s_handle = SNDBANK_play(found->rt->sfxBank, patch, &opts);
    SNDSYS_leavecritical();
    if (s_handle < 0) {
        snprintf(status, size, "%d_%d bank %d has no sample %d (%d)", mission, stage, bank, patch, s_handle);
        s_handle = -1;
        return;
    }
    snprintf(status, size, "playing %d_%d:%d:%d%s", mission, stage, bank, patch, route >= 0 ? " (borrowed)" : "");
    if (Tracing()) {
        fprintf(stderr, "[speech] audition: %s\n", status);
    }
}

void Hush(int handle) {
    if (handle != -1) {
        g_SoundSchedule.RemoveSound(handle, true);
    }
}

}  // namespace speech
}  // namespace frontline
