// Rewritten: GP24, an enemy's taunt as the player dies (docs/port/speech-plan.md,
// "Death taunts"). On the beach of D-Day the player's own script calls for a
// medic just before he dies; no other stage says a thing. Here the nearest living
// enemy within kReach says one of lines.json's "deathTaunts" from where he
// stands; with nobody that near, it's heard right at the player, as the medic
// line is. Like that line it fades with everything else while the screen does.
// Single player, missions 1 to 5: D-Day (6) keeps what the disc has.
//
// The phrases come from a shuffled bag, so all are heard before one comes back,
// and one of a phrase's recordings at random. The next one is drawn, and its bank
// loaded, as the level starts and at each restart: a load takes 20 to 40 ms, too
// long for the moment he's shot. A bank loaded stays for the stage.
//
// A phrase may have a subtitle of its own ("text"): the disc has no recording that
// says it, so the nearest one is heard and the text is all there is to it. It's
// shown whether Subtitles is on or not, as the disc's own lines marked so are.
//
// FRONTLINE_DEATH_TEST=<s>[:<phrase>[.<recording>]][,...] kills the player <s>
// seconds after he appears (each time counts from the level's last start), by a
// hit his script takes for a blast; the taunt is then the phrase given (from 1,
// in lines.json's order) and its recording (from 1). FRONTLINE_SPEECH_TRACE=1
// prints who says what, and the sample that played.

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "ai/enhanced/AIInternal.h"
#include "ai/enhanced/EnhancedAI.h"
#include "audio/Speak.h"
#include "ea/snd/aems.h"
#include "frontline/speech.h"
#include "player/PlayerObject.h"
#include "script/ScriptEvents.h"
#include "script/ScriptGameObject.h"
#include "script/ScriptObject.h"
#include "script/ScriptTypes.h"
#include "ui/ShellMenu.h"
#include "world/imports/Imports.h"

namespace nai {
namespace {

const float kReach = 30.0f;  // m: an enemy this near says it himself
const int kDDay = 6;         // the mission that's left as it is

int s_bag[NATIVE_DEATH_TAUNT_PHRASES];  // phrases still to be said
int s_inBag;
int s_last = -1;
int s_nextPhrase = -1, s_nextLine;  // drawn and its bank loaded

struct Test {
    float at;
    int phrase, recording;  // from 1; 0 any
};
Test s_tests[16];
int s_numTests = -1;
int s_nextTest;
int s_wantPhrase, s_wantRecording;
float s_startedAt;
const CAIObject* s_player;

// The taunt just begun's own subtitle, until its sample starts, and its bank.
const char* s_ownText;
int s_ownTextBank;

// The trace: the taunt's bank, until its sample starts.
int s_heardBank;
unsigned s_heardSerial;

ISceneNode* NodeOf(const CAIObject* ai) {
    BSObject* script = ScriptOf(ai);
    return script != NULL && script->m_gameObject != NULL ? script->m_gameObject->GetSceneNode() : NULL;
}

State* NearestEnemy(const Vec3& at, float* distance) {
    State* best = NULL;
    *distance = kReach;
    for (int i = 0; i < NumStates(); i++) {
        State* s = StateAt(i);
        if (!s->soldier || !s->hostile || !Alive(s->ai) || NodeOf(s->ai) == NULL) {
            continue;
        }
        Vec3 p = ToVec(s->ai->m_position);
        float dx = p.x - at.x, dy = p.y - at.y, dz = p.z - at.z;
        float d = sqrtf(dx * dx + dy * dy + dz * dz);
        if (d < *distance) {
            *distance = d;
            best = s;
        }
    }
    return best;
}

// Fills the bag in a new order. Not from the AI's Random, which starts the same
// in every run of a level; the last phrase said isn't the first to come out.
void FillBag(int count) {
    for (int i = 0; i < count; i++) {
        s_bag[i] = i;
    }
    for (int i = count - 1; i > 0; i--) {
        int j = (int)arc4random_uniform((unsigned)i + 1);
        int t = s_bag[i];
        s_bag[i] = s_bag[j];
        s_bag[j] = t;
    }
    if (count > 1 && s_bag[count - 1] == s_last) {
        s_bag[count - 1] = s_bag[0];
        s_bag[0] = s_last;
    }
    s_inBag = count;
}

void Draw(const NativeDeathTaunt* phrases, int count) {
    if (s_inBag == 0) {
        FillBag(count);
    }
    s_nextPhrase = s_last = s_bag[--s_inBag];
    s_nextLine = (int)arc4random_uniform((unsigned)phrases[s_nextPhrase].numLines);
}

bool SayTaunt(const NativeDeathTaunt& said, int recording, int phrase, ISceneNode* speaker, const State* enemy,
              float distance) {
    const NativeDeathTauntLine& line = said.lines[recording];
    const NativeSpeechSource& src = line.source;
    const unsigned long long began = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    const int route = frontline::imports::LoadSpeechBankNow(src.mission, src.stage, src.bank);
    const double took = (clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - began) * 1e-6;
    if (route == frontline::imports::kSpeechMissing) {
        return false;
    }
    const int bankId = route >= 0 ? SNDAEMS_NativeDonorBankId(route) : 2333;  // the stage's own ScrBnk
    SNDAEMS_NativeLastPlay.watch = bankId;
    const unsigned serial = SNDAEMS_NativeLastPlay.serial;
    s_ownTextBank = bankId;
    s_ownText = said.text[0] != 0 ? said.text : NULL;
    int handle;
    if (src.event == 15) {
        handle = frontline::speech::ShoutLine(speaker, route, src.category, src.variant);
    } else {
        frontline::speech::Line from = {src.mission, src.stage, src.bank, src.category, src.variant};
        handle = frontline::speech::Speak(speaker, from);
    }
    if (handle == -1) {
        s_ownText = NULL;
    }
    if (frontline::speech::Tracing()) {
        fprintf(stderr, "[death] phrase %d, line %s (%.2f s), by ", phrase + 1, line.id, line.seconds);
        if (enemy != NULL) {
            fprintf(stderr, "%p %.1f m away", (void*)enemy->ai, distance);
        } else {
            fprintf(stderr, "nobody (no enemy within %.0f m)", kReach);
        }
        fprintf(stderr, ": handle %d, bank %s in %.1f ms\n", handle, route >= 0 ? "borrowed" : "the stage's", took);
        s_heardBank = bankId;
        s_heardSerial = serial;
    } else {
        SNDAEMS_NativeLastPlay.watch = 0;
    }
    return handle != -1;
}

void ReadTests() {
    s_numTests = 0;
    for (const char* p = getenv("FRONTLINE_DEATH_TEST"); p != NULL && *p != 0 && s_numTests < 16;) {
        Test& t = s_tests[s_numTests];
        t.phrase = t.recording = 0;
        if (sscanf(p, "%f:%d.%d", &t.at, &t.phrase, &t.recording) < 1) {
            fprintf(stderr, "[death] FRONTLINE_DEATH_TEST: can't read \"%s\"\n", p);
            return;
        }
        s_numTests++;
        p = strchr(p, ',');
        p = p != NULL ? p + 1 : NULL;
    }
}

}  // namespace

void DeathTauntThink(CAIObject* player) {
    if (s_heardBank != 0 && SNDAEMS_NativeLastPlay.serial != s_heardSerial) {
        fprintf(stderr, "[death] heard: patch %d of bank id %d\n", SNDAEMS_NativeLastPlay.patch,
                SNDAEMS_NativeLastPlay.bankId);
        s_heardBank = 0;
        SNDAEMS_NativeLastPlay.watch = 0;
    }
    if (s_numTests < 0) {
        ReadTests();
    }
    CPlayerObject* p = Player();
    if (s_nextTest >= s_numTests || p == NULL || p->m_dead || p->m_pScriptObject == NULL) {
        s_player = NULL;  // the next start counts again
        return;
    }
    if (s_player != player) {
        s_player = player;
        s_startedAt = Now();
    }
    const Test& t = s_tests[s_nextTest];
    if (Now() - s_startedAt < t.at) {
        return;
    }
    s_nextTest++;
    s_wantPhrase = t.phrase;
    s_wantRecording = t.recording;
    BS_STRUCT_HitByBulletInfo_struct* hit =
        (BS_STRUCT_HitByBulletInfo_struct*)BSEventGetEventMemoryBlock(sizeof(BS_STRUCT_HitByBulletInfo_struct));
    memset(hit, 0, sizeof(*hit));
    hit->m_damage = 1000;
    hit->m_bulletType = 5;
    fprintf(stderr, "[death] test: the player is hit\n");
    BSObjectTriggerEvent(p->m_pScriptObject, 0x2B, hit, NULL, false);
}

}  // namespace nai

const char* NativeDeathTauntSubtitle() {
    using namespace nai;
    if (s_ownText == NULL || SNDAEMS_NativeStarting != s_ownTextBank) {
        return NULL;
    }
    const char* text = s_ownText;
    s_ownText = NULL;
    return text;
}

void NativeDeathTaunts() {
    using namespace nai;
    if (g_bInMultiplayerMode || g_Shell.Get_currentMission() == kDDay) {
        return;
    }
    CPlayerObject* player = Player();
    int count = 0;
    const NativeDeathTaunt* phrases = NativeSpeechDeathTaunts(&count);
    if (player == NULL || count == 0) {
        return;
    }
    CVector3 at;
    player->GetPosition(at);
    float distance = 0.0f;
    State* enemy = NearestEnemy(Vec3(at.x, at.y, at.z), &distance);
    ISceneNode* speaker = enemy != NULL ? NodeOf(enemy->ai) : player;
    // The director starts nothing over it.
    NativeSpeechSceneLine();
    if (s_wantPhrase > 0 && s_wantPhrase <= count) {
        const NativeDeathTaunt& phrase = phrases[s_wantPhrase - 1];
        const int line = s_wantRecording > 0 && s_wantRecording <= phrase.numLines ? s_wantRecording - 1 : 0;
        SayTaunt(phrase, line, s_wantPhrase - 1, speaker, enemy, distance);
        s_wantPhrase = 0;
        return;
    }
    // One whose bank can't be loaded is passed over.
    bool said = false;
    for (int tries = 0; tries < count && !said; tries++) {
        if (s_nextPhrase < 0) {
            Draw(phrases, count);
        }
        said = SayTaunt(phrases[s_nextPhrase], s_nextLine, s_nextPhrase, speaker, enemy, distance);
        s_nextPhrase = -1;
    }
}

void NativeDeathTauntsPrepare(int mission, bool multiplayer, bool restart) {
    using namespace nai;
    int count = 0;
    s_ownText = NULL;  // (the last one never started)
    if (multiplayer || mission == kDDay) {
        return;
    }
    const NativeDeathTaunt* phrases = NativeSpeechDeathTaunts(&count);
    if (count == 0) {
        return;
    }
    if (s_nextPhrase < 0) {
        Draw(phrases, count);
    }
    const NativeSpeechSource& src = phrases[s_nextPhrase].lines[s_nextLine].source;
    if (restart) {
        frontline::imports::LoadSpeechBankNow(src.mission, src.stage, src.bank);
    } else {
        frontline::speech::NeedBank(src.mission, src.stage, src.bank);
    }
}

void NativeDeathTauntsKeep(NativeDeathTauntsSaid& said) {
    using namespace nai;
    static_assert(sizeof(s_bag) <= sizeof(said.bag));
    memset(&said, 0, sizeof(said));
    memcpy(said.bag, s_bag, sizeof(s_bag));
    said.inBag = s_inBag;
    said.last = s_last;
    said.drawn = s_nextPhrase >= 0;
}

void NativeDeathTauntsPutBack(const NativeDeathTauntsSaid& said, int mission) {
    using namespace nai;
    if (said.drawn && said.inBag == s_inBag && said.last == s_last) {
        return;  // nothing was said since
    }
    memcpy(s_bag, said.bag, sizeof(s_bag));
    s_inBag = said.inBag;
    s_last = said.last;
    s_nextPhrase = -1;
    NativeDeathTauntsPrepare(mission, false, true);
}
