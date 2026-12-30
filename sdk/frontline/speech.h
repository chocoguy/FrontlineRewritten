// The speech director's lines (docs/port/phase2-status.md, "S3"): the tags in
// content/speech/lines.json and how the game says each line,
// content/speech/addresses.json (written by tools/speech.py addresses). The
// platform reads both (platform/src/speech.mm) and hands the game the lines
// that fit a stage; the game's director (game/ai/enhanced/SpeechDirector.cpp)
// loads their banks and decides who says what.
#ifndef _NATIVE_SPEECH_H_
#define _NATIVE_SPEECH_H_

#ifdef __cplusplus
extern "C" {
#endif

#define NATIVE_SPEECH_MAX_LINES 400
#define NATIVE_SPEECH_MAX_SOURCES 8
#define NATIVE_SPEECH_MAX_VOICE_SETS 16
#define NATIVE_SPEECH_NAME 24

// Where a line is: stage <mission>_<stage>'s bank `bank` (0 its ScrBnk, n
// Load<n>.abk), said as AEMS event `event` (7 or 0xE) {category, variant}; or
// one only a voice set has: event 15, `variant` its patch.
typedef struct {
    int mission, stage, bank;
    int event, category, variant;
} NativeSpeechSource;

typedef struct {
    char id[NATIVE_SPEECH_NAME];        // <stage>:<bank>:<patch>
    char category[NATIVE_SPEECH_NAME];  // lines.json "categories"
    int ranks;                          // a bit per NATIVE_RANK_* that may say it
    int chef;                           // fit tag "chef": said only by cooks
    int assigned;                       // given to a soldier by the stage's overlay ("speech")
    int answer;                         // answers another in a written exchange: not said alone
    float seconds;
    int numSources;  // the stage's own first, then the rest in catalog order
    NativeSpeechSource sources[NATIVE_SPEECH_MAX_SOURCES];
} NativeSpeechLine;

// A written exchange (lines.json "conversations") whose every line fits the
// stage: turns in order, each a speaker slot (0 A, 1 B, 2 C) and a line id.
#define NATIVE_SPEECH_MAX_CONVERSATIONS 96
#define NATIVE_SPEECH_MAX_TURNS 8
typedef struct {
    char id[NATIVE_SPEECH_NAME];
    int numTurns;
    int slots[NATIVE_SPEECH_MAX_TURNS];
    char lines[NATIVE_SPEECH_MAX_TURNS][NATIVE_SPEECH_NAME];
} NativeSpeechConversation;

// A composed exchange (lines.json "patterns"): a line of `first`, then one of
// `then` by someone else.
#define NATIVE_SPEECH_MAX_PATTERNS 8
typedef struct {
    char first[NATIVE_SPEECH_NAME];
    char then[NATIVE_SPEECH_NAME];
} NativeSpeechPattern;

typedef struct {
    int numLines;
    NativeSpeechLine lines[NATIVE_SPEECH_MAX_LINES];
    int numConversations;
    NativeSpeechConversation conversations[NATIVE_SPEECH_MAX_CONVERSATIONS];
    int numPatterns;
    NativeSpeechPattern patterns[NATIVE_SPEECH_MAX_PATTERNS];
    // lines.json "sceneScripts": name parts (any case) of scripts whose
    // soldiers act in a scene of their own (never picked for chatter).
    int numSceneScripts;
    char sceneScripts[24][NATIVE_SPEECH_NAME];
    // The stage's Load banks with a whole voice set (event 15): each a voice.
    int numVoiceSets;
    int voiceSets[NATIVE_SPEECH_MAX_VOICE_SETS];
    // The Load bank with a character's own shouts (event 15 from variant
    // NATIVE_SPEECH_CHARACTER_VARIANT on: the cooks', Sturmgeist's), 0 if none has.
    int characterBank;
} NativeSpeechTable;
#define NATIVE_SPEECH_CHARACTER_VARIANT 11

// Platform: the lines enemies may say in stage <mission>_<stage>: speaker
// "enemy", a category that's reused (not story, pa or civilian), every fit
// tag the stage's (a number: the stage's mission folder), and not a line the
// stage's own scripts already say; and, whatever their tags, the lines the
// stage's overlay gives its soldiers (assigned). NULL without the files or if
// they're malformed (logged). Read again each call; valid until the next call.
const NativeSpeechTable* NativeSpeechLinesFor(int mission, int stage);

// A soldier's own lines (the stage overlay's "speech" block): named as a
// hand-set rank is (frontline/ranks.h NativeRankRecord).
#define NATIVE_SPEECH_MAX_ASSIGNED 16
typedef struct {
    int record;  // the record, or the clone's ordinal (with clone)
    int clone;
    unsigned int classCRC;
    float at[3];
    int only;   // says no other lines
    int voice;  // his shouts' Load bank, 0 the director's choice
    int numLines;
    char lines[NATIVE_SPEECH_MAX_ASSIGNED][NATIVE_SPEECH_NAME];
} NativeSpeechAssignment;

// Platform: stage <mission>_<stage>'s assignments (0 without any). The array
// stays valid until the next call.
int NativeLevelSpeech(int mission, int stage, const NativeSpeechAssignment** out);

// Platform: where the ScrBnk or Load line `id` ("4_1:0:17") is said from, and how long it
// is. 0 if addresses.json hasn't got it.
int NativeSpeechFind(const char* id, NativeSpeechSource* out, float* seconds);

// What an enemy says as the player dies (lines.json "deathTaunts", GP24): the
// phrases, each one or more recordings (lines), each where it can be said from.
// text: the subtitle shown in place of the recordings' own ("" keeps theirs).
#define NATIVE_DEATH_TAUNT_PHRASES 32
#define NATIVE_DEATH_TAUNT_LINES 4
#define NATIVE_DEATH_TAUNT_TEXT 128
typedef struct {
    char id[NATIVE_SPEECH_NAME];
    float seconds;
    NativeSpeechSource source;
} NativeDeathTauntLine;
typedef struct {
    char text[NATIVE_DEATH_TAUNT_TEXT];
    int numLines;
    NativeDeathTauntLine lines[NATIVE_DEATH_TAUNT_LINES];
} NativeDeathTaunt;

// Platform: the phrases (*count of them; 0 without the files). Read once.
const NativeDeathTaunt* NativeSpeechDeathTaunts(int* count);

#ifdef __cplusplus
}
#endif

#endif
