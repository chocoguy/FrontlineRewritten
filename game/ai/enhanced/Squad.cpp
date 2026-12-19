// Rewritten's squad AI (GP9; docs/port/squad-ai-plan.md): the squads.
//
// While the Squad AI setting is on (SquadOn), every few tenths of a second
// (the profile's squadThink):
// - Fireteams: enemy soldiers are grouped by nearness within one pocket of
//   the path graph (the pockets are joined only by doors and scripted moves):
//   up to the profile's teamSize, led by a Roamer where there is one. A member
//   who falls too far behind or ends up in another pocket leaves; a team of
//   one joins a neighbour with room.
// - Squads: fireteams near each other in one pocket, up to teamsPerSquad.
// - What a squad knows (its blackboard): where the player was last seen by
//   any member and when, who sees him now, its losses, and whether he's
//   reloading or hurt (PlayerPressed). Members fighting the player who can't
//   see him are given the squad's last sighting (m_lastSeenPosition: their
//   aim and their scripts' searches go there), and members not yet fighting
//   are called out wherever they stand in the squad.
// - Its state: unaware, alerted, engage, assault, fall back or search, from
//   the blackboard. Q2 decides them; Q3 and Q4 act on them (in Q2 only the
//   flanking jobs act, through cover.cpp, as the director's roles did).
// - Jobs (Q3, fire and maneuver), in engage:
//   - overwatch: at cover and seeing the player (or suppressing him);
//   - bound: a Roamer settled at its cover for the profile's boundHold is
//     sent to better cover (tactics.cpp: hidden, able to fire, gaining
//     ground, reached by a covered route) while a squadmate sees or
//     suppresses the player, one or a few at a time (maxBounders), never
//     while a flanker is still on its way;
//   - flank: the squad's flankers (squadFlankers, once it has flankMin
//     members) are its Roamers furthest off to the side, sent to cover at
//     least 60 degrees round the player by the most hidden route;
//   - hold: everyone else.
// - Orders: a move is a cover point. The soldier is told its cover is lost
//   (event 0x3E), its script picks again, and the cover chooser hands it the
//   ordered one (OrderedCover); it doesn't charge meanwhile
//   (SquadChargeVerdict). It arrives (overwatch), or gives up after a time
//   fitted to the walk and avoids that cover for 20 s.
// - Suppression: when no member sees the player, up to the profile's
//   suppressors fighting him that can see where he was last seen keep firing
//   there for 5 s after the sighting: their scripts are told they see him
//   (NativeAISuppressing), their aim goes to that spot (aim.cpp), and they
//   learn nothing of where he really is. Also while the squad falls back.
// - Flush (Q4): a player hidden for the profile's flushAfter (while the squad
//   still engages) gets a grenade from the nearest Roamer 10 to 30 from his
//   last spot that is ready to throw (Anim global 30) and has a grenade
//   (word 32), preferring one whose Anim state handles event 0xAA (the
//   throw check, at once). It's told to throw (Anim global 31, which its
//   throw check takes instead of the roll) and sent 0xAA; without a handler
//   its next attack loop throws. The throw
//   still goes through SetupGrenadeShot and GP13's gate. Not thrown within
//   4 s, the order is taken back. The suppressors keep watching that spot.
//   At most one every 12 s.
// - Assault (Q4): the closest Roamers fighting him (the profile's chargers,
//   always leaving one) rush him for the 6 s the assault lasts: their charge
//   roll always charges (SquadChargeVerdict), they take no cover
//   (SquadCharging), their "may charge" word (8) is set and their attack
//   distance (word 21) cut to 6 so they run in close, both put back after;
//   each second it's sent the charge event (0x7A) where its state handles
//   it (Attack), else cover lost where that's handled (so it goes through
//   Attack, where the roll is); a soldier whose state takes neither isn't
//   picked (BSEventFindDeclaredState says which).
//   One whose charge finds no way to him (the script's "gave up", global 25)
//   stops rushing.
//   An assault starts when a member sees him within 2 s of his starting to
//   reload or becoming badly hurt, or within 5 s of a flush grenade.
// - Fall back (Q4): half the squad's Roamers at a time, the furthest forward
//   first, are sent to cover at least 5 further from the player by covered
//   routes (or, failing that, cover hidden from him that doesn't face him);
//   the rest keep firing, and suppress if he hides. Nobody charges while the
//   squad falls back.
// - Search (Q4): each Roamer gets a different spot the player could have
//   reached unseen (tactics.cpp's SearchSpots, up to the profile's
//   searchSpots, the walk he could have made growing with time). One member
//   stays watching his last spot (a non-Roamer if the squad has one). A
//   searcher fighting him gets the spot as where he was last seen. One in
//   Alert or another unengaged state hears a noise there (0x34); one still
//   attacking runs there the way the scripts hunt a hidden player, by a
//   charge at where he was last seen (the assault's words and nudges, no
//   cover; its "gave up" flag cleared for the new place). A spot come within 6 of, not reached in 8 s plus
//   a second per 2 away, or that its charge can't reach, is marked searched
//   and another given.
// - Voice barks (Q5): the scripts' own lines, through their voice thread
//   (event 37 with a voice state): a combat shout on first contact, on
//   finding him again and on an assault (the nearest member who sees him,
//   or a rusher); "moving to cover" from a soldier sent on a bound, flank or
//   fall back; "grenade" from a flusher. At most one per squad every
//   barkRest, and only from a soldier whose own gate would let the line
//   play (so none is spent on silence).
//
// State lives in each soldier's nai::State (team and squad numbers, 1-based),
// since the state table moves entries when soldiers are removed.

#include <math.h>
#include <string.h>

#include "ai/enhanced/AIInternal.h"
#include "frontline/editor.h"
#include "script/ScriptGameObject.h"
#include "ai/CoverPoint.h"
#include "script/ScriptEvents.h"
#include "script/ScriptObject.h"
#include "script/ScriptTypes.h"

namespace nai {
namespace {

const int kMaxTeams = 96;
const int kMaxSquads = 48;
const float kJoinTeam = 15.0f;     // a loner joins a team whose middle is this close
const float kLeaveTeam = 25.0f;    // and leaves it this far from the middle
const float kMergeLoner = 25.0f;   // a team of one merges into one this close
const float kJoinSquad = 40.0f;    // a team joins a squad this close
const float kLeaveSquad = 55.0f;
const float kFallBackHold = 10.0f; // s a squad keeps falling back
const float kAssaultHold = 6.0f;   // s a squad keeps assaulting
const float kForget = 60.0f;       // s after the last sighting a search gives up
const float kAssaultRange = 25.0f; // assault only on a player this close
const float kAssaultRest = 12.0f;  // s after an assault before the next

const char* const kStateNames[] = {"unaware", "alerted", "engage", "assault", "fall back", "search"};
const char* const kJobNames[] = {"none", "hold", "overwatch", "bound", "flank", "assault", "fall back", "search"};
const float kSuppressWindow = 5.0f; // s after the last sighting that suppressors keep firing
const float kBoundReach = 30.0f;    // walking reach of a bound
const float kFlankReach = 45.0f;
const float kBoundMargin = 2.0f;    // how much better a bound's cover must score
const float kBadCoverTime = 20.0f;  // s a cover it couldn't reach is left alone
const float kFlankRest = 15.0f;     // s before a flanker can be picked again
const float kFallBackReach = 40.0f;
const float kFlushRest = 12.0f;     // s between a squad's flush grenades
const float kFlushedFor = 5.0f;     // s after a flush grenade that his coming out sets off an assault
const float kChargeClose = 6.0f;    // a charger's attack distance (word 21)
const float kSearchStay = 8.0f;     // s a searcher gets to reach its spot, plus a second per 2 away
const float kSearched = 6.0f;       // this close, a spot counts as searched
const int kMaxVisited = 16;
const int kMaxSpots = 8;
// SoldierA_Roamer's instance words and events (enemy_fists.cpp).
const int kMayCharge = 8;
const int kAttackDistance = 21;
const int kChargeEvent = 0x7A;
const int kCoverLostEvent = 0x3E;
const int kThrowEvent = 0xAA;       // its Anim thread: throw a grenade if it can
const int kGrenadeSlot = 32;        // word: the grenade's weapon slot, -1 none
const int kThrowReady = 30;         // Anim thread globals: may throw again
const int kThrowTold = 31;          //   told to throw (skips the roll)
const float kFlushWait = 4.0f;      // s a flusher stays told to throw
const int kChargeState = 59;        // ChargeTarget (logic thread)
const int kHeardEvent = 0x34;       // a heard noise (Alert and the other unengaged states)
// Voice barks: event 37 moves the voice thread (2) to the state its data
// names, which plays a category of line unless that soldier's own gate (a
// thread 2 global, re-armed by a timer) says it spoke lately.
const int kVoiceEvent = 37;
struct Voice {
    int state;
    int gate;
    const char* what;
};
const Voice kShout = {8, 6, "combat shout"};      // category 3, re-armed after 8-12 s
const Voice kMoving = {11, 9, "moving to cover"}; // category 4, 3-4 s
const Voice kGrenade = {13, 10, "grenade"};       // category 5, 10 s
const float kBarkFor = 2.0f;        // s a state change's bark waits for a speaker
const int kGaveUpCharging = 25;     // logic thread global: a charge found no way, for a while

struct Team {
    int count;
    int squad;   // 1-based, 0 none
    int pocket;  // -2: none yet
    Vec3 center;
    CAIObject* leader;
};

struct Squad {
    int teams;   // how many teams are in it
    int count;   // members alive
    int peak;    // most members it has had
    int dead;    // members lost (counted when they die in it)
    int pocket;
    Vec3 center;
    int state;
    float stateSince;
    bool known;  // the player has been seen
    Vec3 knownAt;
    float knownTime;
    int seeing;  // members who see him now
    int fellBackAt;  // losses when it last fell back
    float assaultEnded;  // when its last assault ended
    bool chargersPicked;  // this assault's
    float nextFlush;
    float flushedAt;
    Vec3 visited[kMaxVisited];  // this search's searched spots
    int numVisited;
    float nextSearchPlan;
    float nextBark;
    int barkFor;        // a state change to bark about: the state + 1, 0 none
    float barkForSince;
};

Team s_teams[kMaxTeams];
Squad s_squads[kMaxSquads];
float s_nextThink;
// When the player last started reloading or became badly hurt
// (PlayerPressed going on): an assault answers that moment, not the state.
const float kPressedFor = 2.0f;
bool s_wasPressed;
float s_pressedAt = -100.0f;

// Each enemy soldier this think.
struct Member {
    State* s;
    Vec3 at;
    int pocket;
};
Member s_members[192];
int s_numMembers;

int PocketAt(const Vec3& at) {
    int node = NavNearest(at);
    return node >= 0 ? NavPocket(node) : -1;
}

bool Same(int pocketA, int pocketB) { return pocketA == pocketB; }

int NewTeam() {
    for (int t = 0; t < kMaxTeams; t++) {
        if (s_teams[t].count == 0 && s_teams[t].pocket == -2) {
            s_teams[t].squad = 0;
            return t;
        }
    }
    return -1;
}

int NewSquad() {
    for (int q = 0; q < kMaxSquads; q++) {
        if (s_squads[q].teams == 0 && s_squads[q].peak == 0) {
            memset(&s_squads[q], 0, sizeof(s_squads[q]));
            s_squads[q].stateSince = Now();
            return q;
        }
    }
    // Reuse an empty one that has had members.
    for (int q = 0; q < kMaxSquads; q++) {
        if (s_squads[q].teams == 0) {
            memset(&s_squads[q], 0, sizeof(s_squads[q]));
            s_squads[q].stateSince = Now();
            return q;
        }
    }
    return -1;
}

// The teams' and squads' sizes and middles, from their members.
void Tally() {
    for (int t = 0; t < kMaxTeams; t++) {
        s_teams[t].count = 0;
        s_teams[t].center = Vec3();
        s_teams[t].leader = NULL;
    }
    for (int i = 0; i < s_numMembers; i++) {
        State* s = s_members[i].s;
        if (s->team <= 0) {
            continue;
        }
        Team& t = s_teams[s->team - 1];
        t.count++;
        t.center += s_members[i].at;
        if (t.leader == NULL || (s->roamer && !Find(t.leader)->roamer)) {
            t.leader = s->ai;
        }
    }
    for (int q = 0; q < kMaxSquads; q++) {
        s_squads[q].teams = 0;
        s_squads[q].count = 0;
        s_squads[q].center = Vec3();
    }
    for (int t = 0; t < kMaxTeams; t++) {
        Team& team = s_teams[t];
        if (team.count == 0) {
            team.pocket = -2;
            team.squad = 0;
            continue;
        }
        team.center = team.center * (1.0f / team.count);
        if (team.squad > 0) {
            Squad& q = s_squads[team.squad - 1];
            q.teams++;
            q.count += team.count;
            q.center += team.center * (float)team.count;
            q.pocket = team.pocket;
        }
    }
    for (int q = 0; q < kMaxSquads; q++) {
        Squad& squad = s_squads[q];
        if (squad.count > 0) {
            squad.center = squad.center * (1.0f / squad.count);
            if (squad.count > squad.peak) {
                squad.peak = squad.count;
            }
        }
    }
}

void FormTeams() {
    // Members who drifted off or changed pockets leave.
    for (int i = 0; i < s_numMembers; i++) {
        State* s = s_members[i].s;
        if (s->team <= 0) {
            continue;
        }
        Team& t = s_teams[s->team - 1];
        if (!Same(t.pocket, s_members[i].pocket) || DistanceXY(t.center, s_members[i].at) > kLeaveTeam) {
            Trace("%p leaves team %d", s->ai, s->team);
            s->team = 0;
        }
    }
    Tally();
    // Loners join the nearest team with room, or start one.
    for (int i = 0; i < s_numMembers; i++) {
        State* s = s_members[i].s;
        if (s->team > 0) {
            continue;
        }
        int best = -1;
        float bestD = kJoinTeam;
        for (int t = 0; t < kMaxTeams; t++) {
            Team& team = s_teams[t];
            if (team.count == 0 || team.count >= g_profile.teamSize || !Same(team.pocket, s_members[i].pocket)) {
                continue;
            }
            float d = DistanceXY(team.center, s_members[i].at);
            if (d < bestD) {
                bestD = d;
                best = t;
            }
        }
        if (best < 0) {
            best = NewTeam();
            if (best < 0) {
                continue;
            }
            s_teams[best].pocket = s_members[i].pocket;
            s_teams[best].center = s_members[i].at;
        }
        s->team = best + 1;
        s_teams[best].count++;
        Trace("%p joins team %d", s->ai, s->team);
    }
    Tally();
    // A team of one merges into a neighbour with room.
    for (int i = 0; i < s_numMembers; i++) {
        State* s = s_members[i].s;
        if (s->team <= 0 || s_teams[s->team - 1].count != 1) {
            continue;
        }
        int best = -1;
        float bestD = kMergeLoner;
        for (int t = 0; t < kMaxTeams; t++) {
            Team& team = s_teams[t];
            if (t == s->team - 1 || team.count == 0 || team.count >= g_profile.teamSize ||
                !Same(team.pocket, s_members[i].pocket)) {
                continue;
            }
            float d = DistanceXY(team.center, s_members[i].at);
            if (d < bestD) {
                bestD = d;
                best = t;
            }
        }
        if (best >= 0) {
            s_teams[s->team - 1].count = 0;
            s->team = best + 1;
            s_teams[best].count++;
            Trace("%p merges into team %d", s->ai, s->team);
        }
    }
    Tally();
}

void FormSquads() {
    for (int t = 0; t < kMaxTeams; t++) {
        Team& team = s_teams[t];
        if (team.count == 0 || team.squad == 0) {
            continue;
        }
        Squad& q = s_squads[team.squad - 1];
        if (!Same(q.pocket, team.pocket) || DistanceXY(q.center, team.center) > kLeaveSquad) {
            Trace("team %d leaves squad %d", t + 1, team.squad);
            team.squad = 0;
        }
    }
    Tally();
    for (int t = 0; t < kMaxTeams; t++) {
        Team& team = s_teams[t];
        if (team.count == 0 || team.squad != 0) {
            continue;
        }
        int best = -1;
        float bestD = kJoinSquad;
        for (int q = 0; q < kMaxSquads; q++) {
            Squad& squad = s_squads[q];
            if (squad.teams == 0 || squad.teams >= g_profile.teamsPerSquad || !Same(squad.pocket, team.pocket)) {
                continue;
            }
            float d = DistanceXY(squad.center, team.center);
            if (d < bestD) {
                bestD = d;
                best = q;
            }
        }
        if (best < 0) {
            best = NewSquad();
            if (best < 0) {
                continue;
            }
            s_squads[best].pocket = team.pocket;
            s_squads[best].center = team.center;
        }
        team.squad = best + 1;
        s_squads[best].teams++;
        Trace("team %d joins squad %d", t + 1, team.squad);
    }
    Tally();
    for (int i = 0; i < s_numMembers; i++) {
        State* s = s_members[i].s;
        s->squadId = s->team > 0 ? s_teams[s->team - 1].squad : 0;
    }
}

void SetState(int q, Squad& squad, int state, float now) {
    if (squad.state == state) {
        return;
    }
    Trace("squad %d: %s -> %s (%d alive of %d, %d lost)", q + 1, kStateNames[squad.state], kStateNames[state],
          squad.count, squad.peak, squad.dead);
    // First contact, or found again: a combat shout. An assault: the same.
    bool contact = state == SQUAD_ENGAGE && squad.state != SQUAD_ASSAULT && squad.state != SQUAD_FALL_BACK;
    if (contact || state == SQUAD_ASSAULT) {
        squad.barkFor = state + 1;
        squad.barkForSince = now;
    }
    squad.state = state;
    squad.stateSince = now;
    squad.chargersPicked = false;
    if (state == SQUAD_SEARCH) {
        squad.numVisited = 0;
    }
}

void Decide(int q, Squad& squad, float now, CAIObject* player, bool anyFighting) {
    float since = now - squad.stateSince;
    bool fresh = squad.known && now - squad.knownTime < g_profile.searchAfter;
    if (!squad.known) {
        SetState(q, squad, anyFighting ? SQUAD_ALERTED : SQUAD_UNAWARE, now);
        return;
    }
    if (!fresh) {
        if (now - squad.knownTime > kForget) {
            SetState(q, squad, SQUAD_ALERTED, now);
        } else {
            SetState(q, squad, SQUAD_SEARCH, now);
        }
        return;
    }
    if (squad.state == SQUAD_FALL_BACK && since < kFallBackHold) {
        return;
    }
    if (squad.state == SQUAD_ASSAULT) {
        if (since < kAssaultHold) {
            return;
        }
        squad.assaultEnded = now;
    }
    // Heavy losses (as many lost as are left, two at least), in a fight
    // already under way: each new loss sends the survivors back. (Losses can
    // come from fights with the player's allies, and squads take in
    // reinforcements, so peak size alone says little.)
    bool fighting = squad.state == SQUAD_ENGAGE || squad.state == SQUAD_ASSAULT || squad.state == SQUAD_SEARCH;
    bool heavyLosses = squad.dead >= 2 && squad.dead >= squad.count;
    if (fighting && heavyLosses && squad.dead > squad.fellBackAt) {
        squad.fellBackAt = squad.dead;
        SetState(q, squad, SQUAD_FALL_BACK, now);
        return;
    }
    // Assault: a moment of weakness (reloading, badly hurt, or flushed out
    // by a grenade) that a member sees, not a standing condition, and not
    // again for a while.
    bool flushed = squad.flushedAt > 0.0f && now - squad.flushedAt < kFlushedFor;
    bool pressed = now - s_pressedAt < kPressedFor;
    if (g_profile.assault && squad.state != SQUAD_ASSAULT && (pressed || flushed) && squad.count >= 2 &&
        squad.seeing > 0 && now - squad.assaultEnded >= kAssaultRest &&
        DistanceXY(squad.center, ToVec(player->m_position)) < kAssaultRange) {
        SetState(q, squad, SQUAD_ASSAULT, now);
        return;
    }
    SetState(q, squad, SQUAD_ENGAGE, now);
}

bool AtCover(const State* s) { return s->ai->m_pCoverPoint != NULL && s->ai->m_atCoverPoint; }

// How long it has stood at the same cover.
void Settle(State* s, float now) {
    CCoverPoint* c = AtCover(s) ? s->ai->m_pCoverPoint : NULL;
    if (c != s->heldCover) {
        s->heldCover = c;
        s->heldSince = now;
    }
}

void ClearOrder(State* s) { s->orderCover = 0; }

bool Handles(const State* s, int thread, int event);

// Whether its line would play now: a voice thread that takes the event, and
// its gate open.
bool CanSpeak(const State* s, const Voice& v) {
    BSObject* script = ScriptOf(s->ai);
    if (script == NULL || script->m_class == NULL || script->m_class->m_numThreads < 3 || !Alive(s->ai) ||
        !Handles(s, 2, kVoiceEvent)) {
        return false;
    }
    u32* globals = script->m_threads[2].m_globals;
    return globals != NULL && globals[v.gate] == 0;
}

// One line from the squad, at most every barkRest.
bool Bark(State* s, const Voice& v, const char* why, float now) {
    if (s == NULL || s->squadId <= 0) {
        return false;
    }
    Squad& squad = s_squads[s->squadId - 1];
    if (now < squad.nextBark || !CanSpeak(s, v)) {
        return false;
    }
    squad.nextBark = now + g_profile.barkRest;
    BSObject* script = ScriptOf(s->ai);
    BSObjectTriggerEvent(script, kVoiceEvent, ADDR_TO_PTR(void, v.state), script, false);
    Trace("%p (squad %d) barks: %s, for %s", s->ai, s->squadId, v.what, why);
    return true;
}

void IssueOrder(State* s, int cover, int job, float dist, float now) {
    CCoverPoint* c = NavCover(cover);
    s->orderCover = cover + 1;
    s->job = job;
    s->orderSince = now;
    s->orderTimeout = 8.0f + dist / 2.5f;
    int peek = c->GetAvailablePeekPosition();
    s->orderAt = CoverStandSpot(c, peek != 0 ? peek : COVERPOINT_OVER);
    Trace("%p %s: to cover %d, %.1f away", s->ai, kJobNames[job], cover, dist);
    Bark(s, kMoving, kJobNames[job], now);
    if (s->ai->m_pCoverPoint != NULL) {
        BSObjectTriggerEvent(ScriptOf(s->ai), 0x3E, NULL, NULL, false);  // cover lost: pick again
    }
}

// An ordered move arrives, or gives up.
void Progress(State* s, float now) {
    if (s->orderCover == 0) {
        return;
    }
    CCoverPoint* c = NavCover(s->orderCover - 1);
    if (AtCover(s) && s->ai->m_pCoverPoint == c) {
        Trace("%p arrives at cover %d (%s, %.1f s)", s->ai, s->orderCover - 1, kJobNames[s->job], now - s->orderSince);
        ClearOrder(s);
        s->job = NATIVE_EDITOR_JOB_OVERWATCH;
        return;
    }
    if (now - s->orderSince > s->orderTimeout) {
        Trace("%p gives up on cover %d (%s)", s->ai, s->orderCover - 1, kJobNames[s->job]);
        s->badCover = s->orderCover;
        s->badUntil = now + kBadCoverTime;
        ClearOrder(s);
        s->job = NATIVE_EDITOR_JOB_HOLD;
    }
}

bool SeesOrSuppresses(const State* s, CAIObject* player) {
    return s->ai->m_pTarget == player && (s->ai->m_targetVisible || Suppressing(s));
}

Pick MakePick(const Member& m, const Squad& squad, int job) {
    Pick p;
    p.s = m.s;
    p.job = job;
    p.at = m.at;
    p.node = NavNearest(m.at);
    p.known = squad.knownAt;
    p.knownNode = NavNearest(squad.knownAt);
    p.center = squad.center;
    p.reach = job == NATIVE_EDITOR_JOB_FLANK       ? kFlankReach
              : job == NATIVE_EDITOR_JOB_FALL_BACK ? kFallBackReach
                                                   : kBoundReach;
    p.side = 0.0f;
    return p;
}

void Jobs(int q, Squad& squad, CAIObject* player) {
    float now = Now();
    bool engaged = squad.state == SQUAD_ENGAGE;
    int flankers = engaged && squad.count >= g_profile.flankMin ? g_profile.squadFlankers : 0;
    if (flankers > squad.count - 1) {
        flankers = squad.count - 1;
    }
    int flanking = 0;
    for (int i = 0; i < s_numMembers; i++) {
        State* s = s_members[i].s;
        if (s->squadId != q + 1) {
            continue;
        }
        Settle(s, now);
        Progress(s, now);
        // Bounds and flanks belong to engage; a fall back may finish there.
        bool fits = s->job == NATIVE_EDITOR_JOB_FALL_BACK
                        ? squad.state == SQUAD_FALL_BACK || squad.state == SQUAD_ENGAGE
                        : engaged;
        if (s->orderCover != 0 && (!fits || s->ai->m_pTarget != player)) {
            Trace("%p's move is called off (squad %s)", s->ai, kStateNames[squad.state]);
            ClearOrder(s);
        }
        if (s->orderCover != 0) {
            flanking += s->job == NATIVE_EDITOR_JOB_FLANK;
            continue;
        }
        if (s->job == NATIVE_EDITOR_JOB_SEARCH && squad.state == SQUAD_SEARCH) {
            // searching on
        } else if (s->chargeUntil > now) {
            s->job = NATIVE_EDITOR_JOB_ASSAULT;
        } else {
            s->job = AtCover(s) && SeesOrSuppresses(s, player) ? NATIVE_EDITOR_JOB_OVERWATCH : NATIVE_EDITOR_JOB_HOLD;
            s->huntUntil = 0.0f;
        }
    }
    // New flankers: the Roamers furthest off the line from the player to
    // the squad, each sent to its best flank cover on its own side.
    Vec3 at = ToVec(player->m_position);
    Vec3 axis = squad.center - at;
    axis.z = 0.0f;
    axis = Normalized(axis);
    while (squad.known && flanking < flankers) {
        int best = -1;
        float bestSide = -1.0f;
        for (int i = 0; i < s_numMembers; i++) {
            State* s = s_members[i].s;
            if (s->squadId != q + 1 || s->orderCover != 0 || !s->roamer || s->ai->m_pTarget != player ||
                now - s->roleSince < kFlankRest) {
                continue;
            }
            Vec3 d = s_members[i].at - at;
            float side = fabsf(axis.x * d.y - axis.y * d.x);
            if (side > bestSide) {
                bestSide = side;
                best = i;
            }
        }
        if (best < 0) {
            break;
        }
        Member& m = s_members[best];
        m.s->roleSince = now;
        Pick p = MakePick(m, squad, NATIVE_EDITOR_JOB_FLANK);
        Vec3 d = m.at - at;
        float cross = axis.x * d.y - axis.y * d.x;
        p.side = cross >= 0.0f ? 1.0f : -1.0f;
        float score;
        int cover = ChooseCover(p, &score);
        float dist, cost;
        if (cover < 0 || !RouteTo(NavCoverNode(cover), &dist, &cost)) {
            Trace("%p finds no flank for squad %d", m.s->ai, q + 1);
            continue;
        }
        IssueOrder(m.s, cover, NATIVE_EDITOR_JOB_FLANK, dist, now);
        flanking++;
    }
    for (int i = 0; i < s_numMembers; i++) {
        State* s = s_members[i].s;
        if (s->squadId == q + 1) {
            s->role = s->job == NATIVE_EDITOR_JOB_FLANK ? ROLE_FLANK
                      : s->ai->m_pTarget == player  ? ROLE_SUPPRESS
                                                    : ROLE_NONE;
        }
    }
}

// Why the last Bound didn't send anyone (for the trace).
const char* s_boundWhy = "";

// Fire and maneuver: one member at a time moves to better cover while a
// squadmate watches the player.
void Bound(int q, Squad& squad, CAIObject* player) {
    s_boundWhy = "not engaged";
    if (squad.state != SQUAD_ENGAGE || !squad.known) {
        return;
    }
    float now = Now();
    int watching = 0, bounding = 0, flankMoving = 0;
    for (int i = 0; i < s_numMembers; i++) {
        State* s = s_members[i].s;
        if (s->squadId != q + 1) {
            continue;
        }
        watching += SeesOrSuppresses(s, player);  // anyone firing at him covers the move
        bounding += s->orderCover != 0 && s->job == NATIVE_EDITOR_JOB_BOUND;
        flankMoving += s->orderCover != 0 && s->job == NATIVE_EDITOR_JOB_FLANK;
    }
    s_boundWhy = bounding >= g_profile.maxBounders ? "enough moving"
                 : flankMoving > 0                  ? "a flanker is moving"
                 : g_profile.boundNeedsCover && watching == 0 ? "nobody watching"
                                                              : "";
    if (*s_boundWhy != 0) {
        return;
    }
    int settled = 0, searched = 0;
    int best = -1, bestCover = -1;
    float bestGain = kBoundMargin, bestDist = 0.0f;
    for (int i = 0; i < s_numMembers; i++) {
        State* s = s_members[i].s;
        if (s->squadId != q + 1 || s->orderCover != 0 || !s->roamer || s->ai->m_pTarget != player || !AtCover(s) ||
            now - s->heldSince < g_profile.boundHold) {
            continue;
        }
        settled++;
        // Keep one pair of eyes on him.
        if (watching == 1 && SeesOrSuppresses(s, player)) {
            continue;
        }
        searched++;
        Pick p = MakePick(s_members[i], squad, NATIVE_EDITOR_JOB_BOUND);
        int here = NavCoverIndex(s->ai->m_pCoverPoint);
        float now_ = here >= 0 ? ScoreCover(p, here, true) : 1e30f;
        float score;
        int cover = ChooseCover(p, &score);
        if (cover < 0) {
            continue;
        }
        float gain = (now_ >= 1e29f ? 10.0f : now_ - score);
        // Better while he reloads or looks elsewhere.
        if (PlayerPressed() || !(ThreatFlags(p.node) & THREAT_WATCHED)) {
            gain += 1.0f;
        }
        float dist, cost;
        if (gain > bestGain && RouteTo(NavCoverNode(cover), &dist, &cost)) {
            bestGain = gain;
            best = i;
            bestCover = cover;
            bestDist = dist;
        }
    }
    if (best >= 0) {
        IssueOrder(s_members[best].s, bestCover, NATIVE_EDITOR_JOB_BOUND, bestDist, now);
        s_boundWhy = "sent one";
    } else {
        s_boundWhy = settled == 0 ? "nobody settled at cover" : searched == 0 ? "the only watcher" : "no better cover";
    }
}

void Suppress(int q, Squad& squad, CAIObject* player) {
    float now = Now();
    bool hidden = squad.known && squad.seeing == 0 && now - squad.knownTime < kSuppressWindow &&
                  (squad.state == SQUAD_ENGAGE || squad.state == SQUAD_FALL_BACK);
    int knownNode = hidden ? NavNearest(squad.knownAt) : -1;
    int suppressing = 0;
    for (int i = 0; i < s_numMembers; i++) {
        State* s = s_members[i].s;
        if (s->squadId != q + 1) {
            continue;
        }
        if (!hidden) {
            s->suppressUntil = 0.0f;
        } else if (Suppressing(s)) {
            suppressing++;
        }
    }
    if (!hidden) {
        return;
    }
    for (int i = 0; i < s_numMembers && suppressing < g_profile.suppressors; i++) {
        State* s = s_members[i].s;
        if (s->squadId != q + 1 || Suppressing(s) || s->orderCover != 0 || s->ai->m_pTarget != player) {
            continue;
        }
        int node = NavNearest(s_members[i].at);
        if (knownNode >= 0 && node >= 0 && !(SightBits(node, knownNode) & SIGHT_STAND)) {
            continue;
        }
        s->suppressUntil = squad.knownTime + kSuppressWindow;
        s->suppressAt = squad.knownAt;
        s->jitterUntil = 0.0f;
        s->job = NATIVE_EDITOR_JOB_OVERWATCH;
        suppressing++;
        Trace("%p suppresses where squad %d last saw the player (%.1f s ago)", s->ai, q + 1, now - squad.knownTime);
    }
}

int LogicState(CAIObject* ai) {
    BSObject* script = ScriptOf(ai);
    return script != NULL ? (int)script->m_threads[0].m_state : -1;
}

u32* RoamerWords(const State* s) {
    BSObject* script = s->roamer ? ScriptOf(s->ai) : NULL;
    return script != NULL && script->m_gameObject != NULL ? (u32*)script->m_gameObject->GetScriptData() : NULL;
}

// Whether the thread's state (or a parent) has a handler for the event.
bool Handles(const State* s, int thread, int event) {
    BSObject* script = ScriptOf(s->ai);
    if (script == NULL || script->m_class == NULL || thread >= script->m_class->m_numThreads) {
        return false;
    }
    BSCode_EventHandlerEntry_struct* entry = NULL;
    return BSEventFindDeclaredState((u16)event, &script->m_threads[thread], &entry) != 0xFFFF && entry != NULL;
}

// The charge handler's conditions (Attack on 0x7A): "may charge" (word 8)
// and "gave up charging" (its logic thread's global 25), for the trace.
void ChargeGates(const State* s, int* mayCharge, int* gaveUp) {
    *mayCharge = -1;
    *gaveUp = -1;
    BSObject* script = ScriptOf(s->ai);
    if (u32* words = RoamerWords(s)) {
        *mayCharge = (int)words[kMayCharge];
    }
    if (script != NULL && script->m_threads[0].m_globals != NULL) {
        *gaveUp = (int)script->m_threads[0].m_globals[kGaveUpCharging];
    }
}

int AnimState(CAIObject* ai) {
    BSObject* script = ScriptOf(ai);
    return script != NULL && script->m_class != NULL && script->m_class->m_numThreads > 1
               ? (int)script->m_threads[1].m_state
               : -1;
}

// Its "may charge" and attack distance words are the squad's while it rushes
// the player or hunts a search spot, and put back after.
void SyncChargeWords(State* s, float now) {
    bool want = s->chargeUntil > now || s->huntUntil > now;
    u32* words = RoamerWords(s);
    if (want && words != NULL) {
        if (!s->chargeWords) {
            s->mayChargeWas = words[kMayCharge];
            s->attackDistWas = ((f32*)words)[kAttackDistance];
            s->chargeWords = true;
        }
        words[kMayCharge] = 1;
        if (s->attackDistWas > kChargeClose) {
            ((f32*)words)[kAttackDistance] = kChargeClose;
        }
    } else if (!want && s->chargeWords) {
        if (words != NULL) {
            words[kMayCharge] = s->mayChargeWas;
            ((f32*)words)[kAttackDistance] = s->attackDistWas;
        }
        s->chargeWords = false;
    }
}

bool GaveUpCharging(const State* s) {
    int may, gaveUp;
    ChargeGates(s, &may, &gaveUp);
    return gaveUp > 0;
}

// Out of cover and running at its move point (the player, or where he was
// last seen): the charge event where its state takes it (Attack), else cover
// lost where that's taken (the cover states; then Attack's roll charges).
// False if its state takes neither.
bool CanNudge(const State* s) { return Handles(s, 0, kChargeEvent) || Handles(s, 0, kCoverLostEvent); }

void Nudge(State* s, float now) {
    s->chargeNudge = now + 1.0f;
    int event = Handles(s, 0, kChargeEvent) ? kChargeEvent : Handles(s, 0, kCoverLostEvent) ? kCoverLostEvent : 0;
    if (event != 0) {
        BSObjectTriggerEvent(ScriptOf(s->ai), event, NULL, NULL, false);
    }
}

void EndCharge(State* s, float now) {
    if (s->chargeUntil > 0.0f) {
        s->chargeUntil = 0.0f;
        if (s->job == NATIVE_EDITOR_JOB_ASSAULT) {
            s->job = NATIVE_EDITOR_JOB_HOLD;
        }
    }
    SyncChargeWords(s, now);
}

void StartCharge(State* s, float now) {
    s->chargeUntil = now + kAssaultHold;
    s->suppressUntil = 0.0f;
    ClearOrder(s);
    s->job = NATIVE_EDITOR_JOB_ASSAULT;
    SyncChargeWords(s, now);
    Trace("%p rushes the player (logic state %d, %s)", s->ai, LogicState(s->ai),
          s->ai->m_pCoverPoint != NULL ? "leaves its cover" : "charge");
    Nudge(s, now);
}

// The closest Roamers rush him while the rest keep firing.
void Assault(int q, Squad& squad, CAIObject* player, float now) {
    if (squad.state != SQUAD_ASSAULT) {
        for (int i = 0; i < s_numMembers; i++) {
            State* s = s_members[i].s;
            if (s->squadId == q + 1 && s->chargeUntil > 0.0f) {
                EndCharge(s, now);
            }
        }
        return;
    }
    if (!squad.chargersPicked) {
        squad.chargersPicked = true;
        int want = g_profile.chargers < squad.count - 1 ? g_profile.chargers : squad.count - 1;
        Vec3 at = ToVec(player->m_position);
        for (int n = 0; n < want; n++) {
            int best = -1;
            float bestD = 1e30f;
            for (int i = 0; i < s_numMembers; i++) {
                State* s = s_members[i].s;
                if (s->squadId != q + 1 || !s->roamer || s->ai->m_pTarget != player || s->chargeUntil > now ||
                    GaveUpCharging(s) || !CanNudge(s)) {
                    continue;
                }
                float d = DistanceXY(s_members[i].at, at);
                if (d < bestD) {
                    bestD = d;
                    best = i;
                }
            }
            if (best < 0) {
                break;
            }
            StartCharge(s_members[best].s, now);
        }
    }
    for (int i = 0; i < s_numMembers; i++) {
        State* s = s_members[i].s;
        if (s->squadId != q + 1 || s->chargeUntil <= 0.0f) {
            continue;
        }
        if (now >= s->chargeUntil || s->ai->m_pTarget != player) {
            EndCharge(s, now);
            continue;
        }
        int logic = LogicState(s->ai);
        if (logic == kChargeState || now < s->chargeNudge) {
            continue;
        }
        if (GaveUpCharging(s)) {
            // Its charge found no way to him (the script waits a while
            // before trying again).
            Trace("%p can't reach the player to rush him", s->ai);
            EndCharge(s, now);
            continue;
        }
        Trace("%p is told again to rush (logic state %d)", s->ai, logic);
        Nudge(s, now);
    }
}

u32* AnimGlobals(const State* s) {
    BSObject* script = s->roamer ? ScriptOf(s->ai) : NULL;
    return script != NULL && script->m_class != NULL && script->m_class->m_numThreads > 1
               ? script->m_threads[1].m_globals
               : NULL;
}

// A grenade where he hides.
void Flush(int q, Squad& squad, CAIObject* player, float now) {
    // Flushers who threw, or didn't in time.
    for (int i = 0; i < s_numMembers; i++) {
        State* s = s_members[i].s;
        if (s->squadId != q + 1 || s->flushUntil <= 0.0f) {
            continue;
        }
        u32* globals = AnimGlobals(s);
        if (globals == NULL) {
            s->flushUntil = 0.0f;
        } else if (globals[kThrowTold] == 0) {
            Trace("%p throws its flush grenade", s->ai);
            s->flushUntil = 0.0f;
        } else if (now >= s->flushUntil) {
            Trace("%p didn't throw its flush grenade (anim state %d)", s->ai, AnimState(s->ai));
            globals[kThrowTold] = 0;
            s->flushUntil = 0.0f;
        }
    }
    float hidden = now - squad.knownTime;
    if (g_profile.flushAfter <= 0.0f || squad.state != SQUAD_ENGAGE || !squad.known || squad.seeing > 0 ||
        hidden < g_profile.flushAfter || now < squad.nextFlush) {
        return;
    }
    // The nearest whose state checks for a throw on 0xAA at once, or failing
    // that the nearest.
    int best = -1;
    float bestD = 1e30f;
    bool bestNow = false;
    for (int i = 0; i < s_numMembers; i++) {
        State* s = s_members[i].s;
        if (s->squadId != q + 1 || !s->roamer || s->ai->m_pTarget != player || s->orderCover != 0 ||
            SquadCharging(s)) {
            continue;
        }
        // Ready to throw, with a grenade.
        u32* globals = AnimGlobals(s);
        u32* words = RoamerWords(s);
        if (globals == NULL || words == NULL || globals[kThrowReady] == 0 || (s32)words[kGrenadeSlot] < 0) {
            continue;
        }
        float d = DistanceXY(s_members[i].at, squad.knownAt);
        bool checksNow = Handles(s, 1, kThrowEvent);
        if (d >= 10.0f && d <= 30.0f && ((checksNow && !bestNow) || (checksNow == bestNow && d < bestD))) {
            bestD = d;
            best = i;
            bestNow = checksNow;
        }
    }
    if (best < 0) {
        return;
    }
    State* s = s_members[best].s;
    squad.nextFlush = now + kFlushRest;
    squad.flushedAt = now;
    Trace("squad %d flushes the player: %p is told to throw at his last spot, %.1f away, hidden %.1f s (anim state "
          "%d)",
          q + 1, s->ai, bestD, hidden, AnimState(s->ai));
    if (!bestNow) {
        Trace("%p will throw at its next attack loop", s->ai);
    }
    AnimGlobals(s)[kThrowTold] = 1;  // its next throw check throws, without the roll
    Bark(s, kGrenade, "a flush", now);
    s->flushUntil = now + kFlushWait;
    BSObjectTriggerEvent(ScriptOf(s->ai), kThrowEvent, NULL, NULL, false);  // checks now in its attack states
}

// Half the Roamers at a time, the furthest forward first, go back to cover.
void FallBack(int q, Squad& squad, CAIObject* player, float now) {
    if (squad.state != SQUAD_FALL_BACK || !squad.known) {
        return;
    }
    int moving = 0;
    for (int i = 0; i < s_numMembers; i++) {
        State* s = s_members[i].s;
        moving += s->squadId == q + 1 && s->orderCover != 0 && s->job == NATIVE_EDITOR_JOB_FALL_BACK;
    }
    int allowed = (squad.count + 1) / 2;
    while (moving < (allowed > 0 ? allowed : 1)) {
        int best = -1;
        float bestD = 1e30f;
        for (int i = 0; i < s_numMembers; i++) {
            State* s = s_members[i].s;
            if (s->squadId != q + 1 || !s->roamer || s->ai->m_pTarget != player || s->orderCover != 0 ||
                s->fellBackAt == squad.stateSince) {
                continue;
            }
            float d = DistanceXY(s_members[i].at, squad.knownAt);
            if (d < bestD) {
                bestD = d;
                best = i;
            }
        }
        if (best < 0) {
            return;
        }
        Member& m = s_members[best];
        m.s->fellBackAt = squad.stateSince;
        Pick p = MakePick(m, squad, NATIVE_EDITOR_JOB_FALL_BACK);
        float score, dist, cost;
        int cover = ChooseCover(p, &score);
        if (cover < 0 || !RouteTo(NavCoverNode(cover), &dist, &cost)) {
            Trace("%p finds nowhere to fall back to (squad %d)", m.s->ai, q + 1);
            continue;
        }
        IssueOrder(m.s, cover, NATIVE_EDITOR_JOB_FALL_BACK, dist, now);
        moving++;
    }
}

void AddVisited(Squad& squad, const Vec3& at) {
    if (squad.numVisited < kMaxVisited) {
        squad.visited[squad.numVisited++] = at;
    } else {
        memmove(squad.visited, squad.visited + 1, sizeof(Vec3) * (kMaxVisited - 1));
        squad.visited[kMaxVisited - 1] = at;
    }
}

// A fan-out over the spots he could have reached unseen.
void Search(int q, Squad& squad, CAIObject* player, float now) {
    if (squad.state != SQUAD_SEARCH || !squad.known) {
        return;
    }
    int knownNode = NavNearest(squad.knownAt);
    if (knownNode < 0) {
        return;
    }
    // Who keeps watching his last spot: a member who can't move, or a
    // Roamer who sees it.
    State* holder = NULL;
    for (int i = 0; i < s_numMembers && holder == NULL; i++) {
        State* s = s_members[i].s;
        if (s->squadId == q + 1 && !s->roamer) {
            holder = s;
        }
    }
    for (int i = 0; i < s_numMembers && holder == NULL; i++) {
        State* s = s_members[i].s;
        int node = NavNearest(s_members[i].at);
        if (s->squadId == q + 1 && node >= 0 && (SightBits(node, knownNode) & SIGHT_STAND)) {
            holder = s;
        }
    }
    int watchers[192];
    int numWatchers = 0;
    State* need[192];
    Vec3 needAt[192];
    int numNeed = 0;
    Vec3 taken[kMaxVisited + 192];
    int numTaken = 0;
    for (int i = 0; i < squad.numVisited; i++) {
        taken[numTaken++] = squad.visited[i];
    }
    int searching = 0;
    for (int i = 0; i < s_numMembers; i++) {
        State* s = s_members[i].s;
        if (s->squadId != q + 1) {
            continue;
        }
        watchers[numWatchers++] = NavNearest(s_members[i].at);
        if (s == holder || !s->roamer || s->orderCover != 0) {
            continue;
        }
        if (s->job == NATIVE_EDITOR_JOB_SEARCH) {
            bool reached = DistanceXY(s_members[i].at, s->searchAt) < kSearched;
            bool stuck = s->huntUntil > now && LogicState(s->ai) != kChargeState && GaveUpCharging(s);
            if (!reached && !stuck && now - s->searchSince < s->searchStay) {
                taken[numTaken++] = s->searchAt;
                searching++;
                continue;
            }
            Trace("%p %s search spot (%.1f, %.1f) after %.1f s (logic state %d)", s->ai,
                  reached ? "has searched its" : stuck ? "can't reach its" : "gives up on its", s->searchAt.x,
                  s->searchAt.y, now - s->searchSince, LogicState(s->ai));
            AddVisited(squad, s->searchAt);
            taken[numTaken++] = s->searchAt;
            s->job = NATIVE_EDITOR_JOB_HOLD;
            s->huntUntil = 0.0f;
        }
        need[numNeed] = s;
        needAt[numNeed] = s_members[i].at;
        numNeed++;
    }
    int room = g_profile.searchSpots - searching;
    if (numNeed > 0 && room > 0 && now >= squad.nextSearchPlan) {
        squad.nextSearchPlan = now + 2.0f;
        float reach = 6.0f + 1.5f * (now - squad.knownTime);
        reach = reach < 10.0f ? 10.0f : reach > 40.0f ? 40.0f : reach;
        Vec3 spots[kMaxSpots];
        int want = room < numNeed ? room : numNeed;
        want = want < kMaxSpots ? want : kMaxSpots;
        int found = SearchSpots(knownNode, reach, watchers, numWatchers, taken, numTaken, spots, want);
        // Each spot to the nearest searcher still free.
        for (int k = 0; k < found; k++) {
            int best = -1;
            float bestD = 1e30f;
            for (int n = 0; n < numNeed; n++) {
                if (need[n] == NULL) {
                    continue;
                }
                float d = DistanceXY(needAt[n], spots[k]);
                if (d < bestD) {
                    bestD = d;
                    best = n;
                }
            }
            if (best < 0) {
                break;
            }
            State* s = need[best];
            need[best] = NULL;
            s->job = NATIVE_EDITOR_JOB_SEARCH;
            s->searchAt = spots[k];
            s->searchSince = now;
            s->searchStay = kSearchStay + 0.5f * bestD;
            s->searchNudge = 0.0f;
            s->chargeNudge = 0.0f;
            // A new place to run to: the script's "no way there" from an
            // earlier charge doesn't apply.
            BSObject* script = ScriptOf(s->ai);
            if (script != NULL && script->m_threads[0].m_globals != NULL) {
                script->m_threads[0].m_globals[kGaveUpCharging] = 0;
            }
            Trace("%p searches (%.1f, %.1f), %.1f away (squad %d, %.0f s since the sighting)", s->ai, spots[k].x,
                  spots[k].y, bestD, q + 1, now - squad.knownTime);
        }
    }
    // Send them there.
    for (int i = 0; i < s_numMembers; i++) {
        State* s = s_members[i].s;
        if (s->squadId != q + 1 || s->job != NATIVE_EDITOR_JOB_SEARCH) {
            continue;
        }
        if (s->ai->m_pTarget == player) {
            s->ai->m_lastSeenPosition = ToPos(s->searchAt);
        }
        if (Handles(s, 0, kHeardEvent)) {
            // Alert, or another unengaged state: a noise there.
            if (now >= s->searchNudge) {
                s->searchNudge = now + 6.0f;
                TellNoiseAt(s->ai, s->searchAt, 1);
            }
        } else if (s->ai->m_pTarget == player) {
            // Still attacking: hunted as the scripts hunt a hidden player, a
            // charge at where he was last seen.
            s->huntUntil = now + g_profile.squadThink + 1.0f;
            SyncChargeWords(s, now);
            if (LogicState(s->ai) != kChargeState && now >= s->chargeNudge && !GaveUpCharging(s)) {
                Nudge(s, now);
            }
        }
    }
}

// A shout for first contact (or finding him again) and for an assault: the
// speaker nearest the player who can speak, among members who see him (in
// an assault, the rushers first).
void SquadBarks(int q, Squad& squad, CAIObject* player, float now) {
    if (squad.barkFor == 0) {
        return;
    }
    if (now - squad.barkForSince > kBarkFor) {
        squad.barkFor = 0;
        return;
    }
    if (now < squad.nextBark) {
        return;
    }
    bool assault = squad.barkFor == SQUAD_ASSAULT + 1;
    Vec3 at = ToVec(player->m_position);
    for (int pass = 0; pass < 2; pass++) {
        State* best = NULL;
        float bestD = 1e30f;
        for (int i = 0; i < s_numMembers; i++) {
            State* s = s_members[i].s;
            if (s->squadId != q + 1 || s->ai->m_pTarget != player) {
                continue;
            }
            bool fits = pass == 0 ? (assault ? s->chargeUntil > now : s->ai->m_targetVisible && !Suppressing(s)) : true;
            float d = DistanceXY(s_members[i].at, at);
            if (fits && d < bestD && CanSpeak(s, kShout)) {
                bestD = d;
                best = s;
            }
        }
        if (best != NULL && Bark(best, kShout, assault ? "an assault" : "contact", now)) {
            squad.barkFor = 0;
            return;
        }
    }
}

// Every frame: who sees the player, and what the squad knows.
void Watch(float now, CAIObject* player) {
    for (int q = 0; q < kMaxSquads; q++) {
        s_squads[q].seeing = 0;
    }
    for (int i = 0; i < NumStates(); i++) {
        State* s = StateAt(i);
        if (s->squadId <= 0 || !Alive(s->ai)) {
            continue;
        }
        Squad& squad = s_squads[s->squadId - 1];
        if (s->ai->m_pTarget == player && s->ai->m_targetVisible && !Suppressing(s)) {
            squad.seeing++;
            squad.known = true;
            squad.knownAt = ToVec(player->m_position);
            squad.knownTime = now;
        }
    }
}

// The squad's knowledge goes round: members fighting him get the latest
// sighting; members not yet fighting are called out.
void Share(float now, CAIObject* player) {
    for (int i = 0; i < s_numMembers; i++) {
        State* s = s_members[i].s;
        if (s->squadId <= 0) {
            continue;
        }
        Squad& squad = s_squads[s->squadId - 1];
        if (!squad.known || squad.seeing == 0) {
            continue;
        }
        if (s->ai->m_pTarget == player) {
            if (!s->ai->m_targetVisible || Suppressing(s)) {
                s->ai->m_lastSeenPosition = ToPos(squad.knownAt);
            }
        } else if (s->ai->m_pTarget == NULL && s->calloutAt <= 0.0f && now >= s->quietUntil) {
            s->calloutAt = now + g_profile.calloutDelay * RandomRange(0.75f, 1.25f);
            BSObject* script = ScriptOf(s->ai);
            Trace("squad %d calls out the player to %p (logic state %d)", s->squadId, s->ai,
                  script != NULL ? (int)script->m_threads[0].m_state : -1);
        }
    }
}

}  // namespace

void ResetSquads() {
    memset(s_teams, 0, sizeof(s_teams));
    memset(s_squads, 0, sizeof(s_squads));
    for (int t = 0; t < kMaxTeams; t++) {
        s_teams[t].pocket = -2;
    }
    s_nextThink = 0.0f;
    s_numMembers = 0;
    s_wasPressed = false;
    s_pressedAt = -100.0f;
}

void SquadMemberDied(State* s) {
    if (s->squadId > 0) {
        s_squads[s->squadId - 1].dead++;
        Trace("squad %d loses %p", s->squadId, s->ai);
    }
    s->team = 0;
    s->squadId = 0;
    s->job = NATIVE_EDITOR_JOB_NONE;
    s->orderCover = 0;
    s->suppressUntil = 0.0f;
    s->chargeUntil = 0.0f;
    s->huntUntil = 0.0f;
    s->chargeWords = false;
}

void SquadUpdate() {
    CAIObject* player = PlayerAI();
    if (player == NULL) {
        return;
    }
    float now = Now();
    // Members who died since: counted as losses, then let go.
    for (int i = 0; i < NumStates(); i++) {
        State* s = StateAt(i);
        if (s->squadId > 0 && !Alive(s->ai)) {
            SquadMemberDied(s);
        }
    }
    Watch(now, player);
    bool pressed = PlayerPressed();
    if (pressed && !s_wasPressed) {
        s_pressedAt = now;
        Trace("the player starts reloading or is badly hurt");
    }
    s_wasPressed = pressed;
    if (now < s_nextThink) {
        return;
    }
    s_nextThink = now + g_profile.squadThink;
    s_numMembers = 0;
    for (int i = 0; i < NumStates() && s_numMembers < 192; i++) {
        State* s = StateAt(i);
        if (!s->soldier || !s->hostile || !Alive(s->ai)) {
            continue;
        }
        Member& m = s_members[s_numMembers++];
        m.s = s;
        m.at = ToVec(s->ai->m_position);
        m.pocket = PocketAt(m.at);
    }
    Tally();
    FormTeams();
    FormSquads();
    bool fighting[kMaxSquads];
    memset(fighting, 0, sizeof(fighting));
    for (int i = 0; i < s_numMembers; i++) {
        State* s = s_members[i].s;
        if (s->squadId > 0 && s->ai->m_pTarget == player) {
            fighting[s->squadId - 1] = true;
        }
    }
    for (int q = 0; q < kMaxSquads; q++) {
        Squad& squad = s_squads[q];
        if (squad.teams == 0) {
            continue;
        }
        Decide(q, squad, now, player, fighting[q]);
        Jobs(q, squad, player);
        Assault(q, squad, player, now);
        FallBack(q, squad, player, now);
        Suppress(q, squad, player);
        Flush(q, squad, player, now);
        Bound(q, squad, player);
        Search(q, squad, player, now);
        SquadBarks(q, squad, player, now);
        if (g_trace && squad.state >= SQUAD_ENGAGE) {
            int atCover = 0, fightingHim = 0, seeing = 0, roamers = 0, ordered = 0, charging = 0, searching = 0;
            for (int i = 0; i < s_numMembers; i++) {
                State* s = s_members[i].s;
                if (s->squadId != q + 1) {
                    continue;
                }
                atCover += AtCover(s);
                fightingHim += s->ai->m_pTarget == player;
                seeing += s->ai->m_pTarget == player && s->ai->m_targetVisible;
                roamers += s->roamer;
                ordered += s->orderCover != 0;
                charging += s->chargeUntil > now;
                searching += s->job == NATIVE_EDITOR_JOB_SEARCH;
            }
            Trace("squad %d (%s): %d members, %d roamers, %d fighting him, %d see him, %d at cover, %d ordered, "
                  "%d rushing, %d searching; bound: %s",
                  q + 1, kStateNames[squad.state], squad.count, roamers, fightingHim, seeing, atCover, ordered,
                  charging, searching, s_boundWhy);
        }
    }
    // Words of soldiers whose rush or hunt is over go back.
    for (int i = 0; i < s_numMembers; i++) {
        SyncChargeWords(s_members[i].s, now);
    }
    Share(now, player);
}

void SquadOff() {
    // The setting went off: let every soldier go (the director's roles take over).
    for (int i = 0; i < NumStates(); i++) {
        State* s = StateAt(i);
        s->huntUntil = 0.0f;
        if (Alive(s->ai)) {
            EndCharge(s, Now());
        }
        s->team = 0;
        s->squadId = 0;
        s->job = NATIVE_EDITOR_JOB_NONE;
        s->orderCover = 0;
        s->suppressUntil = 0.0f;
    }
    ResetSquads();
}

bool Suppressing(const State* s) {
    return s != NULL && s->suppressUntil > Now() && s->squadId > 0 && SquadOn() && s->ai->m_pTarget != NULL &&
           s->ai->m_pTarget == PlayerAI();
}

int SquadChargeVerdict(const State* s) {
    if (!SquadOn() || s->squadId <= 0) {
        return 0;
    }
    if (SquadCharging(s)) {
        return 1;
    }
    return s->orderCover != 0 || s_squads[s->squadId - 1].state == SQUAD_FALL_BACK ? -1 : 0;
}

bool SquadCharging(const State* s) {
    float now = Now();
    return s != NULL && SquadOn() && s->squadId > 0 && (s->chargeUntil > now || s->huntUntil > now);
}

CCoverPoint* OrderedCover(State* s, const CAIFilterRealPosition* threat) {
    if (!SquadOn() || s->orderCover == 0) {
        return NULL;
    }
    CCoverPoint* c = NavCover(s->orderCover - 1);
    if (c == NULL || ((c->m_occupied & 7) != 0 && s->ai->m_pCoverPoint != c)) {
        Trace("%p's ordered cover %d is taken", s->ai, s->orderCover - 1);
        ClearOrder(s);
        return NULL;
    }
    if (threat != NULL && s->job != NATIVE_EDITOR_JOB_FALL_BACK && !c->ProvidesCover(ToPos(s->orderAt), threat, s->ai)) {
        Trace("%p's ordered cover %d no longer covers", s->ai, s->orderCover - 1);
        ClearOrder(s);
        return NULL;
    }
    Trace("%p takes its ordered cover %d", s->ai, s->orderCover - 1);
    return c;
}

bool CoverClaimed(int cover, const State* except) {
    float now = Now();
    if (except != NULL && except->badCover == cover + 1 && now < except->badUntil) {
        return true;
    }
    for (int i = 0; i < NumStates(); i++) {
        const State* s = StateAt(i);
        if (s != except && s->orderCover == cover + 1 && Alive(s->ai)) {
            return true;
        }
    }
    return false;
}

float Spacing(const State* self, const Vec3& spot) {
    float penalty = 0.0f;
    for (int i = 0; i < NumStates(); i++) {
        const State* s = StateAt(i);
        if (s == self || !s->soldier || !s->hostile || !Alive(s->ai)) {
            continue;
        }
        Vec3 there = s->orderCover != 0 ? s->orderAt : ToVec(s->ai->m_position);
        float d = DistanceXY(there, spot);
        if (d < 4.0f) {
            penalty += 4.0f * (1.0f - d / 4.0f);
        }
    }
    return penalty;
}

bool SquadCenterOf(const State* s, Vec3* out) {
    if (s != NULL && s->squadId > 0 && s_squads[s->squadId - 1].count > 0) {
        *out = s_squads[s->squadId - 1].center;
        return true;
    }
    return SquadCenter(out);
}

void FillSquadSoldiers(NativeEditorSquadView* v) {
    CAIObject* player = PlayerAI();
    bool on = SquadOn();
    for (int i = 0; i < NumStates() && v->numSoldiers < NATIVE_EDITOR_MAX_SQUAD_SOLDIERS; i++) {
        State* s = StateAt(i);
        if (!s->soldier || !s->hostile || !Alive(s->ai)) {
            continue;
        }
        NativeEditorSquadSoldier* out = &v->soldiers[v->numSoldiers++];
        out->position[0] = s->ai->m_position.field_0x0;
        out->position[1] = s->ai->m_position.field_0x4;
        out->position[2] = s->ai->m_position.field_0x8;
        out->squad = on ? s->squadId - 1 : -1;
        out->team = on ? s->team - 1 : -1;
        if (on) {
            out->job = s->job;
        } else {
            out->job = s->role == ROLE_FLANK ? NATIVE_EDITOR_JOB_FLANK
                       : s->role == ROLE_SUPPRESS ? NATIVE_EDITOR_JOB_HOLD
                                                  : NATIVE_EDITOR_JOB_NONE;
        }
        bool searching = on && s->job == NATIVE_EDITOR_JOB_SEARCH;
        out->hasOrder = on && (s->orderCover != 0 || searching);
        Vec3 to = searching ? s->searchAt : s->orderAt;
        out->order[0] = to.x;
        out->order[1] = to.y;
        out->order[2] = to.z;
        out->suppressing = on && Suppressing(s);
        out->suppressAt[0] = s->suppressAt.x;
        out->suppressAt[1] = s->suppressAt.y;
        out->suppressAt[2] = s->suppressAt.z;
        out->seesPlayer = player != NULL && s->ai->m_pTarget == player && s->ai->m_targetVisible && !out->suppressing;
        out->token = s->token;
        out->roamer = s->roamer;
    }
    v->numSquads = 0;
    if (!on) {
        return;
    }
    float now = Now();
    for (int q = 0; q < kMaxSquads && v->numSquads < NATIVE_EDITOR_MAX_SQUADS; q++) {
        const Squad& squad = s_squads[q];
        if (squad.teams == 0) {
            continue;
        }
        NativeEditorSquadInfo* out = &v->squads[v->numSquads++];
        out->id = q;
        out->state = squad.state;
        out->teams = squad.teams;
        out->members = squad.count;
        out->peak = squad.peak;
        out->lost = squad.dead;
        out->seeing = squad.seeing;
        out->center[0] = squad.center.x;
        out->center[1] = squad.center.y;
        out->center[2] = squad.center.z;
        out->known = squad.known;
        out->knownAt[0] = squad.knownAt.x;
        out->knownAt[1] = squad.knownAt.y;
        out->knownAt[2] = squad.knownAt.z;
        out->knownAge = squad.known ? now - squad.knownTime : 0.0f;
    }
}

}  // namespace nai

using namespace nai;

bool NativeAISuppressing(CAIObject* ai) { return Suppressing(Find(ai)); }
