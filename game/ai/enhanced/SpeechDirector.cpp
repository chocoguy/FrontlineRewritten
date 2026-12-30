// Rewritten: the speech director's core (speech plan S3; the lines are
// content/speech/lines.json, read through frontline/speech.h).
//
// At level start (single player, unless FRONTLINE_SPEECH=0):
// - Voices: up to kVoices of the stage's Load banks with a whole voice set
//   (event 15: pain, death, combat shout, cover, grenade, suspicious, melee,
//   alarm), each recorded by a different man, are loaded as donor banks.
//   Only the stage's own: every Load bank of a stage lays its set out the same
//   way, which the soldier scripts' own event-15 shouts rely on.
// - Lines: the lines.json lines that fit the stage (frontline/speech.h says
//   which), each said from its first source whose bank is loaded: the stage's
//   own banks are loaded anyway; other stages' are loaded as donors, up to
//   kLineBanks, picked greedily by how many lines (weighted by how scarce their
//   category is) each one adds. A line only voice sets have (event 15) is said
//   from a bank that's there for another reason: none is loaded for it, unless
//   the overlay gives it to a soldier.
//
// While the level runs:
// - Every hostile soldier gets a voice, the one fewest living soldiers near
//   him (then in the level) have. All his shouts use it: the director's and his
//   script's own (BIFunc_AEMSEvent routes his event 15 there). Subtitled lines
//   are anyone's whose rank may say them (the user's rule: lines with
//   subtitles are interchangeable between voices); "chef" lines only cooks'.
// - A character's own shouts (the cooks', Sturmgeist's: event 15's variants from 11
//   on) are only in the one Load bank of the stage recorded for him, so they go
//   there whatever voice he has. A cook's script threatens the player all through a
//   fight; the director adds nothing to it.
// - Arbitration: nothing new while a script's own dialogue plays (kSceneHold
//   after it starts), at most kMaxTalking soldiers talking at once, a soldier
//   rests kRest after his line, and a line waits kLineRest before it's said
//   again.
// - What's said (S3): GP9's barks, through SpeechSay. Contact: a contact or
//   callout line of his rank's, half the time when there is one, else a combat
//   shout. An assault: a combat shout. Moving to cover: a cover shout. A flush
//   grenade: a grenade shout.
// - Combat speech (S4, from squad.cpp's moments; kIntents):
//   - Alerted squad: the member nearest the player says a suspicious (or
//     challenge) line, else a suspicious shout.
//   - First contact: 1.5 s after it, the squad's leader raises the alarm (an
//     alarm line, else an alarm shout), once.
//   - Orders, by the squad's leader only (a leaderless squad gives none):
//     hold (the first suppressors of a spell, at most every 30 s), search,
//     assault (else a combat shout), flush. SpeechOrder says how long the
//     order's move waits so it follows the voice (0.7 s after a line, 0.3 s
//     after a shout): the rush and the flush throw wait for it. Orders may be
//     a third voice. 30% of order lines get an acknowledgment from a
//     squadmate within 25 m of the leader, 0.3 s after the order ends.
//   - The player just hid: the member who lost sight of him last calls out
//     where (at most every 15 s a squad).
//   - Taunts, grunts only, at most every 20 s: half the times the player starts
//     reloading or is badly hurt in his sight.
//   - A shot passing a soldier who has no target yet (25%): something suspicious.
//   Lines come only from lines.json (ranks decide: orders are mostly NCOs'
//   and officers'); without one an intent with no shout says nothing.
//   Queued lines (alarms, acknowledgments) wait up to 4 s for a busy speaker.
// - Idle chat (S5, ChatThink): every 2 s, among calm soldiers (no target,
//   squad unaware, not a lines.json "sceneScripts" actor) within 30 m of the
//   player, seen or not: one with calm partners within 6 m starts an
//   exchange, at most one at a time. 60% of the time a written one whose
//   lines their ranks may say (lines.json "conversations"; the first two may
//   swap slots; one with lines of their own first), else a composed one from
//   "patterns" (a category's line, then another's), if there are any. A lone one
//   (or a group nothing fits) mutters a chatter line (a contractor may say work
//   talk, unless it answers someone) every 40-90 s.
//   Each turn starts 0.3-0.8 s after the last ends; the speakers' rest
//   doesn't apply between turns, the scene hold and the two voices do.
//   Afterwards they keep quiet 60-120 s. Anyone in it alerted or killed cuts
//   it off: the line playing stops and he (else the speaker) says a
//   suspicious line. Heads don't turn to each other (the game's head
//   tracking only follows the player); the lines' lip-sync moves the faces.
//   Bank picking counts a line of a written exchange one more.
//
// FRONTLINE_SPEECH_TRACE=1 prints the choices: banks, voices, who says what,
// and why a line wasn't said. FRONTLINE_SPEECH_ORDER_TEST makes orders on
// cue (below); FRONTLINE_AI_PRESSED_TEST (director.cpp) sets off assaults and
// taunts.

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "ai/enhanced/AIInternal.h"
#include "ai/enhanced/EnhancedAI.h"
#include "audio/Speak.h"
#include "ea/snd/aems.h"
#include "frontline/speech.h"
#include "script/ScriptGameObject.h"
#include "script/ScriptObject.h"
#include "script/ScriptTypes.h"
#include "world/imports/Imports.h"

namespace nai {
namespace {

using frontline::speech::Line;

const int kVoices = 4;            // voice banks a stage loads
const int kMaxVoices = 8;         // with the ones soldiers' assignments pin
const int kAssignedBanks = 8;     // donor banks for soldiers' own lines
const int kLineBanks = 6;         // and for the rest
const int kMaxLineBanks = 12;     // both together
const int kMaxTalking = 2;        // soldiers talking at once
const float kSceneHold = 5.0f;    // s after a script's own line before the director talks
const float kRest = 3.0f;         // s a soldier keeps quiet after his line
const float kLineRest = 180.0f;   // s before a line is said again
const float kShoutLength = 1.5f;  // s a shout counts as talking
const float kVoiceSpread = 20.0f; // soldiers this near get different voices if they can
const float kContactLine = 0.5f;  // share of contacts that say a line (when there is one)

struct Bank {
    int mission, stage, bank;
};

struct SpeechLine {
    char id[NATIVE_SPEECH_NAME];
    char category[NATIVE_SPEECH_NAME];
    int ranks;
    bool chef;
    bool answer;  // answers another in a written exchange
    float seconds;
    Line line;    // (shout: category and variant are the voice set's and the patch)
    bool shout;   // only a voice set has it
    float lastSaid;  // -1: not yet
    bool reserved;   // a soldier's own (the overlay's "speech"): no one else says it
};

// A soldier's own lines (the stage overlay's "speech" block).
struct Assignment {
    NativeSpeechAssignment src;
    int numLines;
    int lines[NATIVE_SPEECH_MAX_ASSIGNED];  // s_lines indices
    int voice;                              // a voice index + 1 (pinned), 0 none
};
const int kMaxAssignments = 64;
Assignment s_assign[kMaxAssignments];
int s_numAssign;

struct Voice {
    int bank;  // Load<bank>.abk of the stage
};

bool s_on;
int s_mission, s_stage;
SpeechLine s_lines[NATIVE_SPEECH_MAX_LINES];
int s_numLines;
Voice s_voices[kMaxVoices];
int s_numVoices;
int s_numShared;      // the first of them, which anyone may get (the rest are pinned)
int s_characterBank;  // Load<n>.abk with a character's own shouts, 0 none
float s_sceneUntil;
float s_nextAssign;

// Idle chat (S5).
struct Conversation {
    char id[NATIVE_SPEECH_NAME];
    int numTurns;
    int slots[NATIVE_SPEECH_MAX_TURNS];
    int lines[NATIVE_SPEECH_MAX_TURNS];  // s_lines indices
    int numSlots;
};
Conversation s_convs[NATIVE_SPEECH_MAX_CONVERSATIONS];
int s_numConvs;
NativeSpeechPattern s_patterns[NATIVE_SPEECH_MAX_PATTERNS];
int s_numPatterns;
char s_sceneScripts[24][NATIVE_SPEECH_NAME];
int s_numSceneScripts;
// Tracing: the bank the last line was sent to, until its sample starts.
const char* s_heardWhat;
unsigned s_heardSerial;
float s_heardUntil;
int s_scriptShouts;

const char* const kRankNames[NATIVE_RANK_COUNT] = {"contractor", "grunt", "guard", "NCO", "officer"};

const char* RankName(const State* s) {
    return s->rank >= 0 && s->rank < NATIVE_RANK_COUNT ? kRankNames[s->rank] : "unranked";
}

void Say(const char* format, ...) {
    if (!frontline::speech::Tracing()) {
        return;
    }
    va_list args;
    va_start(args, format);
    fprintf(stderr, "[speech %6.1f] ", Now());
    vfprintf(stderr, format, args);
    fputc('\n', stderr);
    va_end(args);
}

bool SameBank(const Bank& a, int mission, int stage, int bank) {
    return a.mission == mission && a.stage == stage && a.bank == bank;
}

// The stage's own banks are all loaded (world/imports/Sounds.cpp).
bool Free(const NativeSpeechSource& src) { return src.mission == s_mission && src.stage == s_stage; }

const int kVoiceSetEvent = 15;

// How much a line of `category` is worth when picking banks: the combat
// categories have few lines on the disc.
int Weight(const char* category) {
    static const char* const scarce[] = {"contact", "callout", "assault", "flush", "hold", "search",
                                         "alarm",   "ack",     "address"};
    static const char* const some[] = {"suspicious", "challenge", "taunt"};
    for (const char* c : scarce) {
        if (strcmp(category, c) == 0) {
            return 3;
        }
    }
    for (const char* c : some) {
        if (strcmp(category, c) == 0) {
            return 2;
        }
    }
    return 1;
}

// The lines that fit, and the banks they're said from (NeedBank for each).
// Whether line `id` is in one of the stage's written exchanges.
bool InConversation(const NativeSpeechTable* t, const char* id) {
    for (int c = 0; c < t->numConversations; c++) {
        for (int k = 0; k < t->conversations[c].numTurns; k++) {
            if (strcmp(t->conversations[c].lines[k], id) == 0) {
                return true;
            }
        }
    }
    return false;
}

void PickLines(const NativeSpeechTable* t) {
    Bank picked[kMaxLineBanks];
    int numPicked = 0;
    // Lines given to soldiers first: each from a source already loaded, else
    // its first source's bank.
    for (int i = 0; i < t->numLines; i++) {
        const NativeSpeechLine& l = t->lines[i];
        if (!l.assigned || l.numSources == 0) {
            continue;
        }
        bool loaded = false;
        for (int k = 0; k < l.numSources && !loaded; k++) {
            loaded = Free(l.sources[k]);
            for (int b = 0; b < numPicked && !loaded; b++) {
                loaded = SameBank(picked[b], l.sources[k].mission, l.sources[k].stage, l.sources[k].bank);
            }
        }
        if (!loaded && numPicked < kAssignedBanks) {
            const NativeSpeechSource& c = l.sources[0];
            picked[numPicked].mission = c.mission;
            picked[numPicked].stage = c.stage;
            picked[numPicked].bank = c.bank;
            numPicked++;
            frontline::speech::NeedBank(c.mission, c.stage, c.bank);
            Say("lines: borrows %d_%d bank %d for a soldier's own line %s", c.mission, c.stage, c.bank, l.id);
        } else if (!loaded) {
            Say("lines: %s (a soldier's own) not loaded: more than %d banks for assigned lines", l.id, kAssignedBanks);
        }
    }
    const int assignedBanks = numPicked;
    bool covered[NATIVE_SPEECH_MAX_LINES];
    int worth[NATIVE_SPEECH_MAX_LINES];  // a line of a written exchange is worth one more
    for (int i = 0; i < t->numLines; i++) {
        worth[i] = Weight(t->lines[i].category) + (InConversation(t, t->lines[i].id) ? 1 : 0);
    }
    for (int i = 0; i < t->numLines; i++) {
        covered[i] = false;
        for (int k = 0; k < t->lines[i].numSources && !covered[i]; k++) {
            covered[i] = Free(t->lines[i].sources[k]);
            for (int b = 0; b < numPicked && !covered[i]; b++) {
                covered[i] = SameBank(picked[b], t->lines[i].sources[k].mission, t->lines[i].sources[k].stage,
                                      t->lines[i].sources[k].bank);
            }
        }
    }
    while (numPicked < assignedBanks + kLineBanks && numPicked < kMaxLineBanks) {
        // Every bank an uncovered line could come from, scored.
        Bank best = {0, 0, 0};
        int bestGain = 0;
        for (int i = 0; i < t->numLines; i++) {
            if (covered[i]) {
                continue;
            }
            for (int k = 0; k < t->lines[i].numSources; k++) {
                const NativeSpeechSource& c = t->lines[i].sources[k];
                if (c.event == kVoiceSetEvent) {
                    continue;
                }
                int gain = 0;
                for (int j = 0; j < t->numLines; j++) {
                    if (covered[j]) {
                        continue;
                    }
                    for (int m = 0; m < t->lines[j].numSources; m++) {
                        const NativeSpeechSource& o = t->lines[j].sources[m];
                        if (o.mission == c.mission && o.stage == c.stage && o.bank == c.bank) {
                            gain += worth[j];
                            break;
                        }
                    }
                }
                if (gain > bestGain) {
                    bestGain = gain;
                    best.mission = c.mission;
                    best.stage = c.stage;
                    best.bank = c.bank;
                }
            }
        }
        if (bestGain == 0) {
            break;
        }
        picked[numPicked++] = best;
        frontline::speech::NeedBank(best.mission, best.stage, best.bank);
        int lines = 0;
        for (int i = 0; i < t->numLines; i++) {
            for (int k = 0; k < t->lines[i].numSources && !covered[i]; k++) {
                const NativeSpeechSource& c = t->lines[i].sources[k];
                if (SameBank(best, c.mission, c.stage, c.bank)) {
                    covered[i] = true;
                    lines++;
                }
            }
        }
        Say("lines: borrows %d_%d bank %d for %d lines (worth %d)", best.mission, best.stage, best.bank, lines,
            bestGain);
    }
    // Each line from its first loaded source.
    s_numLines = 0;
    for (int i = 0; i < t->numLines; i++) {
        const NativeSpeechLine& l = t->lines[i];
        for (int k = 0; k < l.numSources; k++) {
            const NativeSpeechSource& c = l.sources[k];
            bool loaded = Free(c);
            for (int p = 0; p < numPicked && !loaded; p++) {
                loaded = SameBank(picked[p], c.mission, c.stage, c.bank);
            }
            if (!loaded) {
                continue;
            }
            SpeechLine& d = s_lines[s_numLines++];
            memcpy(d.id, l.id, sizeof(d.id));
            memcpy(d.category, l.category, sizeof(d.category));
            d.ranks = l.ranks;
            d.chef = l.chef != 0;
            d.answer = l.answer != 0;
            d.shout = c.event == kVoiceSetEvent;
            d.seconds = l.seconds;
            d.line.mission = c.mission;
            d.line.stage = c.stage;
            d.line.bank = c.bank;
            d.line.category = c.category;
            d.line.variant = c.variant;
            d.lastSaid = -1.0f;
            d.reserved = l.assigned != 0;
            break;
        }
    }
    Say("lines: %d of the %d that fit %d_%d can be said (%d borrowed banks)", s_numLines, t->numLines, s_mission,
        s_stage, numPicked);
    // The written exchanges whose every line can be said.
    s_numConvs = 0;
    for (int c = 0; c < t->numConversations; c++) {
        const NativeSpeechConversation& src = t->conversations[c];
        Conversation& d = s_convs[s_numConvs];
        memcpy(d.id, src.id, sizeof(d.id));
        d.numTurns = src.numTurns;
        d.numSlots = 0;
        bool all = true;
        for (int k = 0; k < src.numTurns && all; k++) {
            d.slots[k] = src.slots[k];
            d.lines[k] = -1;
            for (int i = 0; i < s_numLines; i++) {
                if (strcmp(s_lines[i].id, src.lines[k]) == 0) {
                    d.lines[k] = i;
                }
            }
            all = d.lines[k] >= 0;
            if (src.slots[k] + 1 > d.numSlots) {
                d.numSlots = src.slots[k] + 1;
            }
        }
        if (all) {
            s_numConvs++;
        }
    }
    s_numPatterns = t->numPatterns;
    memcpy(s_patterns, t->patterns, sizeof(s_patterns[0]) * t->numPatterns);
    s_numSceneScripts = t->numSceneScripts;
    memcpy(s_sceneScripts, t->sceneScripts, sizeof(s_sceneScripts[0]) * t->numSceneScripts);
    char counts[256] = {0};
    static const char* const kCounted[] = {"chatter", "opener", "reply", "work", "address", "ack", "suspicious",
                                           "alarm", "hold", "search", "assault", "flush", "callout", "taunt"};
    for (const char* cat : kCounted) {
        int n = 0;
        for (int i = 0; i < s_numLines; i++) {
            n += strcmp(s_lines[i].category, cat) == 0;
        }
        size_t used = strlen(counts);
        snprintf(counts + used, sizeof(counts) - used, "%s%s %d", used > 0 ? ", " : "", cat, n);
    }
    Say("lines by category: %s; %d written exchanges", counts, s_numConvs);
}

void PickVoices(const NativeSpeechTable* t) {
    s_numVoices = 0;
    int n = t->numVoiceSets;
    for (int i = 0; i < kVoices && i < n; i++) {
        // Spread over the stage's banks (Load1, then halfway, ...).
        int bank = t->voiceSets[i * n / (n < kVoices ? n : kVoices)];
        s_voices[s_numVoices].bank = bank;
        s_numVoices++;
        frontline::speech::NeedBank(s_mission, s_stage, bank);
    }
    s_numShared = s_numVoices;
    s_characterBank = t->characterBank;
    Say("voices: %d of the stage's %d voice-set banks", s_numVoices, n);
    if (s_characterBank > 0) {
        Say("voices: a character's own shouts are in Load%d", s_characterBank);
    }
}

// A voice for Load<bank>.abk (a soldier's pinned one): its index + 1, loading
// it if it isn't one of the voices yet; 0 if there's no room.
int PinVoice(int bank) {
    for (int v = 0; v < s_numVoices; v++) {
        if (s_voices[v].bank == bank) {
            return v + 1;
        }
    }
    if (s_numVoices == kMaxVoices) {
        return 0;
    }
    s_voices[s_numVoices].bank = bank;
    frontline::speech::NeedBank(s_mission, s_stage, bank);
    Say("voices: Load%d added for a soldier's pinned voice", bank);
    return ++s_numVoices;
}

// The overlay's assignments, their lines resolved (after PickLines).
void ReadAssignments() {
    const NativeSpeechAssignment* a = NULL;
    const int n = NativeLevelSpeech(s_mission, s_stage, &a);
    s_numAssign = 0;
    for (int k = 0; k < n && s_numAssign < kMaxAssignments; k++) {
        Assignment& d = s_assign[s_numAssign++];
        d.src = a[k];
        d.numLines = 0;
        for (int j = 0; j < a[k].numLines; j++) {
            int found = -1;
            for (int i = 0; i < s_numLines && found < 0; i++) {
                if (strcmp(s_lines[i].id, a[k].lines[j]) == 0) {
                    found = i;
                }
            }
            if (found < 0) {
                Say("assignment %s %d: line %s can't be said (not in lines.json, or its bank wasn't loaded)",
                    a[k].clone ? "clone" : "record", a[k].record, a[k].lines[j]);
            } else {
                d.lines[d.numLines++] = found;
            }
        }
        d.voice = a[k].voice > 0 ? PinVoice(a[k].voice) : 0;
        Say("assignment: %s %d has %d line(s)%s%s", a[k].clone ? "clone" : "record", a[k].record, d.numLines,
            a[k].only ? ", only these" : "", d.voice > 0 ? ", a pinned voice" : "");
    }
}

// Its assignment, or NULL (looked up once its record is known).
const Assignment* AssignmentOf(State* s) {
    if (s->assigned == 0 && s->record >= 0) {
        s->assigned = -1;
        for (int k = 0; k < s_numAssign; k++) {
            const NativeSpeechAssignment& a = s_assign[k].src;
            if (NativeRecordIs(s->record, a.record, a.clone != 0, a.classCRC, a.at)) {
                s->assigned = k + 1;
                Say("%p (record %d) is %s %d of the stage's speech assignments", s->ai, s->record,
                    a.clone ? "clone" : "record", a.record);
                break;
            }
        }
    }
    return s->assigned > 0 ? &s_assign[s->assigned - 1] : NULL;
}

// Says it, moving `speaker`'s face; its handle, or -1.
int Start(ISceneNode* speaker, const SpeechLine& l) {
    if (!l.shout) {
        return frontline::speech::Speak(speaker, l.line);
    }
    const int route = frontline::imports::SpeechRoute(l.line.mission, l.line.stage, l.line.bank);
    return frontline::speech::ShoutLine(speaker, route, l.line.category, l.line.variant);
}

bool Mine(const Assignment* a, int line) {
    for (int k = 0; a != NULL && k < a->numLines; k++) {
        if (a->lines[k] == line) {
            return true;
        }
    }
    return false;
}

int VoiceDonor(int voice) {
    if (voice < 1 || voice > s_numVoices) {
        return -1;
    }
    int route = frontline::imports::SpeechRoute(s_mission, s_stage, s_voices[voice - 1].bank);
    return route >= 0 ? route : -1;
}

ISceneNode* NodeOf(const CAIObject* ai) {
    BSObject* script = ScriptOf(ai);
    return script != NULL && script->m_gameObject != NULL ? script->m_gameObject->GetSceneNode() : NULL;
}

bool IsCook(const State* s) {
    BSObject* script = ScriptOf(s->ai);
    const char* name = script != NULL && script->m_class != NULL ? script->m_class->m_name : NULL;
    return name != NULL && (strcasestr(name, "cook") != NULL || strcasestr(name, "chef") != NULL);
}

bool Speaker(const State* s) { return s->soldier && s->hostile && Alive(s->ai) && NodeOf(s->ai) != NULL; }

// The voice fewest soldiers near him have, then fewest in the level.
void GiveVoice(State* s) {
    if (s_numShared == 0) {
        return;
    }
    if (const Assignment* a = AssignmentOf(s)) {
        if (a->voice > 0) {
            s->voice = a->voice;
            Say("%p gets its pinned voice %d (Load%d)", s->ai, s->voice, s_voices[s->voice - 1].bank);
            return;
        }
    }
    int near[kMaxVoices] = {0};
    int users[kMaxVoices] = {0};
    Vec3 at = ToVec(s->ai->m_position);
    for (int i = 0; i < NumStates(); i++) {
        State* o = StateAt(i);
        if (o == s || o->voice < 1 || o->voice > s_numVoices || !Speaker(o)) {
            continue;
        }
        users[o->voice - 1]++;
        if (DistanceXY(ToVec(o->ai->m_position), at) < kVoiceSpread) {
            near[o->voice - 1]++;
        }
    }
    int best = 0;
    for (int v = 1; v < s_numShared; v++) {
        if (near[v] < near[best] || (near[v] == near[best] && users[v] < users[best])) {
            best = v;
        }
    }
    s->voice = best + 1;
    Say("%p (%s, %s) gets voice %d (Load%d)", s->ai, ScriptOf(s->ai) != NULL ? ScriptOf(s->ai)->m_class->m_name : "?",
        RankName(s), s->voice, s_voices[best].bank);
}

int Talking(float now) {
    int n = 0;
    for (int i = 0; i < NumStates(); i++) {
        State* s = StateAt(i);
        if (s->talkUntil > now && Alive(s->ai)) {
            n++;
        }
    }
    return n;
}

// Why `s` can't speak now, or NULL if he can.
const char* Hush(const State* s, float now) {
    if (!s_on) {
        return "the director is off";
    }
    if (!Speaker(s)) {
        return "not a living enemy soldier";
    }
    if (s->voice == 0 || VoiceDonor(s->voice) < 0) {
        return "no voice loaded";
    }
    if (now < s_sceneUntil) {
        return "a scene is talking";
    }
    if (now < s->talkUntil) {
        return "already talking";
    }
    if (now < s->speechRest) {
        return "resting";
    }
    if (Talking(now) >= kMaxTalking) {
        return "two are talking";
    }
    return NULL;
}

bool RankMay(const SpeechLine& l, const State* s) {
    return s->rank < 0 || s->rank >= NATIVE_RANK_COUNT || (l.ranks & (1 << s->rank)) != 0;
}

// A line of `category` (or of `alt`) he may say now, at random; NULL if none.
// Whether `s` may say line `i` now: his own lines whatever their tags; others'
// never; with "only these", nothing else; the rest by rank (and "chef").
bool MaySay(State* s, int i, float now) {
    const SpeechLine& l = s_lines[i];
    if ((l.lastSaid >= 0.0f && now - l.lastSaid < kLineRest) || !frontline::speech::CanSay(l.line)) {
        return false;
    }
    const Assignment* a = AssignmentOf(s);
    if (Mine(a, i)) {
        return true;
    }
    if (l.reserved || (a != NULL && a->src.only)) {
        return false;
    }
    return RankMay(l, s) && (!l.chef || IsCook(s));
}

bool InCategory(const SpeechLine& l, const char* category, const char* alt) {
    return strcmp(l.category, category) == 0 || (alt != NULL && strcmp(l.category, alt) == 0);
}

// A line of `category` (or of `alt`) he may say now, at random, his own
// lines first; NULL if none. alone: nobody spoke before him, so no answers
// (but for chatter, which goes with nothing in particular).
SpeechLine* PickLine(State* s, const char* category, const char* alt, float now, bool alone = false) {
    const Assignment* a = AssignmentOf(s);
    for (int pass = a != NULL ? 0 : 1; pass < 2; pass++) {
        SpeechLine* pick = NULL;
        int seen = 0;
        for (int i = 0; i < s_numLines; i++) {
            SpeechLine& l = s_lines[i];
            if (!InCategory(l, category, alt) || (pass == 0 && !Mine(a, i)) || !MaySay(s, i, now) ||
                (alone && l.answer && strcmp(l.category, "chatter") != 0)) {
                continue;
            }
            if (Random() * (float)++seen < 1.0f) {
                pick = &l;
            }
        }
        if (pick != NULL) {
            return pick;
        }
    }
    return NULL;
}

// Tracing: report the sample the next play from `bankId` starts (proof the
// line came from the bank it was routed to).
void Listen(int bankId, const char* what, float now) {
    if (!frontline::speech::Tracing()) {
        return;
    }
    SNDAEMS_NativeLastPlay.watch = bankId;
    s_heardSerial = SNDAEMS_NativeLastPlay.serial;
    s_heardWhat = what;
    s_heardUntil = now + 1.0f;
}

void Heard(float now) {
    if (s_heardWhat == NULL) {
        return;
    }
    if (SNDAEMS_NativeLastPlay.serial != s_heardSerial) {
        Say("heard: %s played patch %d of bank id %d", s_heardWhat, SNDAEMS_NativeLastPlay.patch & 0x3FFF,
            SNDAEMS_NativeLastPlay.bankId);
    } else if (now < s_heardUntil) {
        return;
    } else {
        Say("heard: %s: nothing played from bank id %d", s_heardWhat, SNDAEMS_NativeLastPlay.watch);
    }
    s_heardWhat = NULL;
    SNDAEMS_NativeLastPlay.watch = 0;
}

}  // namespace

bool SpeechCanSay(const State* s) { return Hush(s, Now()) == NULL; }

namespace {

// What each intent says: a line of `category` (or `alt`) its speaker may
// say, `chance` of the time when there is one; else a shout of his voice set
// (0: nothing). Orders and alarms (`urgent`) may be a third voice.
struct Intent {
    const char* name;
    const char* category;
    const char* alt;
    float chance;
    int shout;
    bool urgent;
};
const Intent kIntents[SAY_COUNT] = {
    {"contact", "contact", "callout", kContactLine, frontline::speech::SHOUT_COMBAT, false},
    {"assault", NULL, NULL, 0.0f, frontline::speech::SHOUT_COMBAT, false},
    {"moving", NULL, NULL, 0.0f, frontline::speech::SHOUT_COVER, false},
    {"grenade", NULL, NULL, 0.0f, frontline::speech::SHOUT_GRENADE, false},
    {"suspicious", "suspicious", "challenge", 0.7f, frontline::speech::SHOUT_SUSPICIOUS, false},
    {"alarm", "alarm", NULL, 1.0f, frontline::speech::SHOUT_ALARM, true},
    {"hold", "hold", NULL, 1.0f, 0, true},
    {"search", "search", NULL, 1.0f, 0, true},
    {"assault order", "assault", NULL, 1.0f, frontline::speech::SHOUT_COMBAT, true},
    {"flush", "flush", NULL, 1.0f, 0, true},
    {"callout", "callout", NULL, 1.0f, 0, false},
    {"taunt", "taunt", NULL, 1.0f, 0, false},
    {"ack", "ack", NULL, 1.0f, 0, false},
};

const float kOrderLead = 0.7f;   // s from an order's line starting to its move
const float kShoutLead = 0.3f;   // the same after a shout
const float kAckChance = 0.3f;   // orders acknowledged
const float kAckAfter = 0.3f;    // s after the order ends
const float kAckReach = 25.0f;   // m from the leader
const float kTauntRest = 20.0f;  // s between taunts in the level
const float kMissNoticed = 0.25f;  // near misses remarked on
const float kPressedTaunt = 0.5f;  // the player reloading or hurt: taunted
const float kPendingWait = 4.0f;   // s a waiting line waits for its speaker to be free
const float kTurnWait = kSceneHold + 2.0f;  // s an exchange's turn waits: a scene may come between

// Lines waiting to be said: an acknowledgment after an order, an alarm after
// contact. By AI object (state entries move).
struct Pending {
    CAIObject* ai;      // the speaker, or NULL: someone near `near` in squad `squad`
    CAIObject* near;
    int squad;
    int intent;
    float at;
    const char* why;
};
const int kMaxPending = 16;
Pending s_pending[kMaxPending];
int s_numPending;
float s_nextTaunt;
bool s_wasPressed;

// FRONTLINE_SPEECH_ORDER_TEST=<s>:<intent>[,...] (intent: alarm, hold,
// search, assault, flush): at AI second <s> the leader of the squad of the
// soldier nearest the player gives that order (and every order line is
// acknowledged).
struct OrderTest {
    float at;
    int intent;
};
OrderTest s_orderTests[8];
int s_numOrderTests;
bool s_alwaysAck;

void ReadOrderTests() {
    s_numOrderTests = 0;
    s_alwaysAck = false;
    const char* env = getenv("FRONTLINE_SPEECH_ORDER_TEST");
    static const struct {
        const char* name;
        int intent;
    } names[] = {{"alarm", SAY_ALARM}, {"hold", SAY_HOLD}, {"search", SAY_SEARCH},
                 {"assault", SAY_ASSAULT_ORDER}, {"flush", SAY_FLUSH}};
    for (const char* p = env; p != NULL && *p != 0 && s_numOrderTests < 8;) {
        char name[16] = {0};
        float at;
        if (sscanf(p, "%f:%15[a-z]", &at, name) == 2) {
            for (const auto& n : names) {
                if (strcmp(n.name, name) == 0) {
                    s_orderTests[s_numOrderTests].at = at;
                    s_orderTests[s_numOrderTests].intent = n.intent;
                    s_numOrderTests++;
                    s_alwaysAck = true;
                }
            }
        }
        p = strchr(p, ',');
        p = p != NULL ? p + 1 : NULL;
    }
}

void Queue(CAIObject* ai, CAIObject* near, int squad, int intent, float at, const char* why) {
    if (s_numPending < kMaxPending) {
        Pending& p = s_pending[s_numPending++];
        p.ai = ai;
        p.near = near;
        p.squad = squad;
        p.intent = intent;
        p.at = at;
        p.why = why;
    }
}

// Says it; 0 nothing, 1 a shout, 2 a line (its length in *length).
int SayIt(State* s, int intent, const char* why, float* length) {
    float now = Now();
    const Intent& in = kIntents[intent];
    const char* hush = Hush(s, now);
    if (hush != NULL && in.urgent && strcmp(hush, "two are talking") == 0 && Talking(now) < kMaxTalking + 1) {
        hush = NULL;  // an order may be a third voice
    }
    if (hush != NULL) {
        // Traced once a second for the same soldier, intent and reason.
        static const State* lastS;
        static int lastIntent;
        static const char* lastHush;
        static float lastAt = -10.0f;
        if (s_on && s != NULL && (s != lastS || intent != lastIntent || hush != lastHush || now - lastAt >= 1.0f)) {
            Say("%p (%s) doesn't say %s (for %s): %s", s->ai, RankName(s), in.name, why, hush);
            lastS = s;
            lastIntent = intent;
            lastHush = hush;
            lastAt = now;
        }
        return 0;
    }
    if (IsCook(s)) {
        return 0;  // his script says it
    }
    ISceneNode* node = NodeOf(s->ai);
    SpeechLine* line = NULL;
    if (in.category != NULL && Random() < in.chance) {
        line = PickLine(s, in.category, in.alt, now);
    }
    int said;
    *length = kShoutLength;
    if (line != NULL) {
        if (Start(node, *line) == -1) {
            Say("%p (%s): line %s didn't start", s->ai, RankName(s), line->id);
            return 0;
        }
        line->lastSaid = now;
        *length = line->seconds;
        int route = frontline::imports::SpeechRoute(line->line.mission, line->line.stage, line->line.bank);
        Listen(route >= 0 ? SNDAEMS_NativeDonorBankId(route) : 2333, line->id, now);
        Say("%p (%s, voice %d) says %s line %s (%d_%d bank %d %d:%d), for %s", s->ai, RankName(s), s->voice,
            line->category, line->id, line->line.mission, line->line.stage, line->line.bank, line->line.category,
            line->line.variant, why);
        said = 2;
    } else if (in.shout != 0) {
        int donor = VoiceDonor(s->voice);
        if (frontline::speech::Shout(node, donor, in.shout) < 0) {
            Say("%p (%s): shout %d didn't start", s->ai, RankName(s), in.shout);
            return 0;
        }
        Say("%p (%s, voice %d) shouts %s (category %d), for %s", s->ai, RankName(s), s->voice, in.name, in.shout,
            why);
        Listen(SNDAEMS_NativeDonorBankId(donor), "the shout", now);
        said = 1;
    } else {
        Say("%p (%s) has no %s line to say (for %s)", s->ai, RankName(s), in.name, why);
        return 0;
    }
    s->talkUntil = now + *length;
    s->speechRest = s->talkUntil + kRest;
    return said;
}

// A member of squad `squad` near `leader` who can say an acknowledgment.
State* Acknowledger(int squad, const State* leader) {
    State* best = NULL;
    float bestD = kAckReach;
    Vec3 at = ToVec(leader->ai->m_position);
    for (int i = 0; i < NumStates(); i++) {
        State* o = StateAt(i);
        if (o == leader || o->squadId != squad || !SpeechCanSay(o)) {
            continue;
        }
        float d = DistanceXY(ToVec(o->ai->m_position), at);
        if (d < bestD) {
            bestD = d;
            best = o;
        }
    }
    return best;
}

void RunPending(float now) {
    for (int k = 0; k < s_numPending;) {
        Pending p = s_pending[k];
        if (now < p.at) {
            k++;
            continue;
        }
        State* s = p.ai != NULL ? Find(p.ai) : NULL;
        if (p.ai == NULL && p.near != NULL) {
            State* near = Find(p.near);
            s = near != NULL ? Acknowledger(p.squad, near) : NULL;
        }
        // A speaker still talking or resting gets a few seconds more.
        if (s != NULL && !SpeechCanSay(s) && Speaker(s) && now < p.at + kPendingWait) {
            k++;
            continue;
        }
        s_pending[k] = s_pending[--s_numPending];
        if (s != NULL) {
            SpeechSay(s, p.intent, p.why);
        }
    }
}

// A grunt's taunt (unranked soldiers count), when the player starts reloading or is
// badly hurt and he sees him; and anyone's remark at a near miss.
bool Taunter(const State* s) { return s->rank < 0 || s->rank == NATIVE_RANK_GRUNT; }

void Taunts(float now, CAIObject* player) {
    bool pressed = PlayerPressed();
    bool pressedNow = pressed && !s_wasPressed;
    s_wasPressed = pressed;
    for (int i = 0; i < NumStates(); i++) {
        State* s = StateAt(i);
        bool miss = s->nearMissUntil != s->lastNearMiss;
        s->lastNearMiss = s->nearMissUntil;
        if (now < s_nextTaunt || !SpeechCanSay(s)) {
            continue;
        }
        // Only a soldier without a target notices one: he's startled, he doesn't gloat.
        if (miss && s->nearMissUntil > now && Random() < kMissNoticed) {
            if (SpeechSay(s, SAY_SUSPICIOUS, "a near miss")) {
                s_nextTaunt = now + kTauntRest;
            }
            continue;
        }
        bool sees = player != NULL && s->ai->m_pTarget == player && s->ai->m_targetVisible;
        if (pressedNow && sees && Taunter(s) && Random() < kPressedTaunt) {
            if (SpeechSay(s, SAY_TAUNT, "the player reloading or hurt")) {
                s_nextTaunt = now + kTauntRest;
            }
            pressedNow = false;
        }
    }
}


// --- idle chat (S5) ---------------------------------------------------------

const float kChatEvery = 2.0f;     // s between looks for calm soldiers
const float kChatHear = 30.0f;     // m: only near the player (seen or not)
const float kChatNear = 6.0f;      // m between soldiers who talk together
const float kWrittenChance = 0.6f; // a written exchange, when one fits
const float kChatGapMin = 0.3f;    // s between turns
const float kChatGapMax = 0.8f;
const float kChatRestMin = 60.0f;  // s a soldier keeps quiet after an exchange
const float kChatRestMax = 120.0f;
const float kMutterMin = 40.0f;    // s between a lone soldier's mutters
const float kMutterMax = 90.0f;

// The exchange under way: at most one at a time.
struct Exchange {
    bool on;
    char what[NATIVE_SPEECH_NAME + 16];
    CAIObject* who[3];
    int numWho;
    int numTurns;
    int slots[NATIVE_SPEECH_MAX_TURNS];
    SpeechLine* lines[NATIVE_SPEECH_MAX_TURNS];
    int next;
    float nextAt;
    int handle;           // the line now playing (-1 none)
    CAIObject* speaking;  // who says it
};
Exchange s_ex;
float s_nextChat;

bool SceneActor(const State* s) {
    BSObject* script = ScriptOf(s->ai);
    const char* name = script != NULL && script->m_class != NULL ? script->m_class->m_name : NULL;
    for (int k = 0; k < s_numSceneScripts && name != NULL; k++) {
        if (strcasestr(name, s_sceneScripts[k]) != NULL) {
            return true;
        }
    }
    return name == NULL;
}

// Calm: not fighting anyone, his squad (if any) unaware, not a scene's actor.
bool Calm(const State* s) {
    int squad = SquadStateOf(s);
    return Speaker(s) && s->ai->m_pTarget == NULL && (squad < 0 || squad == SQUAD_UNAWARE) && !SceneActor(s);
}

// Whether a category has a moment of its own (an intent's, a pattern's, a
// mutter's); a soldier's own line of one that hasn't (story, pa, ...) is
// said as a mutter.
bool HasMoment(const char* category) {
    for (const Intent& in : kIntents) {
        if ((in.category != NULL && strcmp(in.category, category) == 0) ||
            (in.alt != NULL && strcmp(in.alt, category) == 0)) {
            return true;
        }
    }
    for (int k = 0; k < s_numPatterns; k++) {
        if (strcmp(s_patterns[k].first, category) == 0 || strcmp(s_patterns[k].then, category) == 0) {
            return true;
        }
    }
    return strcmp(category, "chatter") == 0 || strcmp(category, "work") == 0 || strcmp(category, "melee") == 0;
}

// Whether a line is in one of the written exchanges the stage can hold.
bool Exchanged(int line) {
    for (int c = 0; c < s_numConvs; c++) {
        for (int k = 0; k < s_convs[c].numTurns; k++) {
            if (s_convs[c].lines[k] == line) {
                return true;
            }
        }
    }
    return false;
}

// A mutter: one of his own calm lines (chatter, work, or one with no moment)
// first, else a chatter line (a contractor's may be work talk). What opens or
// answers an exchange waits for it.
SpeechLine* PickMutter(State* s, float now) {
    const Assignment* a = AssignmentOf(s);
    SpeechLine* pick = NULL;
    int seen = 0;
    for (int k = 0; a != NULL && k < a->numLines; k++) {
        const int i = a->lines[k];
        const SpeechLine& l = s_lines[i];
        bool calm = strcmp(l.category, "chatter") == 0 || strcmp(l.category, "work") == 0 || !HasMoment(l.category);
        if (strcmp(l.category, "chatter") != 0 && (l.answer || strcmp(l.category, "work") != 0) && Exchanged(i)) {
            continue;
        }
        if (calm && MaySay(s, i, now) && Random() * (float)++seen < 1.0f) {
            pick = &s_lines[i];
        }
    }
    return pick != NULL ? pick : PickLine(s, "chatter", s->rank == NATIVE_RANK_CONTRACTOR ? "work" : NULL, now, true);
}

// Says one turn: the scene and the two-voice limit apply, not his rest (the
// speakers of an exchange take turns). Its length, or -1.
float SayTurn(State* s, SpeechLine* line, float now) {
    if (now < s_sceneUntil || Talking(now) >= kMaxTalking || !Speaker(s) || VoiceDonor(s->voice) < 0) {
        return -1.0f;
    }
    int handle = Start(NodeOf(s->ai), *line);
    if (handle == -1) {
        return -1.0f;
    }
    line->lastSaid = now;
    s_ex.handle = handle;
    s_ex.speaking = s->ai;
    s->talkUntil = now + line->seconds;
    s->speechRest = s->talkUntil + kRest;
    int route = frontline::imports::SpeechRoute(line->line.mission, line->line.stage, line->line.bank);
    Listen(route >= 0 ? SNDAEMS_NativeDonorBankId(route) : 2333, line->id, now);
    Say("%p (%s) says %s line %s, in %s", s->ai, RankName(s), line->category, line->id, s_ex.what);
    return line->seconds;
}

void EndExchange(float now, const char* how) {
    for (int k = 0; k < s_ex.numWho; k++) {
        State* s = Find(s_ex.who[k]);
        if (s != NULL) {
            s->chatRest = now + RandomRange(kChatRestMin, kChatRestMax);
            s->mutterAt = s->chatRest;
        }
    }
    Say("%s %s", s_ex.what, how);
    s_ex.on = false;
}

void StartExchange(State** who, int numWho, const char* what, const int* slots, SpeechLine** lines, int numTurns,
                   float now) {
    memset(&s_ex, 0, sizeof(s_ex));
    s_ex.on = true;
    snprintf(s_ex.what, sizeof(s_ex.what), "%s", what);
    s_ex.numWho = numWho;
    for (int k = 0; k < numWho; k++) {
        s_ex.who[k] = who[k]->ai;
    }
    s_ex.numTurns = numTurns;
    for (int k = 0; k < numTurns; k++) {
        s_ex.slots[k] = slots[k];
        s_ex.lines[k] = lines[k];
    }
    s_ex.next = 0;
    s_ex.nextAt = now;
    s_ex.handle = -1;
    Say("%s starts: %d soldiers, %d lines", what, numWho, numTurns);
}

// A written exchange that fits these soldiers (in this order of slots), with lines
// of their own before any other. own: only such a one.
bool TryWritten(State** who, int numWho, float now, bool own = false) {
    int fits[NATIVE_SPEECH_MAX_CONVERSATIONS];
    int numFits = 0;
    for (int c = 0; c < s_numConvs; c++) {
        const Conversation& conv = s_convs[c];
        bool ok = conv.numSlots <= numWho;
        for (int k = 0; k < conv.numTurns && ok; k++) {
            ok = MaySay(who[conv.slots[k]], conv.lines[k], now);
        }
        for (int k = 0; k < conv.numTurns && ok && own; k++) {
            ok = Mine(AssignmentOf(who[conv.slots[k]]), conv.lines[k]);
        }
        if (ok) {
            fits[numFits++] = c;
        }
    }
    if (numFits == 0) {
        return false;
    }
    const Conversation& conv = s_convs[fits[(int)(Random() * numFits) % numFits]];
    SpeechLine* lines[NATIVE_SPEECH_MAX_TURNS];
    for (int k = 0; k < conv.numTurns; k++) {
        lines[k] = &s_lines[conv.lines[k]];
    }
    char what[NATIVE_SPEECH_NAME + 16];
    snprintf(what, sizeof(what), "exchange %s", conv.id);
    StartExchange(who, conv.numSlots, what, conv.slots, lines, conv.numTurns, now);
    return true;
}

// A composed exchange: a pattern's first line by who[0], its answer by who[1].
bool TryComposed(State** who, float now) {
    int order[NATIVE_SPEECH_MAX_PATTERNS];
    for (int k = 0; k < s_numPatterns; k++) {
        order[k] = k;
    }
    for (int k = s_numPatterns - 1; k > 0; k--) {  // in random order
        int j = (int)(Random() * (k + 1)) % (k + 1);
        int t = order[k];
        order[k] = order[j];
        order[j] = t;
    }
    for (int k = 0; k < s_numPatterns; k++) {
        const NativeSpeechPattern& pat = s_patterns[order[k]];
        SpeechLine* first = PickLine(who[0], pat.first, NULL, now);
        SpeechLine* then = first != NULL ? PickLine(who[1], pat.then, NULL, now) : NULL;
        if (first == NULL || then == NULL || first == then) {
            continue;
        }
        SpeechLine* lines[2] = {first, then};
        static const int slots[2] = {0, 1};
        char what[NATIVE_SPEECH_NAME + 16];
        snprintf(what, sizeof(what), "composed %s-%s", pat.first, pat.then);
        StartExchange(who, 2, what, slots, lines, 2, now);
        return true;
    }
    return false;
}

void RunExchange(float now) {
    // Anyone alerted (or killed) cuts it off: the line stops, and the one who
    // noticed something (else the speaker) says so.
    for (int k = 0; k < s_ex.numWho; k++) {
        State* s = Find(s_ex.who[k]);
        if (s != NULL && Calm(s)) {
            continue;
        }
        State* speaker = s_ex.speaking != NULL ? Find(s_ex.speaking) : NULL;
        if (s_ex.handle != -1 && speaker != NULL && now < speaker->talkUntil) {
            frontline::speech::Hush(s_ex.handle);
            speaker->talkUntil = now;
            speaker->speechRest = now;
            Say("%p's line is cut off", speaker->ai);
        }
        State* notice = s != NULL && Speaker(s) ? s : speaker;
        EndExchange(now, "is interrupted");
        if (notice != NULL) {
            notice->speechRest = now;
            SpeechSay(notice, SAY_SUSPICIOUS, "a chat interrupted");
        }
        return;
    }
    if (now < s_ex.nextAt) {
        return;
    }
    if (s_ex.next >= s_ex.numTurns) {
        EndExchange(now, "ends");
        return;
    }
    State* s = Find(s_ex.who[s_ex.slots[s_ex.next]]);
    float length = s != NULL ? SayTurn(s, s_ex.lines[s_ex.next], now) : -1.0f;
    if (length < 0.0f) {
        if (now - s_ex.nextAt > kTurnWait) {
            EndExchange(now, "is dropped (a turn couldn't be said)");
        }
        return;  // tried again next frame (a scene, or two others talking)
    }
    s_ex.next++;
    s_ex.nextAt = now + length + RandomRange(kChatGapMin, kChatGapMax);
}

// Whether he may start or join an exchange now.
bool Chats(const State* s, float now) { return now >= s->chatRest && SpeechCanSay(s); }

bool ChatsWith(const State* a, const State* b, float now) {
    return a != b && Chats(b, now) && DistanceXY(ToVec(a->ai->m_position), ToVec(b->ai->m_position)) < kChatNear;
}

// The exchanges the overlay wrote for two of these soldiers come before any other,
// whoever else is near.
bool TryOwn(State** calm, int numCalm, int start, float now) {
    for (int n = 0; n < numCalm; n++) {
        State* a = calm[(start + n) % numCalm];
        if (AssignmentOf(a) == NULL || !Chats(a, now)) {
            continue;
        }
        for (int k = 0; k < numCalm; k++) {
            State* pair[2] = {a, calm[k]};
            if (AssignmentOf(calm[k]) != NULL && ChatsWith(a, calm[k], now) && TryWritten(pair, 2, now, true)) {
                return true;
            }
        }
    }
    return false;
}

void ChatThink(float now, CAIObject* player) {
    if (s_ex.on) {
        RunExchange(now);
        return;
    }
    if (now < s_nextChat || player == NULL) {
        return;
    }
    s_nextChat = now + kChatEvery;
    if (now < s_sceneUntil || Talking(now) > 0) {
        return;
    }
    Vec3 at = ToVec(player->m_position);
    State* calm[64];
    int numCalm = 0;
    for (int i = 0; i < NumStates() && numCalm < 64; i++) {
        State* s = StateAt(i);
        if (Calm(s) && DistanceXY(ToVec(s->ai->m_position), at) < kChatHear) {
            if (s->mutterAt == 0.0f) {
                s->mutterAt = now + RandomRange(5.0f, kMutterMin);  // not everyone at once
            }
            calm[numCalm++] = s;
        }
    }
    if (numCalm == 0) {
        return;
    }
    int start = (int)(Random() * numCalm) % numCalm;
    if (TryOwn(calm, numCalm, start, now)) {
        return;
    }
    for (int n = 0; n < numCalm; n++) {
        State* a = calm[(start + n) % numCalm];
        if (!Chats(a, now)) {
            continue;
        }
        State* who[3] = {a, NULL, NULL};
        int numWho = 1;
        for (int k = 0; k < numCalm && numWho < 3; k++) {
            if (ChatsWith(a, calm[k], now)) {
                who[numWho++] = calm[k];
            }
        }
        if (numWho >= 2) {
            // A written one, else composed; both orders for the first two.
            State* swapped[3] = {who[1], who[0], who[2]};
            if (Random() < kWrittenChance && (TryWritten(who, numWho, now) || TryWritten(swapped, numWho, now))) {
                return;
            }
            if (TryComposed(who, now) || TryComposed(swapped, now)) {
                return;
            }
        }
        if (now >= a->mutterAt) {
            // Alone (or nothing fits the group): a mutter, or work talk.
            a->mutterAt = now + RandomRange(kMutterMin, kMutterMax);
            SpeechLine* line = PickMutter(a, now);
            if (line != NULL) {
                SpeechLine* lines[1] = {line};
                static const int slots[1] = {0};
                StartExchange(who, 1, "a mutter", slots, lines, 1, now);
                return;
            }
        }
    }
}

}  // namespace

bool SpeechSay(State* s, int intent, const char* why) {
    float length;
    return SayIt(s, intent, why, &length) != 0;
}

float SpeechOrder(State* leader, int intent, const char* why) {
    if (leader == NULL) {
        return 0.0f;
    }
    float length;
    int said = SayIt(leader, intent, why, &length);
    if (said == 0) {
        return 0.0f;
    }
    if (said == 2 && leader->squadId > 0 && (s_alwaysAck || Random() < kAckChance)) {
        Queue(NULL, leader->ai, leader->squadId, SAY_ACK, Now() + length + kAckAfter, "an order");
    }
    return said == 2 ? kOrderLead : kShoutLead;
}

void SpeechLater(State* s, int intent, float delay, const char* why) {
    if (s_on && s != NULL) {
        Queue(s->ai, NULL, 0, intent, Now() + delay, why);
    }
}

void SpeechDirectorThink(float now, CAIObject* player) {
    if (!s_on) {
        return;
    }
    Heard(now);
    RunPending(now);
    Taunts(now, player);
    ChatThink(now, player);
    for (int k = 0; k < s_numOrderTests; k++) {
        OrderTest& t = s_orderTests[k];
        if (t.at <= 0.0f || now < t.at || player == NULL) {
            continue;
        }
        t.at = 0.0f;
        State* nearest = NULL;
        float bestD = 1e30f;
        for (int i = 0; i < NumStates(); i++) {
            State* o = StateAt(i);
            float d = DistanceXY(ToVec(o->ai->m_position), ToVec(player->m_position));
            if (Speaker(o) && o->squadId > 0 && d < bestD) {
                bestD = d;
                nearest = o;
            }
        }
        State* leader = SquadLeaderOf(nearest);
        Say("order test: %s by %p's squad leader %p", kIntents[t.intent].name, nearest != NULL ? nearest->ai : NULL,
            leader != NULL ? leader->ai : NULL);
        SpeechOrder(leader, t.intent, "the order test");
    }
    if (now < s_nextAssign) {
        return;
    }
    s_nextAssign = now + 0.5f;
    for (int i = 0; i < NumStates(); i++) {
        State* s = StateAt(i);
        if (s->voice == 0 && Speaker(s)) {
            GiveVoice(s);
        }
    }
}

bool SpeechOn() { return s_on; }

}  // namespace nai

void NativeSpeechDirectorLevelStart(int mission, int stage, bool multiplayer) {
    using namespace nai;
    s_on = false;
    s_numLines = 0;
    s_numVoices = 0;
    s_numShared = 0;
    s_characterBank = 0;
    s_sceneUntil = 0.0f;
    s_nextAssign = 0.0f;
    s_heardWhat = NULL;
    s_scriptShouts = 0;
    s_numPending = 0;
    s_nextTaunt = 0.0f;
    s_ex.on = false;
    s_nextChat = 0.0f;
    s_numConvs = 0;
    s_numPatterns = 0;
    s_numSceneScripts = 0;
    s_numAssign = 0;
    ReadOrderTests();
    s_wasPressed = false;
    const char* env = getenv("FRONTLINE_SPEECH");
    if (multiplayer || (env != NULL && strcmp(env, "0") == 0)) {
        return;
    }
    const NativeSpeechTable* t = NativeSpeechLinesFor(mission, stage);
    if (t == NULL) {
        return;
    }
    s_mission = mission;
    s_stage = stage;
    s_on = true;
    PickVoices(t);
    PickLines(t);
    ReadAssignments();
}

int NativeSpeechShoutRoute(BSObject* script, int variant) {
    using namespace nai;
    if (!s_on || script == NULL) {
        return -1;
    }
    if (variant >= NATIVE_SPEECH_CHARACTER_VARIANT && s_characterBank > 0) {
        const int donor = frontline::imports::SpeechRoute(s_mission, s_stage, s_characterBank);
        if (++s_scriptShouts <= 20 || s_scriptShouts % 50 == 0) {
            Say("%s's own shout #%d (variant %d) goes to Load%d (route %d)", script->m_class->m_name, s_scriptShouts,
                variant, s_characterBank, donor);
        }
        return donor >= 0 ? donor : -1;
    }
    for (int i = 0; i < NumStates(); i++) {
        State* s = StateAt(i);
        if (ScriptOf(s->ai) != script || !Speaker(s)) {
            continue;
        }
        if (s->voice == 0) {
            GiveVoice(s);
        }
        int donor = VoiceDonor(s->voice);
        if (++s_scriptShouts <= 20 || s_scriptShouts % 50 == 0) {
            Say("%p's own shout #%d (variant %d) goes to voice %d (route %d)", s->ai, s_scriptShouts, variant,
                s->voice, donor);
        }
        return donor;
    }
    return -1;
}

void NativeSpeechSceneLine() {
    using namespace nai;
    if (s_on && !frontline::speech::Speaking()) {
        if (Now() >= s_sceneUntil) {
            Say("a scene line: quiet for %.0f s", kSceneHold);
        }
        s_sceneUntil = Now() + kSceneHold;
    }
}
