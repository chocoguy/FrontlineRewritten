// Rewritten's squad AI (GP9; docs/port/squad-ai-plan.md): where a squad
// member should go.
//
// - Routes: a Dijkstra search from the soldier's nearest node over the path
//   graph, up to `reach` of walking. Each node gets its walking distance and
//   its cost with exposure priced in (a step's length times 1 + weight times
//   the threat map's exposure), as the engine's own priced A* will walk it.
// - ChooseCover: every cover point the search reached is scored for the job,
//   using the sight cache from the squad's last sighting of the player:
//   - hidden from him when crouched there (else +8), and able to fire at him
//     standing (else +3, +6 for a flanker);
//   - the route's exposure, and its length a little;
//   - crowding by squadmates (their spots and ordered spots);
//   - a bound gains ground (the profile's `advance`), not closer than 12;
//   - a flank goes at least 60 degrees round the player from the squad's
//     middle, on the flanker's side, 10 to 30 from him;
//   - a fall back ends at least 5 further from him than the soldier is
//     now, the further (up to 20 more) the better; a cover that doesn't
//     face his last spot will do (+4) if he can't see a crouching soldier
//     there.
//   Covers taken or claimed by others, the wrong team's, or ones that don't
//   cover from his last spot (CCoverPoint::ProvidesCover) are left out.
// - SearchSpots: where a lost player could be. A search from his last spot
//   over the graph, up to the walk he could have made; the nodes none of the
//   squad can see from where they stand (standing height), more than 6 from
//   spots already searched; then spread out: each spot the one furthest
//   from his last spot and the ones already picked, until they're closer
//   than 6.

#include <math.h>
#include <string.h>

#include "ai/enhanced/AIInternal.h"
#include "ai/CoverPoint.h"
#include "ai/PathNode.h"
#include "frontline/editor.h"

namespace nai {
namespace {

const int kMaxNodes = 8192;

// Why covers were left out of the last ChooseCover (for the trace).
enum { kTaken, kPeek, kRange, kCovers, kRoute, kAngle, kReasons };
int s_rejected[kReasons];

float s_dist[kMaxNodes];
float s_cost[kMaxNodes];
u32 s_stamp[kMaxNodes];
u32 s_generation;
int s_heap[kMaxNodes * 4];

}  // namespace

void Routes(int start, float reach, float weight) {
    if (++s_generation == 0) {
        memset(s_stamp, 0, sizeof(s_stamp));
        s_generation = 1;
    }
    int n = NavNumNodes();
    if (start < 0 || start >= n) {
        return;
    }
    int size = 0;
    auto less = [](int a, int b) { return s_cost[a] < s_cost[b]; };
    auto push = [&](int v) {
        int i = size++;
        while (i > 0 && less(v, s_heap[(i - 1) / 2])) {
            s_heap[i] = s_heap[(i - 1) / 2];
            i = (i - 1) / 2;
        }
        s_heap[i] = v;
    };
    auto pop = [&]() {
        int top = s_heap[0];
        int last = s_heap[--size];
        int i = 0;
        for (;;) {
            int c = 2 * i + 1;
            if (c >= size) {
                break;
            }
            if (c + 1 < size && less(s_heap[c + 1], s_heap[c])) {
                c++;
            }
            if (!less(s_heap[c], last)) {
                break;
            }
            s_heap[i] = s_heap[c];
            i = c;
        }
        s_heap[i] = last;
        return top;
    };
    s_stamp[start] = s_generation;
    s_dist[start] = 0.0f;
    s_cost[start] = 0.0f;
    push(start);
    while (size > 0) {
        int u = pop();
        const CPathNode* node = NavNode(u);
        for (int k = 0; k < node->m_numLinks; k++) {
            int v = node->m_links[k];
            if (v < 0 || v >= n || !NavNode(v)->m_enabled) {
                continue;
            }
            float step = Length(NavPos(v) - NavPos(u));
            float d = s_dist[u] + step;
            if (d > reach) {
                continue;
            }
            float e = 0.5f * (NodeExposure(u) + NodeExposure(v));
            float c = s_cost[u] + step * (1.0f + weight * e);
            if (s_stamp[v] != s_generation || c < s_cost[v]) {
                s_stamp[v] = s_generation;
                s_dist[v] = d;
                s_cost[v] = c;
                if (size < kMaxNodes * 4) {
                    push(v);
                }
            }
        }
    }
}

bool RouteTo(int node, float* dist, float* cost) {
    if (node < 0 || node >= kMaxNodes || s_stamp[node] != s_generation) {
        return false;
    }
    *dist = s_dist[node];
    *cost = s_cost[node];
    return true;
}

float ScoreCover(const Pick& p, int i, bool here) {
    CCoverPoint* c = NavCover(i);
    int nc = NavCoverNode(i);
    if (c == NULL || nc < 0) {
        return 1e30f;
    }
    CAIObject* ai = p.s->ai;
    bool ours = ai->m_pCoverPoint == c;
    int coverTeam = CoverTeamOf(c);
    float dist = 0.0f, cost = 0.0f;
    if (!here && !RouteTo(nc, &dist, &cost)) {
        s_rejected[kRoute]++;
        return 1e30f;
    }
    if (!ours && ((c->m_occupied & 7) != 0 || (coverTeam != 0 && coverTeam != ai->field_0x14) ||
                  CoverClaimed(i, p.s))) {
        s_rejected[kTaken]++;
        return 1e30f;
    }
    int peek = ours ? (int)ai->m_coverType : (int)c->GetAvailablePeekPosition();
    if (peek == 0) {
        s_rejected[kPeek]++;
        return 1e30f;
    }
    Vec3 stand = CoverStandSpot(c, peek);
    float toKnown = DistanceXY(stand, p.known);
    if (toKnown < 8.0f || toKnown > 45.0f) {
        s_rejected[kRange]++;
        return 1e30f;
    }
    CAIFilterRealPosition threat = ToPos(p.known);
    int bits = SightBits(p.knownNode, nc);
    float score = 0.0f;
    if (!c->ProvidesCover(ToPos(stand), &threat, ai)) {
        // Falling back, a spot he can't see a crouching soldier at will do.
        if (p.job != NATIVE_EDITOR_JOB_FALL_BACK || (bits & SIGHT_CROUCH)) {
            s_rejected[kCovers]++;
            return 1e30f;
        }
        score += 4.0f;
    }
    if (bits & SIGHT_CROUCH) {
        score += 8.0f;
    }
    if (!(bits & SIGHT_STAND)) {
        score += p.job == NATIVE_EDITOR_JOB_FLANK ? 6.0f : 3.0f;
    }
    score += 0.05f * dist + 0.5f * (cost - dist);
    score += Spacing(p.s, stand);
    if (p.job == NATIVE_EDITOR_JOB_BOUND) {
        score -= g_profile.advance * (DistanceXY(p.at, p.known) - toKnown);
        if (toKnown < 12.0f) {
            score += 0.5f * (12.0f - toKnown);
        }
    } else if (p.job == NATIVE_EDITOR_JOB_FALL_BACK) {
        float gain = toKnown - DistanceXY(p.at, p.known);
        if (gain < 5.0f) {
            s_rejected[kAngle]++;
            return 1e30f;
        }
        score -= 0.4f * (gain < 20.0f ? gain : 20.0f);
    } else if (p.job == NATIVE_EDITOR_JOB_FLANK) {
        Vec3 a = stand - p.known;
        Vec3 b = p.center - p.known;
        a.z = 0.0f;
        b.z = 0.0f;
        float cosine = Dot(Normalized(a), Normalized(b));
        if (cosine > 0.5f) {
            s_rejected[kAngle]++;
            return 1e30f;
        }
        score -= 8.0f * (0.5f - cosine);
        float cross = b.x * a.y - b.y * a.x;
        if (p.side != 0.0f && cross * p.side < 0.0f) {
            score += 3.0f;
        }
        if (toKnown > 30.0f || toKnown < 10.0f) {
            score += 0.3f * (toKnown > 30.0f ? toKnown - 30.0f : 10.0f - toKnown);
        }
    }
    return score;
}

int ChooseCover(const Pick& p, float* score) {
    Routes(p.node, p.reach, g_profile.exposure > 1.0f ? g_profile.exposure : 1.0f);
    memset(s_rejected, 0, sizeof(s_rejected));
    int best = -1;
    float bestScore = 1e30f;
    for (int i = 0; i < NavNumCovers(); i++) {
        if (NavCover(i) == p.s->ai->m_pCoverPoint) {
            continue;
        }
        float sc = ScoreCover(p, i, false);
        if (sc < bestScore) {
            bestScore = sc;
            best = i;
        }
    }
    *score = bestScore;
    Trace("%p %s search from node %d: best cover %d (%.1f); left out: %d out of reach, %d taken, %d no peek, %d "
          "too near or far, %d don't cover, %d not round the side or back",
          p.s->ai,
          p.job == NATIVE_EDITOR_JOB_FLANK       ? "flank"
          : p.job == NATIVE_EDITOR_JOB_FALL_BACK ? "fall back"
                                                 : "bound",
          p.node, best, bestScore, s_rejected[kRoute],
          s_rejected[kTaken], s_rejected[kPeek], s_rejected[kRange], s_rejected[kCovers], s_rejected[kAngle]);
    return best;
}

int SearchSpots(int knownNode, float reach, const int* watchers, int numWatchers, const Vec3* visited,
                int numVisited, Vec3* out, int max) {
    static int candidates[kMaxNodes];
    int n = NavNumNodes();
    if (knownNode < 0 || knownNode >= n || max <= 0) {
        return 0;
    }
    Routes(knownNode, reach, 0.0f);
    Vec3 known = NavPos(knownNode);
    int numCandidates = 0;
    for (int v = 0; v < n && v < kMaxNodes; v++) {
        float dist, cost;
        if (!RouteTo(v, &dist, &cost) || dist < 5.0f) {
            continue;
        }
        Vec3 at = NavPos(v);
        bool skip = false;
        for (int k = 0; k < numVisited && !skip; k++) {
            skip = DistanceXY(visited[k], at) < 6.0f;
        }
        for (int w = 0; w < numWatchers && !skip; w++) {
            skip = watchers[w] == v || (watchers[w] >= 0 && (SightBits(watchers[w], v) & SIGHT_STAND));
        }
        if (!skip) {
            candidates[numCandidates++] = v;
        }
    }
    int found = 0;
    while (found < max) {
        int best = -1;
        float bestApart = 6.0f;
        for (int c = 0; c < numCandidates; c++) {
            Vec3 at = NavPos(candidates[c]);
            float apart = DistanceXY(at, known);
            for (int k = 0; k < found && apart > bestApart; k++) {
                float d = DistanceXY(at, out[k]);
                apart = d < apart ? d : apart;
            }
            if (apart > bestApart) {
                bestApart = apart;
                best = candidates[c];
            }
        }
        if (best < 0) {
            break;
        }
        out[found++] = NavPos(best);
    }
    Trace("search from node %d within %.0f: %d hidden spots, picked %d", knownNode, reach, numCandidates, found);
    return found;
}

}  // namespace nai
