// Rewritten's squad AI (GP9; docs/port/squad-ai-plan.md): the threat map, and
// routes priced by it.
//
// - The threat map, every 0.2 s: the path nodes the player can see now (his
//   nearest node's sight row at standing height, corrected by live tests,
//   doors and props included, for nodes close to him), those he watches (in
//   his view), and those he could see after a few seconds' walk (the rows of
//   the nodes near him on the graph).
// - Routes: while the Squad AI setting is on, each step of an enemy soldier's
//   A* search costs extra by how exposed it is (NativeAIStepCost, in
//   CSearchNode::Setup), times the profile's `exposure`, so the engine's own
//   search prefers covered routes. The search may go that much further
//   (NativeAIPathBegin scales its cost limit).
// - FRONTLINE_AI_TRACE=1 prints each enemy path's length and how much of it
//   the player could see, and for a priced search the shortest route between
//   the same nodes on the same threat map (a plain Dijkstra here), with a
//   summary every 15 s.

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "ai/enhanced/AIInternal.h"
#include "ai/PathNode.h"
#include "ai/SearchNode.h"
#include "ai/SearchNodeList.h"

namespace nai {
namespace {

const float kRefresh = 0.2f;
const float kNearLive = 10.0f;   // nodes this close to the player get live tests
const int kMaxLive = 24;
const float kPredict = 8.0f;     // how far along the graph the player could soon be
const int kMaxPredict = 32;
const float kWatchCos = 0.77f;   // within about 40 degrees of where he looks
const int kMaxNodes = 8192;

u8 s_threat[kMaxNodes];
bool s_valid;
float s_next;
int s_playerNode = -1;

// The search running now (ComputeAStarPath isn't re-entered).
bool s_priced;

// Path statistics, for the trace.
int s_paths;
float s_length, s_seenLength;
int s_compared;  // priced paths compared with the shortest route
float s_pricedLength, s_pricedSeen, s_shortLength, s_shortSeen;
float s_nextReport;

// The shortest route by length from a to b (trace only): its length and the
// part of it the player sees, or false if b can't be reached.
bool Shortest(int a, int b, float* length, float* seen) {
    static float dist[kMaxNodes];
    static int prev[kMaxNodes];
    static int heap[kMaxNodes * 4];
    int n = NavNumNodes();
    if (a < 0 || b < 0 || a >= n || b >= n) {
        return false;
    }
    for (int i = 0; i < n; i++) {
        dist[i] = 1e30f;
        prev[i] = -1;
    }
    int size = 0;
    auto push = [&](int v) {
        int i = size++;
        while (i > 0 && dist[heap[(i - 1) / 2]] > dist[v]) {
            heap[i] = heap[(i - 1) / 2];
            i = (i - 1) / 2;
        }
        heap[i] = v;
    };
    auto pop = [&]() {
        int top = heap[0];
        int last = heap[--size];
        int i = 0;
        for (;;) {
            int c = 2 * i + 1;
            if (c >= size) {
                break;
            }
            if (c + 1 < size && dist[heap[c + 1]] < dist[heap[c]]) {
                c++;
            }
            if (dist[heap[c]] >= dist[last]) {
                break;
            }
            heap[i] = heap[c];
            i = c;
        }
        heap[i] = last;
        return top;
    };
    dist[a] = 0.0f;
    push(a);
    while (size > 0) {
        int u = pop();
        if (u == b) {
            break;
        }
        const CPathNode* node = NavNode(u);
        for (int k = 0; k < node->m_numLinks; k++) {
            int v = node->m_links[k];
            if (v < 0 || v >= n || !NavNode(v)->m_enabled) {
                continue;
            }
            float d = dist[u] + Length(NavPos(v) - NavPos(u));
            if (d < dist[v] && size < kMaxNodes * 4) {
                dist[v] = d;
                prev[v] = u;
                push(v);
            }
        }
    }
    if (dist[b] >= 1e29f) {
        return false;
    }
    *length = dist[b];
    *seen = 0.0f;
    for (int v = b; prev[v] >= 0; v = prev[v]) {
        if ((s_threat[v] & THREAT_SEEN) && (s_threat[prev[v]] & THREAT_SEEN)) {
            *seen += Length(NavPos(v) - NavPos(prev[v]));
        }
    }
    return true;
}

float Exposure(int node) {
    if (node < 0 || node >= kMaxNodes) {
        return 0.0f;
    }
    u8 t = s_threat[node];
    if (t & THREAT_WATCHED) {
        return 1.0f;
    }
    if (t & THREAT_SEEN) {
        return 0.75f;
    }
    if (t & THREAT_SOON) {
        return 0.35f;
    }
    return 0.0f;
}

void MarkRow(int node, u8 flag) {
    const u16* nbr;
    const u8* bits;
    int n = SightRow(node, &nbr, &bits);
    for (int i = 0; i < n; i++) {
        if (bits[i] & SIGHT_STAND) {
            s_threat[nbr[i]] |= flag;
        }
    }
}

void Refresh() {
    int numNodes = NavNumNodes();
    CAIObject* player = PlayerAI();
    s_valid = false;
    if (player == NULL || numNodes == 0 || !SightReady()) {
        return;
    }
    memset(s_threat, 0, numNodes < kMaxNodes ? numNodes : kMaxNodes);
    Vec3 at = ToVec(player->m_position);
    int p = NavNearest(at);
    s_playerNode = p;
    if (p < 0) {
        return;
    }
    // What he sees from where he is.
    s_threat[p] |= THREAT_SEEN;
    MarkRow(p, THREAT_SEEN);
    // What he could see soon: a breadth-first walk of the graph near him.
    int queue[kMaxPredict];
    float dist[kMaxPredict];
    int head = 0, tail = 0;
    queue[tail] = p;
    dist[tail++] = 0.0f;
    while (head < tail) {
        int n = queue[head];
        float d = dist[head++];
        if (n != p) {
            MarkRow(n, THREAT_SOON);
        }
        const CPathNode* node = NavNode(n);
        for (int k = 0; k < node->m_numLinks && tail < kMaxPredict; k++) {
            int j = node->m_links[k];
            if (j < 0 || j >= numNodes) {
                continue;
            }
            float dj = d + Length(NavPos(j) - NavPos(n));
            bool seen = false;
            for (int q = 0; q < tail; q++) {
                seen = seen || queue[q] == j;
            }
            if (!seen && dj <= kPredict) {
                queue[tail] = j;
                dist[tail++] = dj;
            }
        }
    }
    // Close to him, live tests (doors and props count), and where he looks.
    Vec3 eye = PlayerEye();
    Vec3 look = PlayerLook();
    const u16* nbr;
    const u8* bits;
    int n = SightRow(p, &nbr, &bits);
    int live = 0;
    for (int i = 0; i < n; i++) {
        int j = nbr[i];
        Vec3 spot = Up(NavPos(j), 1.5f);
        Vec3 d = spot - eye;
        float len = Length(d);
        if (len < kNearLive && live < kMaxLive) {
            live++;
            if (ClearSight(eye, spot, player->m_pFilter)) {
                s_threat[j] |= THREAT_SEEN;
            } else {
                s_threat[j] &= ~THREAT_SEEN;
            }
        }
        if ((s_threat[j] & THREAT_SEEN) && len > 0.01f && Dot(d, look) > kWatchCos * len) {
            s_threat[j] |= THREAT_WATCHED;
        }
    }
    s_valid = true;
}

void Report(float now) {
    if (!g_trace || now < s_nextReport) {
        return;
    }
    s_nextReport = now + 15.0f;
    if (s_paths > 0) {
        Trace("paths so far: %d enemy paths, %.0f long, %.0f%% in the player's sight (routes %s)", s_paths, s_length,
              s_length > 0.0f ? 100.0f * s_seenLength / s_length : 0.0f, SquadOn() ? "priced" : "not priced");
    }
    if (s_compared > 0) {
        Trace("priced against shortest, %d searches: %.0f long with %.0f in sight, against %.0f long with %.0f in "
              "sight",
              s_compared, s_pricedLength, s_pricedSeen, s_shortLength, s_shortSeen);
    }
}

}  // namespace

void ResetThreat() {
    s_valid = false;
    s_next = 0.0f;
    s_playerNode = -1;
    s_priced = false;
    s_paths = 0;
    s_length = 0.0f;
    s_seenLength = 0.0f;
    s_compared = 0;
    s_pricedLength = s_pricedSeen = s_shortLength = s_shortSeen = 0.0f;
    s_nextReport = 0.0f;
}

void ThreatUpdate() {
    float now = Now();
    if (now >= s_next) {
        s_next = now + kRefresh;
        Refresh();
    }
    Report(now);
}

float NodeExposure(int node) { return s_valid ? Exposure(node) : 0.0f; }

int ThreatFlags(int node) { return s_valid && node >= 0 && node < kMaxNodes ? s_threat[node] : 0; }
int ThreatPlayerNode() { return s_valid ? s_playerNode : -1; }

}  // namespace nai

using namespace nai;

float NativeAIPathBegin(CAIObject* ai, float maxCost) {
    State* s = Find(ai);
    s_priced = SquadOn() && s_valid && s != NULL && s->soldier && s->hostile && g_profile.exposure > 0.0f;
    return s_priced ? maxCost * (1.0f + g_profile.exposure) : maxCost;
}

float NativeAIStepCost(const CPathNode* from, const CPathNode* to, float length) {
    if (!s_priced) {
        return 0.0f;
    }
    float e = 0.5f * (Exposure(NavIndex(from)) + Exposure(NavIndex(to)));
    return length * g_profile.exposure * e;
}

void NativeAIPathEnd(CAIObject* ai, CSearchNodeList& path, bool reached) {
    bool priced = s_priced;
    s_priced = false;
    State* s = Find(ai);
    if (s == NULL || !s->soldier || !s->hostile || !s_valid) {
        return;
    }
    float length = 0.0f, seen = 0.0f;
    int count = 0;
    int first = -1, last = -1;
    const CSearchNode* prev = NULL;
    for (const CSearchNode* e = (const CSearchNode*)path.m_pHead; e != NULL; e = (const CSearchNode*)e->m_pNext) {
        count++;
        last = NavIndex(e->m_pPathNode);
        if (first < 0) {
            first = last;
        }
        if (prev != NULL) {
            int a = NavIndex(prev->m_pPathNode), b = NavIndex(e->m_pPathNode);
            float step = Length(NavPos(b) - NavPos(a));
            length += step;
            if ((ThreatFlags(a) & THREAT_SEEN) && (ThreatFlags(b) & THREAT_SEEN)) {
                seen += step;
            }
        }
        prev = e;
    }
    if (count < 2) {
        return;
    }
    s_paths++;
    s_length += length;
    s_seenLength += seen;
    float shortLength = 0.0f, shortSeen = 0.0f;
    if (g_trace && priced && Shortest(first, last, &shortLength, &shortSeen)) {
        s_compared++;
        s_pricedLength += length;
        s_pricedSeen += seen;
        s_shortLength += shortLength;
        s_shortSeen += shortSeen;
        Trace("%p path: %d nodes, %.1f long, %.0f%% in the player's sight%s; shortest %.1f long, %.0f%% in sight", ai,
              count, length, length > 0.0f ? 100.0f * seen / length : 0.0f, reached ? "" : ", partial", shortLength,
              shortLength > 0.0f ? 100.0f * shortSeen / shortLength : 0.0f);
        return;
    }
    Trace("%p path: %d nodes, %.1f long, %.0f%% in the player's sight%s%s", ai, count, length,
          length > 0.0f ? 100.0f * seen / length : 0.0f, reached ? "" : ", partial", priced ? "" : " (not priced)");
}
