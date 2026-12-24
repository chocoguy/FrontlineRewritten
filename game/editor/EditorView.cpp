// The level editor's view of the game (frontline/editor.h; developer only).
//
// Around the single player's g_scene.Draw (GameLoop, Moh2.cpp):
// - NativeEditorBeginDraw draws the frame from the editor's free camera, when
//   it flies: whichever camera the scene draws with (the player's, or a
//   cutscene's) is moved there for the draw and put back exactly afterwards,
//   so the game never sees it moved.
// - NativeEditorEndDraw fills the editor's frame: the camera, every placed
//   object (record), the live soldiers, tanks and boxes, and the selected
//   record's bytes.
// Without the editor showing (or built in), the platform hands out no frame
// and no camera, and these do nothing else.

#include "audio/Speak.h"
#include <stdio.h>
#include <string.h>

#include "frontline/ranks.h"
#include "ai/AIDoodad.h"
#include "ai/AIFilter.h"
#include "ai/AIObject.h"
#include "script/ScriptGameObject.h"
#include "weapons/AmmoCrates.h"
#include "world/SceneNode.h"
#include "ui/ShellMenu.h"
#include "script/ScriptTypes.h"
#include "render/Camera.h"
#include "world/EffectsTour.h"
#include "world/WorldTour.h"
#include "math/Matrix.h"
#include "script/ObjectCreation.h"
#include "world/PropertyData.h"
#include "world/Scene.h"
#include "math/Vector.h"
#include "ai/AIStatus.h"
#include "anim/AnimObjectFactory.h"
#include "core/Main.h"
#include "render/RenderList.h"
#include "render/Stickers.h"
#include "anim/AnimObject.h"
#include "render/LevelLight.h"
#include "core/GameLoop.h"
#include "frontline/editor.h"
#include "frontline/hooks.h"
#include "weapons/IronSights.h"
#include "frontline/limits.h"
#include "frontline/overlay.h"

extern BPDHeader* g_pBPDHeader;  // propdat.cpp

namespace {

// The scene's camera as it was before the editor moved it.
struct Saved {
    bool active;
    CCamera* camera;
    CMatrix localToWorld, worldToCamera, worldToClip;
    CFrustum frustum;
    float extents[4];
} g_saved;

NativeEditorFrame* g_frame;  // being filled this frame, or NULL

void CopyName(char* out, const char* name) {
    int i = 0;
    if (name != NULL) {
        for (; i < NATIVE_EDITOR_NAME - 1 && name[i] != 0; i++) {
            out[i] = name[i];
        }
    }
    out[i] = 0;
}

int TriggerIndex(const TriggerObject_struct* trigger) {
    if (trigger == NULL || trigger < g_pTriggerObjects || trigger >= g_pTriggerObjects + g_pNumTriggers) {
        return -1;
    }
    return (int)(trigger - g_pTriggerObjects);
}

// A record's script, if it still is the record's (script objects are pooled,
// and a destroyed one may be reused by another).
const BSObject* LiveScript(const TriggerObject_struct* trigger) {
    const BSObject* obj = trigger->m_object;
    if (obj == NULL || obj->m_uniqueID == -1 || obj->m_trigger != trigger || obj->m_class == NULL) {
        return NULL;
    }
    return obj;
}

void FillPlaced(NativeEditorFrame* f) {
    int n = 0;
    for (int i = 0; i < g_pNumTriggers && n < NATIVE_EDITOR_MAX_PLACED; i++) {
        const TriggerObject_struct* trigger = &g_pTriggerObjects[i];
        const TriggerObjectData_struct* data = trigger->m_data;
        if (data == NULL) {
            continue;
        }
        const u8* bytes = (const u8*)data;
        NativeEditorPlaced& p = f->placed[n++];
        p.index = i;
        p.type = data->m_type;
        p.classCRC = *(const u32*)bytes;
        p.size = (int)*(const u32*)(bytes + 4);
        p.kind = p.type != 0 && p.size >= 0x70 ? (u32)data->field_0x48 : 0;
        p.team = p.type != 0 && p.size >= 0x70 ? data->m_team : 0;
        memcpy(p.position, data->m_position, sizeof(p.position));
        memcpy(p.orientation, data->m_orientation, sizeof(p.orientation));
        p.script[0] = 0;
        if (p.type != 0 && p.size >= 0x70) {
            const char* name = ADDR_TO_PTR(const char, *(const u32*)(bytes + 0x40));
            CopyName(p.script, name);
        }
        const BSObject* obj = LiveScript(trigger);
        p.scriptState = obj != NULL && obj->m_class->m_numThreads > 0 ? obj->m_threads[0].m_state : -1;
        p.clone = NativeOverlayCloneOrdinal(i);
    }
    f->numPlaced = n;
}

void AddLive(NativeEditorFrame* f, BSGO_Basic* list, int kind) {
    for (BSGO_Basic* go = list; go != NULL && f->numLive < NATIVE_EDITOR_MAX_LIVE; go = go->m_pNext) {
        ISceneNode* node = go->GetSceneNode();
        if (node == NULL) {
            continue;
        }
        NativeEditorLive& l = f->live[f->numLive++];
        memset(&l, 0, sizeof(l));
        l.kind = kind;
        CVector3 pos;
        node->GetPosition(pos);
        l.position[0] = pos.x;
        l.position[1] = pos.y;
        l.position[2] = pos.z;
        l.health = BSGO_SCRIPT_DATA(go)[0];
        l.alive = 1;
        l.moveMode = -1;
        l.trigger = -1;
        l.team = -1;
        const BSObject* obj = go->m_object;
        if (obj != NULL && obj->m_uniqueID != -1 && obj->m_class != NULL) {
            CopyName(l.script, obj->m_class->m_name);
            l.numThreads = obj->m_class->m_numThreads;
            for (int t = 0; t < l.numThreads && t < NATIVE_EDITOR_MAX_THREADS; t++) {
                l.threadStates[t] = obj->m_threads[t].m_state;
            }
            l.trigger = TriggerIndex(obj->m_trigger);
            if (l.trigger >= 0 && obj->m_trigger->m_data != NULL) {
                l.team = obj->m_trigger->m_data->m_team;
            }
        }
        if (kind == NATIVE_EDITOR_LIVE_SOLDIER) {
            CAIDoodad* doodad = node->GetAIDoodad();
            CAIObject* ai = doodad != NULL && doodad->m_pFilter != NULL ? doodad->m_pFilter->m_pAIObject : NULL;
            if (ai != NULL) {
                l.alive = ai->m_status.m_vars[AISTATUS_HEALTH] > 0 && ai->m_status.m_vars[AISTATUS_DEAD] == 0;
                l.moveMode = (int)ai->m_moveMode;
                if (ai->m_pTarget != NULL) {
                    l.hasTarget = 1;
                    l.targetPosition[0] = ai->m_pTarget->m_position.field_0x0;
                    l.targetPosition[1] = ai->m_pTarget->m_position.field_0x4;
                    l.targetPosition[2] = ai->m_pTarget->m_position.field_0x8;
                }
            }
        }
    }
}

void FillSelected(NativeEditorFrame* f) {
    f->selected = -1;
    f->selectedRank = NATIVE_RANK_NONE;
    f->selectedBody[0] = f->selectedUniform[0] = 0;
    f->selectedLookMission = f->selectedLookStage = 0;
    f->selectedSize = 0;
    int index = NativeEditorSelected();
    if (index < 0 || index >= g_pNumTriggers || g_pTriggerObjects[index].m_data == NULL) {
        return;
    }
    const u8* bytes = (const u8*)g_pTriggerObjects[index].m_data;
    int size = (int)*(const u32*)(bytes + 4);
    if (size > NATIVE_EDITOR_RECORD_BYTES) {
        size = NATIVE_EDITOR_RECORD_BYTES;
    }
    memcpy(f->selectedBytes, bytes, size);
    f->selected = index;
    f->selectedRank = NativeRankOfRecord(index);
    NativeStickerWearer wearer;
    if (stickers::WearerOf(index, &wearer)) {
        snprintf(f->selectedBody, sizeof(f->selectedBody), "%s", wearer.body);
        snprintf(f->selectedUniform, sizeof(f->selectedUniform), "%s", wearer.uniform != NULL ? wearer.uniform : "");
        f->selectedLookMission = wearer.mission;
        f->selectedLookStage = wearer.stage;
    }
    f->selectedSize = size;
}

void FillLimits(NativeEditorFrame* f) {
    int first = g_pNumTriggers;
    for (int i = 0; i < g_pNumTriggers; i++) {
        if (NativeOverlayCloneOrdinal(i) >= 0) {
            first = i;
            break;
        }
    }
    f->discRecords = first;
    f->maxRecords = MAX_TRIGGERS;
    f->activeSoldiers = g_numActiveSoldiers;
    f->maxActiveSoldiers = g_maxActiveSoldiers;
    f->levelMaxActiveSoldiers = NativeLevelMaxActiveSoldiers();
    f->actorsUsed = NativeActorPoolUse(&f->actorsCapacity);
    f->scriptObjectsUsed = NativeScriptObjectUse(&f->scriptObjectsCapacity);
    for (int p = 0; p < 3; p++) {
        f->scriptPoolUsed[p] = NativeScriptPoolUse(p, &f->scriptPoolCapacity[p]);
    }
    int free = 0;
    for (CAnimObject* o = g_AnimObjFactory.m_pFree; o != NULL && free < 100000; o = o->m_pNextFree) {
        free++;
    }
    f->factoryFree = free;
    f->factorySlots = (int)g_AnimObjFactory.m_numSlots;
    f->renderListPeak = (int)theRenderList.m_maxUsed;
    f->renderListCapacity = (int)theRenderList.m_capacity * 0x10;
    f->animLightsUsed = NativeAnimLightUse(&f->animLightsCapacity);
}

// The level's own lighting and its light volumes.
void FillLighting(NativeEditorFrame* f) {
    NativeLevelOwnLighting(&f->levelLighting);
    f->numVolumes = 0;
    if (g_pLightVolumes == NULL || g_pBPDHeader == NULL) {
        return;
    }
    const int count = g_pBPDHeader->m_numLightVolumes;
    for (int v = 0; v < count && f->numVolumes < NATIVE_EDITOR_MAX_VOLUMES; v++) {
        const BPDLightVolume& volume = g_pLightVolumes[v];
        NativeEditorVolume& out = f->volumes[f->numVolumes++];
        memcpy(out.box, volume.unk_0x0, sizeof(out.box));
        out.numLights = volume.numLights;
        out.priority = volume.priority;
        memset(out.ambient, 0, sizeof(out.ambient));
        memset(out.light, 0, sizeof(out.light));
        bool haveLight = false;
        for (int l = 0; l < volume.numLights; l++) {
            const BPDLight& light = volume.lights[l];
            float* to = light.type == BPD_LIGHT_AMBIENT ? out.ambient : haveLight ? NULL : out.light;
            if (to == NULL) {
                continue;
            }
            haveLight = haveLight || to == out.light;
            for (int c = 0; c < 3; c++) {
                to[c] = light.color[c] * light.intensity;
            }
        }
    }
}

void CameraRows(const CCamera* camera, float rows[3][3], float position[3]) {
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) {
            rows[r][c] = camera->m_localToWorld.m[r][c];
        }
        position[r] = camera->m_localToWorld.m[3][r];
    }
}

}  // namespace

extern "C" void NativeEditorBeginDraw(void) {
    g_saved.active = false;
    g_frame = NativeEditorBeginFrame();
    CCamera* camera = g_scene.m_camera;
    if (camera == NULL) {
        return;
    }
    NativeLevelLighting lighting;
    if (NativeEditorTakeLighting(&lighting)) {
        NativeApplyLevelLightingNow(&lighting);
    }
    NativeEditorSights sights;
    if (NativeEditorTakeSights(&sights)) {
        NativeSightsTakeEditor(&sights);
    }
    // The Speech window's audition, and what became of the last one.
    static char s_speechStatus[128];
    NativeEditorAudition audition;
    if (NativeEditorTakeAudition(&audition)) {
        frontline::speech::Audition(audition.mission, audition.stage, audition.bank, audition.patch,
                                    audition.stop != 0, s_speechStatus, sizeof(s_speechStatus));
    }
    if (g_frame != NULL) {
        memcpy(g_frame->speechStatus, s_speechStatus, sizeof(s_speechStatus));
        CameraRows(camera, g_frame->gameRows, g_frame->gamePosition);
        camera->m_worldToCamera.GetGAMECUBEMatrix34(g_frame->gameView);
    }
    float rows[3][3], position[3];
    if (worldtour::Camera(rows, position) || NativeEditorCamera(rows, position)) {
        g_saved.active = true;
        g_saved.camera = camera;
        g_saved.localToWorld = camera->m_localToWorld;
        g_saved.worldToCamera = camera->m_worldToCamera;
        g_saved.worldToClip = camera->m_worldToClip;
        g_saved.frustum = camera->m_frustum;
        CSceneExtentNode* extents[4] = {camera->m_extentMinX, camera->m_extentMinY, camera->m_extentMaxX,
                                        camera->m_extentMaxY};
        for (int i = 0; i < 4; i++) {
            g_saved.extents[i] = extents[i] != NULL ? extents[i]->m_value : 0.0f;
        }
        camera->SetBasis(CVector3(rows[0][0], rows[0][1], rows[0][2]), CVector3(rows[1][0], rows[1][1], rows[1][2]),
                         CVector3(rows[2][0], rows[2][1], rows[2][2]));
        camera->SetPosition(CVector3(position[0], position[1], position[2]));
        // As AttemptUpdate would, without touching the projection.
        camera->UpdateWorldToCamera();
        camera->m_worldToClip.Multiply(camera->m_worldToCamera, camera->m_projection);
        if (!g_bInMultiplayerMode) {
            float values[4] = {position[0], position[1], position[0], position[1]};
            for (int i = 0; i < 4; i++) {
                if (extents[i] != NULL) {
                    extents[i]->m_value = values[i];
                }
            }
        }
    }
    effectstour::Step(camera, NativeEditorFrozen() != 0);
    if (g_frame != NULL) {
        camera->m_worldToCamera.GetGAMECUBEMatrix34(g_frame->view);
        g_frame->projX = camera->m_projection.m[0][0];
        g_frame->projY = camera->m_projection.m[1][1];
        crates::EditorChanged();
        const CMatrix& at = camera->m_localToWorld;
        g_frame->aimed = !g_bInMultiplayerMode && g_scene.m_world != NULL &&
                         crates::Aimed(*(const CVector3*)at.m[3], *(const CVector3*)at.m[1], g_frame->aimAt,
                                       &g_frame->aimYaw);
    }
}

extern "C" void NativeEditorEndDraw(int frozen) {
    if (g_saved.active) {
        CCamera* camera = g_saved.camera;
        camera->m_localToWorld = g_saved.localToWorld;
        camera->m_worldToCamera = g_saved.worldToCamera;
        camera->m_worldToClip = g_saved.worldToClip;
        camera->m_frustum = g_saved.frustum;
        camera->m_worldToCameraValid = true;
        camera->m_frustumValid = true;
        CSceneExtentNode* extents[4] = {camera->m_extentMinX, camera->m_extentMinY, camera->m_extentMaxX,
                                        camera->m_extentMaxY};
        if (!g_bInMultiplayerMode) {
            for (int i = 0; i < 4; i++) {
                if (extents[i] != NULL) {
                    extents[i]->m_value = g_saved.extents[i];
                }
            }
        }
        g_saved.active = false;
    }
    NativeEditorFrame* f = g_frame;
    g_frame = NULL;
    if (f == NULL) {
        return;
    }
    f->mission = g_Shell.Get_currentMission();
    f->stage = g_Shell.Get_currentStage();
    f->difficulty = g_Shell.Get_currentDifficulty();
    f->frozen = frozen;
    FillLimits(f);
    FillLighting(f);
    FillSelected(f);
    FillPlaced(f);
    f->numLive = 0;
    AddLive(f, g_pGermanList, NATIVE_EDITOR_LIVE_SOLDIER);
    AddLive(f, g_pTankList, NATIVE_EDITOR_LIVE_TANK);
    AddLive(f, g_pBoxList, NATIVE_EDITOR_LIVE_BOX);
    NativeSightsFillEditor(&f->sights);
    NativeSquadFillEditor(f);
    NativeEditorPublish();
}
