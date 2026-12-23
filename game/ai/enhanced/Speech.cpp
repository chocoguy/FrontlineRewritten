// Rewritten: the speech director's tools (game/audio/Speak.h says lines):
//
// The director itself is SpeechDirector.cpp.
//
// FRONTLINE_SPEECH_CATALOG=<file> (S1, run by tools/speech.py catalog): at
// the first AI second, every line the stage's own banks can play is started
// and ended at once, and the patch each one's player picked is written to
// <file>, one JSON object a line: the ScrBnk through event 7, each Load<n>.abk
// through events 0xE and 15, each category 1-10 and each
// variant 0-127 (event 15, which draws within a range: 16 times each of
// variants 1-13). The tool adds the patches' subtitles.
//
// FRONTLINE_SPEECH_TEST=<s>:<m>_<st>:<bank>:<category>:<variant>[-<last>][,...]:
// at AI second <s>, the soldier nearest the player says stage <m>_<st>'s line
// <category>:<variant> of bank <bank> (0: ScrBnk, n: Load<n>.abk), its bank
// loaded at level start; a range says one line every 1.5 s, or every
// FRONTLINE_SPEECH_TEST_STEP s (to find where a bank's lines are: the
// subtitles show in FRONTLINE_SPEECH_TRACE). A trailing "!" says it as a
// script's own line would be (the director then keeps quiet for a while).

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ai/enhanced/AIInternal.h"
#include "ai/enhanced/EnhancedAI.h"
#include "audio/Speak.h"
#include "audio/Sound.h"
#include "ai/SoldierObject.h"
#include "ea/snd/aems.h"
#include "world/imports/Imports.h"
#include "ui/ShellMenu.h"
#include "script/ScriptGameObject.h"
#include "script/ScriptTypes.h"

namespace nai {
namespace {

enum { kMaxTests = 16 };
float s_rangeStep = 1.5f;  // s between the lines of a range (FRONTLINE_SPEECH_TEST_STEP)

struct Test {
    float at;
    frontline::speech::Line line;
    int last;    // the range's last variant
    bool scene;  // said as a script's own line ("!")
};
Test s_tests[kMaxTests];
int s_numTests;

// The test entries; false on a malformed one (the rest are dropped).
bool ReadTests(const char* env) {
    s_numTests = 0;
    for (const char* p = env; p != NULL && *p != 0 && s_numTests < kMaxTests;) {
        Test t;
        int used = 0;
        if (sscanf(p, "%f:%d_%d:%d:%d:%d%n", &t.at, &t.line.mission, &t.line.stage, &t.line.bank, &t.line.category,
                   &t.line.variant, &used) != 6) {
            fprintf(stderr, "[speech] FRONTLINE_SPEECH_TEST: can't read \"%s\"\n", p);
            return false;
        }
        p += used;
        t.last = t.line.variant;
        if (*p == '-') {
            t.last = (int)strtol(p + 1, (char**)&p, 10);
        }
        t.scene = *p == '!';
        s_tests[s_numTests++] = t;
        p = strchr(p, ',');
        p = p != NULL ? p + 1 : NULL;
    }
    return true;
}

ISceneNode* NodeOf(const CAIObject* ai) {
    BSObject* script = ScriptOf(ai);
    return script != NULL && script->m_gameObject != NULL ? script->m_gameObject->GetSceneNode() : NULL;
}

// The living soldier nearest the player.
State* NearestSoldier(CAIObject* player) {
    State* best = NULL;
    float bestD = 1e30f;
    for (int i = 0; i < NumStates(); i++) {
        State* s = StateAt(i);
        if (!s->soldier || !Alive(s->ai) || NodeOf(s->ai) == NULL) {
            continue;
        }
        float d = DistanceXY(ToVec(s->ai->m_position), ToVec(player->m_position));
        if (d < bestD) {
            bestD = d;
            best = s;
        }
    }
    return best;
}

// --- the catalog ----------------------------------------------------------------

enum {
    kDraws = 16,          // event 15's draws per variant
    kMaxVariants = 128,
    kScriptBankId = 2333,  // every stage's ScrBnk
};
FILE* s_catalog;
int s_catalogMission, s_catalogStage;

// Starts and ends one event (routed to `donor`, -1 for the stage's own
// banks); true if a bank player started a patch (SNDAEMS_NativeLastPlay).
bool ProbeOnce(int number, int category, int variant, int donor) {
    int event[10];
    memset(event, 0, sizeof(event));
    event[0] = number;
    event[1] = category;
    event[2] = variant;
    if (number == 15) {
        event[3] = 0;  // azimuth, distance, 0
    } else {
        event[3] = 4096;  // as PlayScriptedSound
        event[7] = 0x61A7;
        event[9] = 0x4000;
    }
    // Only the probed bank's plays count (soldiers' footsteps play meanwhile).
    SNDAEMS_NativeLastPlay.watch = donor >= 0 ? SNDAEMS_NativeDonorBankId(donor) : kScriptBankId;
    unsigned serial = SNDAEMS_NativeLastPlay.serial;
    frontline::imports::RouteNextSound(donor);
    int handle = AEMS_BeginEvent(event);
    for (int pass = 0; pass < 4 && handle >= 0 && SNDAEMS_NativeLastPlay.serial == serial; pass++) {
        SNDAEMS_NativeTick();
    }
    bool played = SNDAEMS_NativeLastPlay.serial != serial;
    if (handle >= 0) {
        AEMS_EndEvent(event, handle);
        // An ended instance goes on its module's next pass (and some modules
        // take one instance at a time).
        SNDAEMS_NativeTick();
        SNDAEMS_NativeTick();
    }
    return played;
}

// A probe that started nothing is tried once more after a few passes (a
// module's instances may all be in use: 3_1's ScrBnk missed two lines).
bool Probe(int number, int category, int variant, int donor) {
    if (ProbeOnce(number, category, variant, donor)) {
        return true;
    }
    for (int pass = 0; pass < 4; pass++) {
        SNDAEMS_NativeTick();
    }
    return ProbeOnce(number, category, variant, donor);
}

void WritePlay(int bank, int number, int category, int variant) {
    const SNDAEMSNATIVEPLAY& p = SNDAEMS_NativeLastPlay;
    fprintf(s_catalog,
            "{\"stage\": \"%d_%d\", \"bank\": %d, \"event\": %d, \"category\": %d, \"variant\": %d, "
            "\"bankId\": %d, \"patch\": %d, \"index\": %d, \"count\": %d, \"result\": %d}\n",
            s_catalogMission, s_catalogStage, bank, number, category, variant, p.bankId, p.patch, p.index, p.count,
            p.result);
}

// One bank's lines through event `number`.
int CatalogEvent(int bank, int number, int donor) {
    int lines = 0;
    for (int category = 1; category <= 10; category++) {
        if (number == 15) {
            // Each patch drawn once is enough (a bitset of the 16384 a bank may name).
            static unsigned char seen[0x4000 / 8];
            memset(seen, 0, sizeof(seen));
            for (int variant = 1; variant <= 13; variant++) {
                for (int d = 0; d < kDraws; d++) {
                    if (Probe(number, category, variant, donor)) {
                        int patch = SNDAEMS_NativeLastPlay.patch & 0x3FFF;
                        if (!(seen[patch >> 3] & (1 << (patch & 7)))) {
                            seen[patch >> 3] |= (unsigned char)(1 << (patch & 7));
                            WritePlay(bank, number, category, variant);
                            lines++;
                        }
                    }
                }
            }
            continue;
        }
        // Every variant: a category may hand ranges of them to different players
        // (variants past a table play its last entry, so only changes are written).
        int lastBank = -1;
        int lastPatch = -1;
        for (int variant = 0; variant < kMaxVariants; variant++) {
            if (Probe(number, category, variant, donor) &&
                (SNDAEMS_NativeLastPlay.bankId != lastBank || SNDAEMS_NativeLastPlay.patch != lastPatch)) {
                lastBank = SNDAEMS_NativeLastPlay.bankId;
                lastPatch = SNDAEMS_NativeLastPlay.patch;
                WritePlay(bank, number, category, variant);
                lines++;
            }
        }
    }
    return lines;
}

void RunCatalog(CAIObject* player) {
    // A face for the lines' lip-sync to move (the sound callbacks need one).
    State* s = NearestSoldier(player);
    if (s != NULL && NodeOf(s->ai) != NULL) {
        AEMS_SetObject(NodeOf(s->ai)->AsSoldierObject());
    }
    // The first event after loading starts no player (seen in 4_1): one to warm up.
    Probe(7, 1, 0, -1);
    int lines = CatalogEvent(0, 7, -1);
    for (int n = 1; n <= frontline::imports::NumLoadBanks(); n++) {
        int donor = frontline::imports::LoadBankRoute(n);
        if (donor < 0) {
            continue;
        }
        lines += CatalogEvent(n, 14, donor);
        lines += CatalogEvent(n, 15, donor);
    }
    SNDAEMS_NativeLastPlay.watch = 0;
    fclose(s_catalog);
    s_catalog = NULL;
    fprintf(stderr, "[speech] catalog of %d_%d: %d plays written\n", s_catalogMission, s_catalogStage, lines);
}

// --- the stage's own Load banks ---------------------------------------------------

// FRONTLINE_SPEECH_BANKS=1: takes the stage's Load banks in turn, as its
// LoadOneShotSound triggers do, and shouts each of event 15's categories with
// no route, as a script would. Each line says what played.
void RunBanks(float now) {
    static const bool s_on = getenv("FRONTLINE_SPEECH_BANKS") != NULL;
    static int s_bank, s_category, s_said;
    static float s_next = 3.0f;
    if (!s_on || s_bank < 0 || now < s_next) {
        return;
    }
    int mission = g_Shell.Get_currentMission();
    int stage = g_Shell.Get_currentStage();
    if (s_category == 0) {
        if (s_bank > 0) {
            fprintf(stderr, "[banks] %d_%d Load%d: %d of 8 shouts played\n", mission, stage, s_bank, s_said);
        }
        if (++s_bank > frontline::imports::NumLoadBanks()) {
            fprintf(stderr, "[banks] %d_%d done\n", mission, stage);
            s_bank = -1;
            return;
        }
        UseSpeechBank(s_bank);
        s_category = 1;
        s_said = 0;
    }
    SNDAEMS_NativeLastPlay.watch = 0;
    int event[6] = {15, s_category, 1, 0, 0, 0};
    const unsigned serial = SNDAEMS_NativeLastPlay.serial;
    const int handle = AEMS_BeginEvent(event);
    for (int pass = 0; pass < 4 && handle >= 0 && SNDAEMS_NativeLastPlay.serial == serial; pass++) {
        SNDAEMS_NativeTick();
    }
    const SNDAEMSNATIVEPLAY& p = SNDAEMS_NativeLastPlay;
    const bool played = p.serial != serial;
    s_said += played;
    fprintf(stderr, "[banks] %d_%d Load%d category %d: %s bank id %d patch %d index %d of %d\n", mission, stage, s_bank,
            s_category, played ? "played" : "nothing;", p.bankId, p.patch, p.index, p.count);
    if (handle >= 0) {
        AEMS_EndEvent(event, handle);
        SNDAEMS_NativeTick();
        SNDAEMS_NativeTick();
    }
    s_category = s_category == 8 ? 0 : s_category + 1;
    s_next = now + 0.05f;
}

}  // namespace

void SpeechThink(float now, CAIObject* player) {
    RunBanks(now);
    if (s_catalog != NULL && now >= 1.0f) {
        RunCatalog(player);
    }
    SpeechDirectorThink(now, player);
    DeathTauntThink(player);
    for (int k = 0; k < s_numTests; k++) {
        Test& t = s_tests[k];
        if (t.at <= 0.0f || now < t.at || t.line.variant > t.last) {
            continue;
        }
        State* s = NearestSoldier(player);
        if (s == NULL) {
            Trace("speech test: no soldier to speak");
        } else {
            Trace("speech test: %p (rank %d, %.1f m from the player) says %d_%d bank %d line %d:%d", s->ai, s->rank,
                  DistanceXY(ToVec(s->ai->m_position), ToVec(player->m_position)), t.line.mission, t.line.stage,
                  t.line.bank, t.line.category, t.line.variant);
            frontline::speech::Speak(NodeOf(s->ai), t.line, 0, t.scene);
        }
        t.line.variant++;
        t.at = t.line.variant <= t.last ? now + s_rangeStep : 0.0f;
    }
}

}  // namespace nai

void NativeSpeechDirectorLevelStart(int mission, int stage, bool multiplayer);  // SpeechDirector.cpp

void NativeSpeechLevelStart(int mission, int stage, bool multiplayer) {
    nai::s_numTests = 0;
    const char* catalog = getenv("FRONTLINE_SPEECH_CATALOG");
    // The director stays off while the catalog maps the stage's own banks.
    NativeSpeechDirectorLevelStart(mission, stage, multiplayer || catalog != NULL);
    if (!multiplayer && catalog != NULL && nai::s_catalog == NULL) {
        nai::s_catalog = fopen(catalog, "w");
        if (nai::s_catalog == NULL) {
            fprintf(stderr, "[speech] can't write %s\n", catalog);
        } else {
            nai::s_catalogMission = mission;
            nai::s_catalogStage = stage;
        }
    }
    NativeDeathTauntsPrepare(mission, multiplayer || catalog != NULL, false);
    const char* env = getenv("FRONTLINE_SPEECH_TEST");
    if (multiplayer || env == NULL || !nai::ReadTests(env)) {
        return;
    }
    const char* step = getenv("FRONTLINE_SPEECH_TEST_STEP");
    nai::s_rangeStep = step != NULL && atof(step) > 0.0 ? (float)atof(step) : 1.5f;
    for (int k = 0; k < nai::s_numTests; k++) {
        const frontline::speech::Line& line = nai::s_tests[k].line;
        frontline::speech::NeedBank(line.mission, line.stage, line.bank);
    }
}
