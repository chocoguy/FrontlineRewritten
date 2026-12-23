// Rewritten's squad AI (GP9; docs/port/squad-ai-plan.md): the tactical world
// model's graph.
// - The graph: the level's A* path nodes (CPathNodeList), their pockets
//   (pieces with no links between them, joined in play by doors and scripted
//   moves), and the cover points with their nearest node. Built at the first
//   director update of a level, once the nodes and cover points are loaded;
//   then the sight cache (sightcache.cpp) is built or read for it, and the
//   threat map (threat.cpp) follows the player.
// - The editor's Squad view (NativeSquadFillEditor).
// - FRONTLINE_SQUAD_PROBE=1: checks the AI's own line test
//   (CCDBObject::LineBlocked) against the game's on the compartments solid
//   now, times it, and counts enemy shots at the player while he is seen and
//   while hidden. Not for play.
//
// The game's own line test is not safe off the game thread: it marks the
// triangle groups it visits by negating their counts in the level's shared
// data (phase2-status.md, "Squad AI", Q0).

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <chrono>

#include "ai/enhanced/AIInternal.h"
#include "ai/AIFilter.h"
#include "ai/CoverPoint.h"
#include "ai/PathNode.h"
#include "ai/PathNodeList.h"
#include "world/SceneNode.h"
#include "script/ScriptTypes.h"
#include "collision/CDBObject.h"
#include "collision/Collision.h"
#include "math/Line.h"
#include "world/PropertyData.h"
#include "world/Scene.h"
#include "world/WorldVolume.h"
#include "frontline/editor.h"
#include "frontline/hooks.h"

namespace nai {
namespace {

const int kMaxNodes = 8192;   // 4_3 has 7,953
const int kMaxCovers = 1024;  // 2_2 has 254
const u32 kCoverCrc = 0x9101C906;
const int kTriggerWaypoint = 5;
const float kSightRange = 60.0f;  // the sight cache's reach
const float kEditorRange = 80.0f; // nodes copied to the editor around its camera

// The graph. s_numNodes is -1 until built for this level.
int s_numNodes = -1;
int s_numLinks;
CPathNode* s_nodes;
s16 s_pocket[kMaxNodes];
Vec3 s_pos[kMaxNodes];
int s_numPockets;

int s_numCovers;
CCoverPoint* s_covers[kMaxCovers];
int s_coverNode[kMaxCovers];

// ---- The probe

const int kProbePairs = 4000;

struct Pair {
    Vec3 from, to;
};
Pair s_pairList[kProbePairs];
u8 s_reference[kProbePairs];
int s_numPairs;
bool s_probeOn;
bool s_probeStarted;
float s_lineMicros;
int s_shotsSeen, s_shotsHidden, s_shotsSuppressing;
float s_nextShotReport;

int Find(int* parent, int i) {
    while (parent[i] != i) {
        parent[i] = parent[parent[i]];
        i = parent[i];
    }
    return i;
}

Vec3 NodePos(int i) { return s_pos[i]; }

void Build() {
    s_numNodes = 0;
    s_numLinks = 0;
    s_numPockets = 0;
    s_numCovers = 0;
    CPathNodeList* list = g_aigAIFilterGlobalObject.m_pathNodes;
    if (list != NULL && list->m_nodes != NULL) {
        s_nodes = list->m_nodes;
        s_numNodes = list->m_numNodes < kMaxNodes ? list->m_numNodes : kMaxNodes;
        if (list->m_numNodes > kMaxNodes) {
            Trace("nav: %d path nodes, only %d kept", list->m_numNodes, kMaxNodes);
        }
    }
    for (int i = 0; i < s_numNodes; i++) {
        s_pos[i] = Vec3(s_nodes[i].m_pos[0], s_nodes[i].m_pos[1], s_nodes[i].m_pos[2]);
    }
    // Pockets: links joined both ways (some are one-way).
    static int parent[kMaxNodes];
    for (int i = 0; i < s_numNodes; i++) {
        parent[i] = i;
    }
    for (int i = 0; i < s_numNodes; i++) {
        const CPathNode& n = s_nodes[i];
        for (int k = 0; k < n.m_numLinks; k++) {
            int j = n.m_links[k];
            if (j < 0 || j >= s_numNodes) {
                continue;
            }
            s_numLinks++;
            int a = Find(parent, i), b = Find(parent, j);
            if (a != b) {
                parent[a] = b;
            }
        }
    }
    static s16 id[kMaxNodes];
    for (int i = 0; i < s_numNodes; i++) {
        id[i] = -1;
    }
    for (int i = 0; i < s_numNodes; i++) {
        int root = Find(parent, i);
        if (id[root] < 0) {
            id[root] = (s16)s_numPockets++;
        }
        s_pocket[i] = id[root];
    }
    // Cover points and their nearest node.
    for (int i = 0; i < g_pNumTriggers && s_numCovers < kMaxCovers; i++) {
        TriggerObject_struct* t = &g_pTriggerObjects[i];
        TriggerObjectData_struct* data = t->m_data;
        if (data == NULL || data->m_type != kTriggerWaypoint || (u32)data->field_0x48 != kCoverCrc) {
            continue;
        }
        CCoverPoint* c = (CCoverPoint*)t;
        Vec3 at(c->m_data->position[0], c->m_data->position[1], c->m_data->position[2]);
        int best = -1;
        float bestD = 1e30f;
        for (int n = 0; n < s_numNodes; n++) {
            Vec3 d = NodePos(n) - at;
            float dd = Dot(d, d);
            if (dd < bestD) {
                bestD = dd;
                best = n;
            }
        }
        s_coverNode[s_numCovers] = best;
        s_covers[s_numCovers++] = c;
    }
    Trace("nav: %d nodes, %d links, %d pockets, %d cover points", s_numNodes, s_numLinks, s_numPockets,
          s_numCovers);
    SightBuild(s_numNodes, s_pos, s_pos, s_numNodes * (int)sizeof(Vec3));
}

// ---- The probe

bool WorldSight(const Vec3& from, const Vec3& to) {
    return !CAIFilterGlobal::CheckVisionLineToWorld(ToPos(from), ToPos(to));
}

typedef dwi::list<const CCDBObject*>::node SubVolumeNode;

void StartProbe() {
    s_probeStarted = true;
    if (s_numNodes < 2) {
        fprintf(stderr, "squad probe: no path nodes on this stage\n");
        return;
    }
    s_numPairs = 0;
    const float r2 = kSightRange * kSightRange;
    for (int tries = 0; tries < kProbePairs * 64 && s_numPairs < kProbePairs; tries++) {
        int i = (int)(Random() * s_numNodes), j = (int)(Random() * s_numNodes);
        Vec3 a = NodePos(i), b = NodePos(j);
        Vec3 d = b - a;
        if (i == j || Dot(d, d) > r2) {
            continue;
        }
        s_pairList[s_numPairs].from = Up(a, 1.5f);
        s_pairList[s_numPairs].to = Up(b, 1.5f);
        s_numPairs++;
    }
    // The AI's line test against the game's, on each compartment solid now.
    ISceneNode* world = (ISceneNode*)g_scene.m_world;
    const CWorldVolume* volume =
        world != NULL ? (const CWorldVolume*)world->GetWorldBoundingVolume((ISceneNode::EVolumeType)0) : NULL;
    int tests = 0, differ = 0, blocked = 0, solid = 0;
    if (volume != NULL) {
        for (const SubVolumeNode* n = volume->m_subVolumes.m_head.next; n != &volume->m_subVolumes.m_head;
             n = n->next) {
            const CCDBObject* sub = n->value;
            solid++;
            for (int i = 0; i < s_numPairs; i++) {
                CLine3 line(CVector3(s_pairList[i].from.x, s_pairList[i].from.y, s_pairList[i].from.z),
                            CVector3(s_pairList[i].to.x, s_pairList[i].to.y, s_pairList[i].to.z));
                CCollision collision;
                collision.m_flags &= ~0x80;
                bool game = sub->TestCollision(line, collision, false) != CLSN_NONE;
                bool ours = sub->LineBlocked(line, true);
                tests++;
                blocked += game;
                differ += game != ours;
            }
        }
    }
    fprintf(stderr, "squad probe: the AI's line test against the game's on %d compartments: %d tests, %d "
                    "blocked, %d differ\n",
            solid, tests, blocked, differ);
    // The AI's world against the game's: the same, but for doors and props, and
    // where a stage can't have all of it solid at once (kApart in WorldObject.cpp).
    int clear = 0, agree = 0;
    auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < s_numPairs; i++) {
        s_reference[i] = (u8)!SightBlocked(s_pairList[i].from, s_pairList[i].to);
        clear += s_reference[i];
    }
    double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    s_lineMicros = s_numPairs > 0 ? (float)(seconds * 1e6 / s_numPairs) : 0.0f;
    int wrong = 0;  // blocked in the game's world but clear in the AI's
    for (int i = 0; i < s_numPairs; i++) {
        u8 live = (u8)WorldSight(s_pairList[i].from, s_pairList[i].to);
        agree += live == s_reference[i];
        wrong += !live && s_reference[i];
    }
    fprintf(stderr,
            "squad probe: %d node pairs, %d clear in the AI's world; %.2f us a test; %d agree with the game's "
            "world; %d blocked there but clear here\n",
            s_numPairs, clear, s_lineMicros, agree, wrong);
}

void UpdateProbe() {
    if (!s_probeOn) {
        return;
    }
    if (!s_probeStarted) {
        StartProbe();
    }
    float now = Now();
    if (now >= s_nextShotReport) {
        s_nextShotReport = now + 15.0f;
        if (s_shotsSeen + s_shotsHidden + s_shotsSuppressing > 0) {
            fprintf(stderr,
                    "squad probe: enemy shots at the player so far: %d while seen, %d while hidden, %d suppressing\n",
                    s_shotsSeen, s_shotsHidden, s_shotsSuppressing);
        }
    }
}

}  // namespace

void ResetNavGraph() {
    ResetSight();
    ResetThreat();
    s_numNodes = -1;
    s_nodes = NULL;
    s_numCovers = 0;
    s_probeStarted = false;
    s_shotsSeen = 0;
    s_shotsHidden = 0;
    s_shotsSuppressing = 0;
    s_nextShotReport = 0.0f;
    const char* probe = getenv("FRONTLINE_SQUAD_PROBE");
    s_probeOn = probe != NULL && atoi(probe) != 0;
}

void NavUpdate() {
    if (s_numNodes < 0) {
        Build();
    }
    ThreatUpdate();
    UpdateProbe();
}

void NavProbeShot(const State* s) {
    if (!s_probeOn || s->ai->m_pTarget == NULL || s->ai->m_pTarget != PlayerAI()) {
        return;
    }
    if (Suppressing(s)) {
        s_shotsSuppressing++;
    } else if (s->ai->m_targetVisible) {
        s_shotsSeen++;
    } else {
        s_shotsHidden++;
    }
}

int NavNumNodes() { return s_numNodes > 0 ? s_numNodes : 0; }
int NavNumCovers() { return s_numNodes >= 0 ? s_numCovers : 0; }
CCoverPoint* NavCover(int i) { return i >= 0 && i < NavNumCovers() ? s_covers[i] : NULL; }
int NavCoverNode(int i) { return i >= 0 && i < NavNumCovers() ? s_coverNode[i] : -1; }
int NavCoverIndex(const CCoverPoint* cover) {
    for (int i = 0; i < NavNumCovers(); i++) {
        if (s_covers[i] == cover) {
            return i;
        }
    }
    return -1;
}
const CPathNode* NavNode(int node) { return &s_nodes[node]; }
Vec3 NavPos(int node) { return node >= 0 && node < NavNumNodes() ? s_pos[node] : Vec3(); }

int NavIndex(const CPathNode* node) {
    if (node == NULL || s_nodes == NULL || node < s_nodes || node >= s_nodes + NavNumNodes()) {
        return -1;
    }
    return (int)(node - s_nodes);
}

int NavNearest(const Vec3& at) {
    // The nearest node, counting height differences three times (floors).
    int best = -1;
    float bestD = 1e30f;
    for (int i = 0; i < NavNumNodes(); i++) {
        Vec3 d = s_pos[i] - at;
        float dd = d.x * d.x + d.y * d.y + 9.0f * d.z * d.z;
        if (dd < bestD) {
            bestD = dd;
            best = i;
        }
    }
    return best;
}
int NavPocket(int node) { return node >= 0 && node < NavNumNodes() ? s_pocket[node] : -1; }

}  // namespace nai

using namespace nai;

void NativeSquadFillEditor(NativeEditorFrame* f) {
    NativeEditorSquadView* v = &f->squad;
    v->valid = NativeAIOn() && s_numNodes >= 0;
    v->squadAI = SquadOn();
    v->numNodes = v->numLinks = v->numCovers = v->numSoldiers = 0;
    v->totalNodes = NavNumNodes();
    v->totalLinks = s_numLinks;
    v->numPockets = s_numPockets;
    v->totalCovers = s_numCovers;
    v->lineTestMicros = s_lineMicros;
    v->shotsSeen = s_shotsSeen;
    v->shotsHidden = s_shotsHidden;
    v->sightReady = SightReady();
    v->sightPairs = SightEntries() / 2;
    v->sightSeconds = SightBuildSeconds();
    v->sightFromDisk = SightFromDisk();
    if (!v->valid) {
        return;
    }
    // The camera's position: the view's rotation transposed, times -t.
    const float(*m)[4] = f->view;
    Vec3 t(m[0][3], m[1][3], m[2][3]);
    Vec3 cam(-(m[0][0] * t.x + m[1][0] * t.y + m[2][0] * t.z), -(m[0][1] * t.x + m[1][1] * t.y + m[2][1] * t.z),
             -(m[0][2] * t.x + m[1][2] * t.y + m[2][2] * t.z));
    v->center[0] = cam.x;
    v->center[1] = cam.y;
    v->center[2] = cam.z;
    static int slot[kMaxNodes];  // the node's index in v->nodes, or -1
    const float r2 = kEditorRange * kEditorRange;
    for (int i = 0; i < s_numNodes; i++) {
        slot[i] = -1;
        Vec3 d = NodePos(i) - cam;
        if (Dot(d, d) > r2 || v->numNodes == NATIVE_EDITOR_MAX_NAV_NODES) {
            continue;
        }
        slot[i] = v->numNodes;
        NativeEditorNavNode* n = &v->nodes[v->numNodes++];
        n->position[0] = s_nodes[i].m_pos[0];
        n->position[1] = s_nodes[i].m_pos[1];
        n->position[2] = s_nodes[i].m_pos[2];
        n->pocket = s_pocket[i];
        int threat = ThreatFlags(i);
        n->flags = (s_nodes[i].m_enabled ? 0 : NATIVE_EDITOR_NAV_DISABLED) |
                   ((threat & THREAT_SEEN) ? NATIVE_EDITOR_NAV_SEEN : 0) |
                   ((threat & THREAT_WATCHED) ? NATIVE_EDITOR_NAV_WATCHED : 0) |
                   ((threat & THREAT_SOON) ? NATIVE_EDITOR_NAV_SOON : 0);
    }
    for (int i = 0; i < s_numNodes; i++) {
        if (slot[i] < 0) {
            continue;
        }
        const CPathNode& n = s_nodes[i];
        for (int k = 0; k < n.m_numLinks && v->numLinks < NATIVE_EDITOR_MAX_NAV_LINKS; k++) {
            int j = n.m_links[k];
            // Each link once: from the lower index, or one-way.
            if (j < 0 || j >= s_numNodes || slot[j] < 0) {
                continue;
            }
            v->links[v->numLinks][0] = (unsigned short)slot[i];
            v->links[v->numLinks][1] = (unsigned short)slot[j];
            v->numLinks++;
        }
    }
    for (int i = 0; i < s_numCovers && v->numCovers < NATIVE_EDITOR_MAX_NAV_COVERS; i++) {
        CCoverPoint* c = s_covers[i];
        Vec3 at(c->m_data->position[0], c->m_data->position[1], c->m_data->position[2]);
        Vec3 d = at - cam;
        if (Dot(d, d) > r2) {
            continue;
        }
        NativeEditorNavCover* out = &v->covers[v->numCovers++];
        out->position[0] = at.x;
        out->position[1] = at.y;
        out->position[2] = at.z;
        Vec3 facing = CoverFacing(c);
        out->facing[0] = facing.x;
        out->facing[1] = facing.y;
        out->peeks = (int)c->m_data->flags;  // little-endian, as the CPU
        out->occupied = (int)c->m_occupied;
        out->pocket = NavPocket(s_coverNode[i]);
    }
    FillSquadSoldiers(v);
}
