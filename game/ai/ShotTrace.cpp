#include "ai/ShotTrace.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "ai/AIDoodad.h"
#include "ai/AIFilter.h"
#include "ai/AIObject.h"
#include "ai/SoldierObject.h"
#include "core/Main.h"
#include "player/PlayerObject.h"
#include "world/Scene.h"

namespace shottrace {
namespace {

int Level() {
    static const int level = [] {
        const char* env = getenv("FRONTLINE_SHOT_TRACE");
        return env != NULL ? atoi(env) : 0;
    }();
    return level;
}

struct Seen {
    const void* soldier;
    int frame;  // last drawn
};
Seen s_seen[256];

struct Tally {
    int shots;
    int off;  // left over a degree from the aim
    float worst;
    double total;
    int mounted;
    int mountedOff;
    int hits;
};
Tally s_tally[2];  // [0] unseen, [1] in view
int s_nextPrint = 600;

Seen* Find(const void* soldier) {
    Seen* oldest = &s_seen[0];
    for (int i = 0; i < 256; i++) {
        if (s_seen[i].soldier == soldier) {
            return &s_seen[i];
        }
        if (s_seen[i].frame < oldest->frame) {
            oldest = &s_seen[i];
        }
    }
    oldest->soldier = soldier;
    oldest->frame = -1000;
    return oldest;
}

// Scripts and AI run before the frame is drawn: in view means the last one.
Tally& TallyOf(const void* soldier) { return s_tally[GetFrameCount() - Find(soldier)->frame <= 1]; }

void Print() {
    if (GetFrameCount() < s_nextPrint) {
        return;
    }
    s_nextPrint = GetFrameCount() + 600;
    for (int i = 1; i >= 0; i--) {
        const Tally& t = s_tally[i];
        fprintf(stderr, "[shots] %s: %d shots, %d off by over 1 degree (worst %.1f, mean %.2f), mounted %d, %d off, %d hits\n",
                i ? "in view" : "unseen", t.shots, t.off, t.worst, t.shots ? t.total / t.shots : 0.0, t.mounted,
                t.mountedOff, t.hits);
    }
}

float Degrees(const CVector3& a, const CVector3& b) {
    float la = sqrtf(a.x * a.x + a.y * a.y + a.z * a.z);
    float lb = sqrtf(b.x * b.x + b.y * b.y + b.z * b.z);
    if (la == 0.0f || lb == 0.0f) {
        return 0.0f;
    }
    float d = (a.x * b.x + a.y * b.y + a.z * b.z) / (la * lb);
    return 57.29578f * acosf(d > 1.0f ? 1.0f : d < -1.0f ? -1.0f : d);
}

CAIObject* AIOf(ISceneNode* node) {
    CAIDoodad* doodad = node != NULL ? node->GetAIDoodad() : NULL;
    return doodad != NULL && doodad->m_pFilter != NULL ? doodad->m_pFilter->m_pAIObject : NULL;
}

}  // namespace

bool On() { return Level() != 0; }

void Tick() {
    if (On()) {
        if (Level() > 1) {
            g_cheats.m_invincible = 1;
        }
        Print();
    }
}

void Drawn(const CSoldierObject* soldier) {
    if (On()) {
        Find(soldier)->frame = GetFrameCount();
    }
}

void Fired(CSoldierObject* soldier, const CVector3& dir, const CVector3& wanted, bool mounted) {
    if (!On()) {
        return;
    }
    CAIObject* ai = AIOf(soldier);
    CAIObject* player = AIOf((ISceneNode*)g_scene.GetPlayer(0));
    if (ai == NULL || player == NULL || ai->m_pTarget != player) {
        return;
    }
    Tally& t = TallyOf(soldier);
    float off = Degrees(dir, wanted);
    t.shots++;
    t.off += off > 1.0f;
    t.total += off;
    t.worst = off > t.worst ? off : t.worst;
    t.mounted += mounted;
    t.mountedOff += mounted && off > 1.0f;
}

void HitPlayer(const ISceneNode* firedBy) {
    if (On() && firedBy != NULL && firedBy->AsSoldierObject() != NULL) {
        TallyOf(firedBy->AsSoldierObject()).hits++;
    }
}

}  // namespace shottrace
