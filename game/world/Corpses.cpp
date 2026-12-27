// Rewritten: the bodies of the dead stay where they fell (world/Corpses.h).
//
// A body is the dead soldier's own animated object, out of the scene and
// drawn by NativeCorpsesDraw in its last pose (nothing updates it, so its
// animation stays on the death animation's last frame). Everything else the
// soldier held goes back as CleanUp would give it: the hit volumes, the
// weapons, a helmet object (its mesh is kept on the head as a bare mesh), the
// AI. Its two bounding boxes come from a pool too, so the body uses copies of
// its own below.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "anim/AnimObjectFactory.h"
#include "ai/AIFilter.h"
#include "ai/AIObject.h"
#include "ai/SoldierObject.h"
#include "collision/VolBox.h"
#include "render/DrawContext.h"
#include "core/GameLoop.h"
#include "player/PlayerObject.h"
#include "script/ObjectCreation.h"
#include "script/ScriptEvents.h"
#include "script/ScriptGameObject.h"
#include "script/ScriptTypes.h"
#include "weapons/GroundGuns.h"
#include "world/Beach.h"
#include "world/Scene.h"
#include "world/StaticObject.h"
#include "world/StaticObjectFactory.h"
#include "world/Corpses.h"
#include "frontline/hooks.h"

bool g_nativeCorpsesOn;

namespace {

// Bodies kept at most (and the factory's extra slots, 20 KB each). No stage places
// more than 150 soldiers.
const int kMaxCorpses = 256;

// A fade duration no body reaches: it holds.
const float kHoldDuration = 1.0e30f;

struct Corpse {
    CSoldierObject* soldier;
    CVolBox localBound;
    CVolBox worldBound;
};

// Oldest first.
Corpse s_corpses[kMaxCorpses];
int s_numCorpses;

// The draw pass each was last in view, noted as they're drawn: only which body
// goes to make room depends on it, never play.
unsigned int s_lastDrawn[kMaxCorpses];
unsigned int s_drawPass;

void Release(int i) {
    g_AnimObjFactory.ReleaseObject(s_corpses[i].soldier);
    s_numCorpses--;
    for (; i < s_numCorpses; i++) {
        s_corpses[i].soldier = s_corpses[i + 1].soldier;
        s_corpses[i].localBound = s_corpses[i + 1].localBound;
        s_corpses[i].worldBound = s_corpses[i + 1].worldBound;
        s_lastDrawn[i] = s_lastDrawn[i + 1];
        s_corpses[i].soldier->m_pLocalBound = &s_corpses[i].localBound;
        s_corpses[i].soldier->m_pWorldBound = &s_corpses[i].worldBound;
    }
}

// Makes room for one more: the oldest body not seen in the last draw, or
// failing that the oldest.
void MakeRoom() {
    for (int i = 0; i < s_numCorpses; i++) {
        if (s_lastDrawn[i] != s_drawPass) {
            Release(i);
            return;
        }
    }
    Release(0);
}

}  // namespace

void NativeCorpsesLevelStart(bool multiplayer) {
    const char* env = getenv("FRONTLINE_CORPSES");
    bool off = env != NULL && strcmp(env, "off") == 0;
    g_nativeCorpsesOn = !multiplayer && !off;
    s_numCorpses = 0;
}

int NativeCorpseSlots() {
    return g_nativeCorpsesOn ? kMaxCorpses : 0;
}

void NativeCorpseFadeOut(CSoldierObject* soldier) {
    soldier->m_fadeDuration = kHoldDuration;
}

bool NativeCorpsePending(CSoldierObject* soldier) {
    const CAIFilterObject* filter = soldier->m_aiDoodad.m_pFilter;
    return g_nativeCorpsesOn && !soldier->m_fading && filter != NULL && filter->m_pAIObject != NULL &&
           filter->m_pAIObject->m_status.m_vars[AISTATUS_DEAD] == 15;
}

bool NativeCorpseKeep(CSoldierObject* soldier) {
    // Only bodies the script was fading: soldiers removed alive (out of sight
    // to make room for others) still go.
    if (!g_nativeCorpsesOn || !soldier->m_fading) {
        return false;
    }
    if (s_numCorpses == kMaxCorpses) {
        MakeRoom();
    }
    s_lastDrawn[s_numCorpses] = s_drawPass;
    Corpse& c = s_corpses[s_numCorpses++];
    c.soldier = soldier;

    // CSoldierObject::CleanUp, but for the bounding boxes and the helmet.
    if (soldier->m_pLocalVolume != NULL) {
        FreeAnimatedVolume(soldier->m_pLocalVolume);
    }
    if (soldier->m_pWorldVolume != NULL) {
        FreeAnimatedVolume(soldier->m_pWorldVolume);
    }
    soldier->m_pLocalVolume = NULL;
    soldier->m_pWorldVolume = NULL;
    soldier->m_pHitVolume = NULL;
    c.localBound = *(CVolBox*)soldier->m_pLocalBound;
    c.worldBound = *(CVolBox*)soldier->m_pWorldBound;
    FreeBoxVolume(soldier->m_pLocalBound);
    FreeBoxVolume(soldier->m_pWorldBound);
    soldier->m_pLocalBound = &c.localBound;
    soldier->m_pWorldBound = &c.worldBound;
    groundguns::FromSoldier(soldier);  // (if it's still in his hands)
    beach::Dropped(soldier);
    soldier->RemoveWeapons();
    u32 head = soldier->FindAttachPoint("head");
    if (head != (u32)-1 && soldier->m_attachType[head] == SOLDIER_ATTACH_OBJECT) {
        CStaticObject* helmet = (CStaticObject*)soldier->m_attached[head];
        if (helmet->IsDrawEnabled()) {
            soldier->m_attached[head] = helmet->m_pMesh;
            soldier->m_attachType[head] = SOLDIER_ATTACH_MESH;
        } else {
            soldier->m_attached[head] = NULL;
            soldier->m_attachType[head] = SOLDIER_ATTACH_NONE;
        }
        CStaticObjectFactory::DeallocateStaticObject(helmet);
    }
    soldier->m_aiDoodad.CleanUp();
    // Its script is destroyed with it.
    soldier->m_pScriptObject = NULL;
    // Its last pose, for good: no update reaches it any more.
    soldier->FinishUpdate(0.0f);
    return true;
}

// FRONTLINE_KILL_ENEMIES. Their scripts do the dying, as when they're shot.
static void KillEnemies() {
    int killed = 0;
    for (BSGO_Basic* go = g_pGermanList; go != NULL; go = go->m_pNext) {
        BSObject* script = go->m_object;
        if (script == NULL || script->m_trigger == NULL || script->m_trigger->m_data == NULL ||
            script->m_trigger->m_data->m_team != 2) {
            continue;
        }
        BS_STRUCT_HitByBulletInfo_struct* hit =
            (BS_STRUCT_HitByBulletInfo_struct*)BSEventGetEventMemoryBlock(sizeof(BS_STRUCT_HitByBulletInfo_struct));
        memset(hit, 0, sizeof(*hit));
        hit->m_firedBy = g_scene.GetPlayer(0)->GetScriptObject();
        hit->m_damage = 1000;
        hit->m_bulletType = 2;
        hit->m_location = 2;
        BSObjectTriggerEvent(script, 0x2B, hit, NULL, false);
        killed++;
    }
    fprintf(stderr, "[corpses] %d enemies hit; %d bodies lie about\n", killed, s_numCorpses);
}

void NativeCorpsesUpdate(float dt) {
    static bool s_read;
    static float s_at[32];
    static int s_count, s_next;
    static float s_time;
    if (!s_read) {
        s_read = true;
        for (const char* text = getenv("FRONTLINE_KILL_ENEMIES"); text != NULL && s_count < 32;) {
            s_at[s_count++] = (float)atof(text);
            text = strchr(text, ',');
            text = text != NULL ? text + 1 : NULL;
        }
    }
    s_time += dt / 60.0f;
    if (s_next < s_count && s_time >= s_at[s_next]) {
        s_next++;
        KillEnemies();
    }
}

void NativeCorpsesDraw(CDrawContext& ctx) {
    if (!ctx.m_keyLight) {
        s_drawPass++;
    }
    for (int i = 0; i < s_numCorpses; i++) {
        CSoldierObject* soldier = s_corpses[i].soldier;
        if (soldier->IsDrawEnabled() && soldier->IsVisible(ctx)) {
            if (!ctx.m_keyLight) {  // (that isn't the player seeing it)
                s_lastDrawn[i] = s_drawPass;
            }
            ctx.m_objectId = soldier->m_drawId;  // as it had alive
            ctx.m_objectSlot = DRAW_SLOT_BODY;
            soldier->Draw(ctx);
        }
    }
}

int NativeCorpsesNear(float x, float y, float radius) {
    int count = 0;
    for (int i = 0; i < s_numCorpses; i++) {
        CVector3 at;
        s_corpses[i].soldier->GetPosition(at);
        const float dx = at.x - x, dy = at.y - y;
        count += dx * dx + dy * dy < radius * radius;
    }
    return count;
}

void NativeCorpsesReset() {
    s_numCorpses = 0;
}
