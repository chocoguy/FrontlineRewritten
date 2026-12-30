// Enlisted men ask for the papers (DisguiseInternal.h, ROADMAP GP17 S2).
//
// A calm grunt or guard who sees the player pass close by stops, turns to him and asks.
// The player holds up his papers (fires with them in hand); the man looks at them, gives
// them back and goes on with what he did, and doesn't ask again. Not shown them, he insists
// once, then knows. If the player is out of his sight by then, he'll ask when they meet
// again. One man asks at a time, with a rest between two, and not every man asks at all.
//
// An NCO or an officer needs no papers. He asks what's the matter with the player, looks
// him up and down for some seconds, and then knows him. Getting out of his sight, or far
// enough away, before that saves the disguise; so does killing him unseen.
//
// The gestures are those of the disc's own paper check, On Track's AskForPapers.
//
// FRONTLINE_DISGUISE_ASK=all makes every enlisted man ask, =none nobody, and =leaders only NCOs
// and officers (for tests).
#include <stdlib.h>
#include <string.h>

#include "ai/enhanced/DisguiseInternal.h"
#include "audio/Speak.h"
#include "frontline/speech.h"
#include "script/ScriptGameObject.h"
#include "script/ScriptObject.h"
#include "script/ScriptTypes.h"

namespace disguise {
namespace questions {
namespace {

using nai::State;

// State::papers
enum {
    PAPERS_UNDECIDED,
    PAPERS_ASKS,     // for certain, the next time he sees the player close by
    PAPERS_NEVER,    // he isn't one to ask
    PAPERS_CLEARED,  // he has seen them
};

// The gestures (animation states).
const int kHalt = 6299;       // a hand up, a step forward, and the hand out for the papers
const int kHandOut = 6300;    // that, for as long as it takes
const int kGiveBack = 6322;   // and waves him on
// Looking at the papers: with his head to one side, to the other, up and down, or with a
// look around. One is picked; each ends with 0.
const int kLooks[][4] = {{6302, 6303, 6304, 0}, {6305, 6306, 6307, 0}, {6301, 0}, {6308, 0}};

// A leader's: he says something with his hands behind his back, then puts them on his hips
// and looks the player over, first from one side, then from the other, for as long as it
// takes.
const int kRemark = 6318;
const int kStudies[] = {6312, 6313, 6314, 6315, 6316, 6317};
const int kNumStudies = sizeof(kStudies) / sizeof(kStudies[0]);

const float kStep = 2.6f;   // meters: closer, he doesn't step forward (nor from his post)
const float kBlocked = 2.0f;  // meters: he can still be in the player's way
const float kFloor = 1.3f;  // meters up or down: further is another floor
const float kLost = 1.0f;   // s out of a leader's sight before he gives up
const float kLostRest = 4.0f;  // s till the next question once a man lost sight of him

enum Phase { NOBODY, TURNING, HALTING, WAITING, LOOKING, GIVING_BACK, TURNING_BACK, REMARKING, STUDYING };
Phase s_phase;
bool s_insists;       // he has asked once already
bool s_shown;         // the papers were held up
float s_until;        // how long he waits
float s_next;         // when the next may be asked
const int* s_look;    // the rest of his look at the papers
int s_study;          // how many of kStudies he has done
float s_seen;         // s the leader has studied the player
float s_lastSeen;     // when he last saw him
float s_lastUpdate;
const CAIObject* s_blocked;  // the man in whose way the player stands
int s_test;           // FRONTLINE_DISGUISE_ASK: 1 all, -1 none, -2 leaders

struct Spoken {
    frontline::speech::Line line;
    float seconds;
};
struct Lines {
    int num;
    Spoken lines[NATIVE_DISGUISE_MAX_LINES];
};
Lines s_ask, s_insist, s_accept, s_refuse, s_remark, s_recognize;

void Find(const NativeDisguiseLines& ids, Lines* out) {
    out->num = 0;
    for (int i = 0; i < ids.num; i++) {
        NativeSpeechSource at;
        Spoken& s = out->lines[out->num];
        if (!NativeSpeechFind(ids.ids[i], &at, &s.seconds)) {
            Say("no line %s", ids.ids[i]);
            continue;
        }
        s.line = {at.mission, at.stage, at.bank, at.category, at.variant};
        frontline::speech::NeedBank(at.mission, at.stage, at.bank);
        out->num++;
    }
}

float Speak(State* s, const Lines& lines) {
    const BSObject* script = nai::ScriptOf(s->ai);
    if (lines.num == 0 || script == NULL || script->m_gameObject == NULL) {
        return 0.0f;
    }
    const Spoken& said = lines.lines[(int)(nai::Random() * lines.num)];
    if (frontline::speech::Speak(script->m_gameObject->GetSceneNode(), said.line) == -1) {
        Say("%d can't say %d:%d", s->record, said.line.category, said.line.variant);
        return 0.0f;
    }
    s->talkUntil = nai::Now() + said.seconds;  // (the speech director leaves him alone)
    s->speechRest = s->talkUntil + 5.0f;
    return said.seconds;
}

bool Enlisted(const State* s) {
    return s->rank == NATIVE_RANK_GRUNT || s->rank == NATIVE_RANK_GUARD || s->rank == NATIVE_RANK_NONE;
}

bool Leader(const State* s) { return s->rank == NATIVE_RANK_NCO || s->rank == NATIVE_RANK_OFFICER; }

// Meters to the player, across the ground; far on another floor.
float Away(const State* s) {
    const nai::Vec3 at = nai::ToVec(s->ai->m_position), you = nai::ToVec(nai::PlayerAI()->m_position);
    return at.z - you.z > kFloor || you.z - at.z > kFloor ? 1000.0f : nai::DistanceXY(at, you);
}

// Whether he could ask him now: he sees him close by, or has walked into him.
bool Meets(const State* s) {
    const float reach = Leader(s) ? g_rules.leaderReach : g_rules.reach;
    const float side = Leader(s) ? g_rules.leaderSide : g_rules.side;
    if (!s->soldier || !s->hostile || s->knows || s->rank == NATIVE_RANK_CONTRACTOR || !nai::Alive(s->ai) ||
        Away(s) >= reach || !held::Calm(s)) {
        return false;
    }
    return Sees(s, reach + 1.0f, side * 0.017453292f) || (s->ai == s_blocked && Away(s) < kBlocked);
}

// Whether he still has the player before him. (Right up close, his eyes go over him.)
bool HasHim(const State* s) {
    return Sees(s) || (Away(s) < kBlocked && nai::ClearSight(nai::EyeOf(s->ai), nai::PlayerEye(), NULL));
}

// One of the disc's own checks is on, close by: it asks by itself.
bool DiscAsks() {
    for (int i = 0; i < nai::NumStates(); i++) {
        const State* s = nai::StateAt(i);
        const BSObject* script = s->soldier && nai::Alive(s->ai) ? nai::ScriptOf(s->ai) : NULL;
        if (script != NULL && IsClass(script, "AskForPapers") && Away(s) < g_rules.gone &&
            script->m_threads[1].m_state >= 1006 && script->m_threads[1].m_state <= 1069) {
            return true;
        }
    }
    return false;
}

void End(const char* how, float rest) {
    s_phase = NOBODY;
    s_next = nai::Now() + rest;
    held::LetGo(how);
}

void Halt(State* s) {
    s_phase = HALTING;
    s_shown = false;
    held::Play(kHalt, !s_insists && held::Walks() && Away(s) > kStep);
    Speak(s, s_insists ? s_insist : s_ask);
    Say("%d %s", s->record, s_insists ? "insists" : "asks for the papers");
}

void Remark(State* s) {
    s_phase = REMARKING;
    s_study = 0;
    s_seen = 0.0f;
    s_lastSeen = s_lastUpdate = nai::Now();
    held::Play(kRemark);
    Speak(s, s_remark);
    Say("%d wonders about him", s->record);
}

// A leader has the player before him. Whether that's over.
bool Study(State* s, float now) {
    const float passed = now - s_lastUpdate;
    s_lastUpdate = now;
    if (HasHim(s) && Away(s) < g_rules.leaderGone) {
        s_lastSeen = now;
        s_seen += s_phase == STUDYING ? passed : 0.0f;
    }
    if (now - s_lastSeen > kLost) {
        s->wondersAt = now + g_rules.leaderRest;
        End("he has lost sight of him", 0.0f);
        return true;
    }
    if (s_seen < g_rules.study) {
        return false;
    }
    Speak(s, s_recognize);
    Learn(s, "recognizes him");
    End("he knows", g_rules.rest);
    return true;
}

void Wait() {
    s_phase = WAITING;
    s_until = nai::Now() + (s_insists ? g_rules.again : g_rules.wait);
    held::Play(kHandOut);
}

}  // namespace

void LevelStart() {
    Find(g_rules.ask, &s_ask);
    Find(g_rules.insist, &s_insist);
    Find(g_rules.accept, &s_accept);
    Find(g_rules.refuse, &s_refuse);
    Find(g_rules.remark, &s_remark);
    Find(g_rules.recognize, &s_recognize);
    const char* test = getenv("FRONTLINE_DISGUISE_ASK");
    s_test = test == NULL ? 0 : strcmp(test, "all") == 0 ? 1 : strcmp(test, "none") == 0 ? -1
             : strcmp(test, "leaders") == 0 ? -2 : 0;
}

void Reset() {
    s_phase = NOBODY;
    s_insists = s_shown = false;
    s_next = 0.0f;
    s_look = NULL;
    s_blocked = NULL;
}

void Think(float now) {
    // Who is on his guard, by a noise or a body, wants to see them (again).
    for (int i = 0; i < nai::NumStates(); i++) {
        State* s = nai::StateAt(i);
        if (s->soldierScript && s->hostile && !s->knows && Enlisted(s) && nai::Alive(s->ai) && s_test >= 0) {
            const int logic = nai::LogicState(s->ai);
            if ((logic == 14 || logic == 15) && !s->uneasy) {
                s->papers = PAPERS_ASKS;
                Say("%d is uneasy", s->record);
            }
            s->uneasy = logic >= 14;
        }
    }
    if (s_phase != NOBODY || !Holds() || Blown() || !held::CanPlay(kHalt) || DiscAsks()) {
        return;
    }
    State* nearest = NULL;
    for (int i = 0; i < nai::NumStates(); i++) {
        State* s = nai::StateAt(i);
        // Leaders come first, and don't wait their turn.
        const bool leader = Leader(s);
        if (leader ? s_test == -1 || now < s->wondersAt
                   : now < s_next || s->papers == PAPERS_NEVER || s->papers == PAPERS_CLEARED) {
            continue;
        }
        if (!Meets(s)) {
            continue;
        }
        if (!leader && s->papers == PAPERS_UNDECIDED) {
            const float share = s->rank == NATIVE_RANK_GUARD ? g_rules.guards : g_rules.grunts;
            const bool asks = s_test == 0 ? nai::Random() < share : s_test > 0;
            s->papers = asks ? PAPERS_ASKS : PAPERS_NEVER;
            if (s->papers == PAPERS_NEVER) {
                Say("%d lets him pass", s->record);
                continue;
            }
        }
        if (nearest == NULL || (leader == Leader(nearest) ? Away(s) < Away(nearest) : leader)) {
            nearest = s;
        }
    }
    if (nearest == NULL || !held::Take(nearest)) {
        return;
    }
    s_insists = false;
    s_phase = TURNING;
    if (!held::Turn()) {
        Leader(nearest) ? Remark(nearest) : Halt(nearest);
    }
}

void Update() {
    if (s_phase == NOBODY) {
        return;
    }
    State* s = held::Who();
    if (s == NULL) {
        s_phase = NOBODY;  // his script has him: he's dead, or on to something
        s_next = nai::Now() + g_rules.rest;
        return;
    }
    if (!Holds() && HasHim(s)) {
        Learn(s, "sees him armed");
    }
    if (s->knows || Blown()) {
        End(s->knows ? "he knows" : "the disguise is blown", g_rules.rest);
        return;
    }
    const float now = nai::Now();
    if ((s_phase == REMARKING || s_phase == STUDYING) && Study(s, now)) {
        return;
    }
    if (s_shown && s_phase == WAITING) {
        s_look = kLooks[(int)(nai::Random() * (sizeof(kLooks) / sizeof(kLooks[0])))];
        s_phase = LOOKING;
        held::Play(*s_look++);
        return;
    }
    if (s_phase == WAITING && !s_insists && Away(s) > g_rules.gone) {
        s_until = now;
    }
    if (s_phase == WAITING && now >= s_until) {
        if (!HasHim(s)) {
            End("he has lost sight of him", kLostRest);
        } else if (!s_insists) {
            s_insists = true;
            Halt(s);
        } else {
            Speak(s, s_refuse);
            Learn(s, "isn't shown any papers");
            End("he knows", g_rules.rest);
        }
        return;
    }
    if (!held::Done()) {
        return;
    }
    switch (s_phase) {
    case TURNING:
        Leader(s) ? Remark(s) : Halt(s);
        break;
    case REMARKING:
        s_phase = STUDYING;
        // fall through
    case STUDYING:
        if (s_study >= kNumStudies || !held::Turn()) {
            held::Play(kStudies[s_study < kNumStudies ? s_study++ : kNumStudies - 1]);
        }
        break;
    case HALTING:
        Wait();
        break;
    case WAITING:
        if (!held::Turn()) {
            held::Play(kHandOut);
        }
        break;
    case LOOKING:
        if (*s_look != 0) {
            held::Play(*s_look++);
            break;
        }
        s_phase = GIVING_BACK;
        s->papers = PAPERS_CLEARED;
        held::Play(kGiveBack);
        Speak(s, s_accept);
        Say("%d has seen his papers", s->record);
        break;
    case GIVING_BACK:
        s_phase = TURNING_BACK;
        if (held::TurnBack()) {
            break;
        }
        // fall through
    case TURNING_BACK:
        End("he goes on", g_rules.rest);
        break;
    default:
        break;
    }
}

void Shown() {
    Say("the papers are held up");
    s_shown = true;
    State* asks = held::Who();
    // Whoever is close and looks at them needn't ask.
    for (int i = 0; i < nai::NumStates(); i++) {
        State* s = nai::StateAt(i);
        if (s != asks && s->papers != PAPERS_CLEARED && Enlisted(s) && Meets(s)) {
            s->papers = PAPERS_CLEARED;
            Say("%d sees his papers", s->record);
        }
    }
}

void Bumped(State* s) {
    if (Enlisted(s) && s->papers != PAPERS_CLEARED && s->papers != PAPERS_ASKS) {
        s->papers = PAPERS_ASKS;
        s_blocked = s->ai;
        s_next = 0.0f;
        Say("the player is in %d's way", s->record);
    }
}

}  // namespace questions
}  // namespace disguise
