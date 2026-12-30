// Applies a stage's level overlay to its placed objects (frontline/overlay.h).
//
// LoadPropertyData calls it right after PatchUpAllPropertyData: the records
// are in native byte order with their offsets turned into pointers, and no
// script, particle system or light has been made from them yet. A restart
// (death) reuses the patched records, edits included, so it runs once a load.
//
// Each edit is checked against the record it was made for (index, class CRC,
// position) and skipped if they differ, so an overlay made for other data
// never writes into the wrong object. Writes into a record's pointers are
// refused.
//
// Clones come first: each is a copy of its source record as the disc has it
// (before the source's own edits), in memory of its own, appended to
// g_pTriggerObjects. The copy's pointers (script name, groups, message lists)
// still point into the source, which stays loaded, so a clone has its
// source's script and groups: it appears when its source would. Clones are in
// no leaf of the property BSP tree, so they get no proximity events (fine for
// soldiers and pickups; a volume trigger's copy wouldn't fire).
//
// Lighting (day/night, the overlay's "level" block) goes into the level's
// settings resource before LoadLevelSettings reads it (NativeApplyLevelSettings),
// and its light volume tint into the light volumes here, once a load. A
// "light" edit gives an animated light one steady color and intensity, in
// memory of its own (a clone's would otherwise be its source's), and drops its
// script so it's lit from the start, always.

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "core/Main.h"
#include "render/Screen.h"
#include "ui/ShellMenu.h"
#include "render/LevelLight.h"
#include "script/ScriptTypes.h"
#include "render/Light.h"
#include "world/PropertyData.h"
#include "world/LevelFile.h"
#include "frontline/hooks.h"
#include "frontline/limits.h"
#include "frontline/overlay.h"

extern BPDHeader* g_pBPDHeader;  // propdat.cpp

namespace {

// The overlay clone each appended record is (NativeOverlayCloneOrdinal).
int g_firstClone = -1;
int g_cloneOrdinals[NATIVE_MAX_TRIGGERS];

// Record words that hold pointers once patched (PatchUpCore, and the
// particle's and light's own), by type; writing them would break the game.
bool IsPointerWord(int type, int offset) {
    static const int kCore[] = {0x40, 0x44, 0x4C, 0x54, 0x58, 0x5C, 0x60, 0x64, 0x68, 0x6C};
    for (int i = 0; i < (int)(sizeof(kCore) / sizeof(kCore[0])); i++) {
        if (offset == kCore[i]) {
            return true;
        }
    }
    return (type == 9 && offset == 0xEC) || (type == 14 && (offset == 0x74 || offset == 0x78));
}

bool SetAllowed(int type, int size, const NativeOverlaySet& s) {
    if (s.width != 1 && s.width != 2 && s.width != 4) {
        return false;
    }
    if (s.offset < 0x2C || s.offset % s.width != 0 || s.offset + s.width > size) {
        return false;  // the header (class, size, type, placement) has its own edits
    }
    for (int word = s.offset & ~3; word < s.offset + s.width; word += 4) {
        if (IsPointerWord(type, word)) {
            return false;
        }
    }
    return true;
}

}  // namespace

namespace {

// Whether `e` was made for record e.record as it is now; logs why not.
bool Matches(int mission, int stage, const NativeOverlayEdit& e, int numRecords) {
    if (e.record < 0 || e.record >= numRecords || g_pTriggerObjects[e.record].m_data == NULL) {
        fprintf(stderr, "frontline: overlay %d_%d: record %d isn't in this stage; skipped\n", mission, stage,
                e.record);
        return false;
    }
    TriggerObjectData_struct* data = g_pTriggerObjects[e.record].m_data;
    u32 classCRC = *(u32*)data;
    float dx = data->m_position[0] - e.at[0], dy = data->m_position[1] - e.at[1], dz = data->m_position[2] - e.at[2];
    if (classCRC != e.classCRC || fabsf(dx) > 0.01f || fabsf(dy) > 0.01f || fabsf(dz) > 0.01f) {
        fprintf(stderr,
                "frontline: overlay %d_%d: record %d is class %08X at (%.2f %.2f %.2f), not the %08X at "
                "(%.2f %.2f %.2f) the %s was made for; skipped\n",
                mission, stage, e.record, classCRC, data->m_position[0], data->m_position[1], data->m_position[2],
                e.classCRC, e.at[0], e.at[1], e.at[2], (e.flags & NATIVE_OVERLAY_CLONE) ? "clone" : "edit");
        return false;
    }
    return true;
}

void WriteSets(int mission, int stage, int record, u8* bytes, int type, int size, const NativeOverlayEdit& e) {
    for (int s = 0; s < e.numSets && s < NATIVE_OVERLAY_MAX_SETS; s++) {
        const NativeOverlaySet& set = e.sets[s];
        if (type == 0 || size < 0x70 || !SetAllowed(type, size, set)) {
            fprintf(stderr, "frontline: overlay %d_%d: record %d: can't write %d bytes at %#x; skipped\n", mission,
                    stage, record, set.width, set.offset);
            continue;
        }
        if (set.width == 1) {
            bytes[set.offset] = (u8)set.value;
        } else if (set.width == 2) {
            u16 v = (u16)set.value;
            memcpy(bytes + set.offset, &v, 2);
        } else {
            u32 v = set.value;
            memcpy(bytes + set.offset, &v, 4);
        }
    }
}

// A "light" edit: the animated light's color and intensity, one frame
// looping (so it's created at load and stays lit).
void WriteLight(int mission, int stage, int record, u8* bytes, int type, int size, const NativeOverlayEdit& e) {
    if (!(e.flags & NATIVE_OVERLAY_LIGHT)) {
        return;
    }
    if (type != 14 || size < (int)sizeof(MOH_animatedLight_Struct)) {
        fprintf(stderr, "frontline: overlay %d_%d: record %d isn't an animated light; its light skipped\n", mission,
                stage, record);
        return;
    }
    MOH_animatedLight_Struct* light = (MOH_animatedLight_Struct*)bytes;
    u8* frame = new u8[8];  // rgba, then the intensity
    for (int c = 0; c < 3; c++) {
        int v = e.lightColor[c];
        frame[c] = (u8)(v < 0 ? 0 : v > 255 ? 255 : v);
    }
    frame[3] = 0xFF;
    memcpy(frame + 4, &e.lightIntensity, 4);
    light->mode = ANIMLIGHT_LOOP;
    light->numFrames = 1;
    // No script: a scripted light (StartLight) is made only when it's switched
    // on (message 0x34); without one LoadPropertyData makes it at load, lit.
    memset(bytes + 0x40, 0, 4);
    light->colors = (AnimLightColor*)frame;
    light->intensities = (f32*)(frame + 4);
}

float Clamp(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

// Times every light volume's light colors (indoor lighting), once a load.
void TintLightVolumes(int mission, int stage, const NativeLevelLighting& lighting) {
    // (g_pLightVolumes is set just after the overlay is applied.)
    if (!(lighting.flags & NATIVE_LEVEL_VOLUME_TINT) || g_pBPDHeader == NULL || g_pBPDHeader->m_lightVolumes == NULL) {
        return;
    }
    const int count = g_pBPDHeader->m_numLightVolumes;
    for (int v = 0; v < count; v++) {
        BPDLightVolume& volume = g_pBPDHeader->m_lightVolumes[v];
        for (int l = 0; l < volume.numLights; l++) {
            BPDLight& light = volume.lights[l];
            // As bright as 8 bits hold it, once times its intensity: over that it would come
            // round to dark again. (Props take the ambient twice.)
            const float most = (light.type == BPD_LIGHT_AMBIENT ? 0.5f : 1.0f) / fmaxf(light.intensity, 0.01f);
            for (int c = 0; c < 3; c++) {
                const float tinted = light.color[c] * Clamp(lighting.volumeTint[c], 0.0f, 4.0f);
                light.color[c] = tinted < most ? tinted : fmaxf(light.color[c], most);
            }
        }
    }
    fprintf(stderr, "frontline: overlay %d_%d: %d light volume(s) tinted (%.2f %.2f %.2f)\n", mission, stage, count,
            lighting.volumeTint[0], lighting.volumeTint[1], lighting.volumeTint[2]);
}

// The settings resource's fields (mainloop.cpp's LS_*).
enum {
    kFogColor = 18,
    kFogStart = 21,
    kFogEnd = 22,
    kClearColor = 23,
    kAmbientColor = 29,
    kAmbientIntensity = 32,
    kLight1 = 33,  // dir[3], color[3], intensity; then 40, 47
    kNumFieldsUsed = 54,
};

void SetInt(LevelFileContentsStruct_* settings, int field, int value) {
    settings->fields[field].kind = 1;
    settings->fields[field].value = value;
}

void SetFloat(LevelFileContentsStruct_* settings, int field, float value) {
    settings->fields[field].kind = 2;
    memcpy(&settings->fields[field].value, &value, 4);
}

void SetColor3(LevelFileContentsStruct_* settings, int field, const int* rgb) {
    for (int c = 0; c < 3; c++) {
        SetInt(settings, field + c, rgb[c] < 0 ? 0 : rgb[c] > 255 ? 255 : rgb[c]);
    }
}

// The settings resource's fields as the disc has them, kept the first time a
// stage's resource is seen (a restart reuses the patched resource), so a
// lighting part turned off goes back to the level's own.
struct Pristine {
    bool valid;
    LevelFileContentsStruct_* settings;
    int mission, stage;
    TLTResourceField fields[kNumFieldsUsed];
} g_pristine;

void KeepPristine(LevelFileContentsStruct_* settings) {
    const int mission = g_Shell.Get_currentMission();
    const int stage = g_Shell.Get_currentStage();
    if (settings == NULL || settings->numFields < kNumFieldsUsed) {
        return;
    }
    if (g_pristine.valid && g_pristine.settings == settings && g_pristine.mission == mission &&
        g_pristine.stage == stage) {
        return;
    }
    g_pristine.valid = true;
    g_pristine.settings = settings;
    g_pristine.mission = mission;
    g_pristine.stage = stage;
    memcpy(g_pristine.fields, settings->fields, sizeof(g_pristine.fields));
}

void RestorePristine(LevelFileContentsStruct_* settings) {
    if (g_pristine.valid && g_pristine.settings == settings) {
        memcpy(settings->fields, g_pristine.fields, sizeof(g_pristine.fields));
    }
}

// Writes `lighting` into the settings resource; false if there's nothing to write.
bool WriteSettings(LevelFileContentsStruct_* settings, const NativeLevelLighting& lighting) {
    if (settings == NULL || settings->numFields < kNumFieldsUsed) {
        return false;
    }
    const int f = lighting.flags;
    if (f & NATIVE_LEVEL_FOG) {
        SetColor3(settings, kFogColor, lighting.fogColor);
        SetFloat(settings, kFogStart, lighting.fogStart);
        SetFloat(settings, kFogEnd, lighting.fogEnd);
    }
    if (f & NATIVE_LEVEL_CLEAR) {
        SetColor3(settings, kClearColor, lighting.clearColor);
    }
    if (f & NATIVE_LEVEL_AMBIENT) {
        SetColor3(settings, kAmbientColor, lighting.ambientColor);
        SetFloat(settings, kAmbientIntensity, lighting.ambientIntensity);
    }
    for (int i = 0; i < 3; i++) {
        if (f & (NATIVE_LEVEL_LIGHT1 << i)) {
            const int field = kLight1 + 7 * i;
            for (int k = 0; k < 3; k++) {
                SetFloat(settings, field + k, lighting.lightDir[i][k]);
            }
            SetColor3(settings, field + 3, lighting.lightColor[i]);
            SetFloat(settings, field + 6, lighting.lightIntensity[i]);
        }
    }
    return true;
}

float FieldF(LevelFileContentsStruct_* settings, int field) {
    float v;
    memcpy(&v, &settings->fields[field].value, 4);
    return v;
}

CColor FieldColor(LevelFileContentsStruct_* settings, int field) {
    CColor color(0, 0, 0, 0x80);
    color.r = settings->fields[field].value;
    color.g = settings->fields[field + 1].value;
    color.b = settings->fields[field + 2].value;
    return color;
}

}  // namespace

extern "C" void NativeApplyLevelSettings(LevelFileContentsStruct_* settings) {
    const int mission = g_Shell.Get_currentMission();
    const int stage = g_Shell.Get_currentStage();
    NativeLevelLighting lighting;
    memset(&lighting, 0, sizeof(lighting));
    NativeLevelLightingFor(mission, stage, &lighting);  // (also sets the renderer's tints)
    KeepPristine(settings);
    RestorePristine(settings);
    if (lighting.flags != 0 && WriteSettings(settings, lighting)) {
        fprintf(stderr, "frontline: overlay %d_%d: level lighting applied (flags %#x)\n", mission, stage,
                lighting.flags);
    }
}

extern "C" void NativeApplyLevelLightingNow(const NativeLevelLighting* lighting) {
    LevelFileContentsStruct_* settings = TLT_FindNextResourceByType((TLTResourceID)0xD, NULL);
    if (lighting == NULL || settings == NULL) {
        return;
    }
    KeepPristine(settings);
    RestorePristine(settings);
    if (!WriteSettings(settings, *lighting)) {
        return;
    }
    // As LoadLevelSettings does (mainloop.cpp), from the fields.
    CColor fog = FieldColor(settings, kFogColor);
    SetFog(fog, FieldF(settings, kFogStart), FieldF(settings, kFogEnd));
    g_screen.SetClearColor(FieldColor(settings, kClearColor));
    CVector3 up(0.0f, 0.0f, 1.0f);
    CLight::SetDefaultLight((CLight::EDefaultLights)0, up, FieldColor(settings, kAmbientColor),
                            FieldF(settings, kAmbientIntensity));
    for (int i = 0; i < 3; i++) {
        const int field = kLight1 + 7 * i;
        CVector3 dir(FieldF(settings, field), FieldF(settings, field + 1), FieldF(settings, field + 2));
        CLight::SetDefaultLight((CLight::EDefaultLights)(i + 1), dir, FieldColor(settings, field + 3),
                                FieldF(settings, field + 6));
    }
}

extern "C" void NativeRelitFog(int rgb[3], float* start, float* end) {
    LevelFileContentsStruct_* settings = TLT_FindNextResourceByType((TLTResourceID)0xD, NULL);
    if (settings == NULL || !g_pristine.valid || g_pristine.settings != settings ||
        NativeTimeOfDay() == NATIVE_TIME_ORIGINAL) {
        return;
    }
    const auto field = [](const TLTResourceField* f, int i) {
        float v;
        memcpy(&v, &f[i].value, 4);
        return v;
    };
    const TLTResourceField *own = g_pristine.fields, *now = settings->fields;
    for (int c = 0; c < 3; c++) {
        const float was = own[kFogColor + c].value > 1 ? own[kFogColor + c].value : 1.0f;
        rgb[c] = (int)Clamp(rgb[c] * now[kFogColor + c].value / was, 0.0f, 255.0f);
    }
    const float ownEnd = field(own, kFogEnd);
    const float farther = ownEnd > 0.0f ? field(now, kFogEnd) / ownEnd : 1.0f;
    *start *= farther;
    *end *= farther;
}

extern "C" int NativeLevelOwnLighting(NativeLevelLighting* out) {
    memset(out, 0, sizeof(*out));
    if (!g_pristine.valid) {
        return 0;
    }
    const TLTResourceField* f = g_pristine.fields;
    auto fl = [&](int i) {
        float v;
        memcpy(&v, &f[i].value, 4);
        return v;
    };
    for (int c = 0; c < 3; c++) {
        out->fogColor[c] = f[kFogColor + c].value;
        out->clearColor[c] = f[kClearColor + c].value;
        out->ambientColor[c] = f[kAmbientColor + c].value;
        out->volumeTint[c] = 1.0f;
    }
    out->fogStart = fl(kFogStart);
    out->fogEnd = fl(kFogEnd);
    out->ambientIntensity = fl(kAmbientIntensity);
    for (int i = 0; i < 3; i++) {
        const int field = kLight1 + 7 * i;
        for (int k = 0; k < 3; k++) {
            out->lightDir[i][k] = fl(field + k);
            out->lightColor[i][k] = f[field + 3 + k].value;
        }
        out->lightIntensity[i] = fl(field + 6);
    }
    out->flags = NATIVE_LEVEL_FOG | NATIVE_LEVEL_CLEAR | NATIVE_LEVEL_AMBIENT | (NATIVE_LEVEL_LIGHT1 * 7);
    return 1;
}

extern "C" int NativeOverlayCloneOrdinal(int record) {
    if (g_firstClone < 0 || record < g_firstClone || record >= g_pNumTriggers) {
        return -1;
    }
    return g_cloneOrdinals[record - g_firstClone];
}

extern "C" void NativeApplyLevelOverlay(void) {
    const int mission = g_Shell.Get_currentMission();
    const int stage = g_Shell.Get_currentStage();
    const NativeOverlayEdit* edits = NULL;
    const int count = NativeLevelOverlay(mission, stage, &edits);
    const int discRecords = g_pNumTriggers;
    int applied = 0, skipped = 0, cloned = 0, ordinal = 0;
    g_firstClone = discRecords;

    // The clones, from the records as the disc has them.
    for (int i = 0; i < count; i++) {
        const NativeOverlayEdit& e = edits[i];
        if (!(e.flags & NATIVE_OVERLAY_CLONE)) {
            continue;
        }
        const int thisOrdinal = ordinal++;
        if ((e.flags & NATIVE_OVERLAY_DELETE) || !Matches(mission, stage, e, discRecords)) {
            skipped += (e.flags & NATIVE_OVERLAY_DELETE) ? 0 : 1;
            continue;
        }
        if (g_pNumTriggers >= MAX_TRIGGERS) {
            fprintf(stderr, "frontline: overlay %d_%d: no room for more than %d records; clone skipped\n", mission,
                    stage, MAX_TRIGGERS);
            skipped++;
            continue;
        }
        const u8* source = (const u8*)g_pTriggerObjects[e.record].m_data;
        const int size = (int)*(const u32*)(source + 4);
        const int type = ((const TriggerObjectData_struct*)source)->m_type;
        if (type == 0 || size < 0x70) {
            fprintf(stderr, "frontline: overlay %d_%d: record %d (type %d) can't be cloned; skipped\n", mission,
                    stage, e.record, type);
            skipped++;
            continue;
        }
        u8* copy = new u8[size];
        memcpy(copy, source, size);
        TriggerObjectData_struct* data = (TriggerObjectData_struct*)copy;
        WriteSets(mission, stage, g_pNumTriggers, copy, type, size, e);
        WriteLight(mission, stage, g_pNumTriggers, copy, type, size, e);
        if (e.flags & NATIVE_OVERLAY_MOVE) {
            memcpy(data->m_position, e.position, sizeof(data->m_position));
            memcpy(data->m_orientation, e.orientation, sizeof(data->m_orientation));
        }
        TriggerObject_struct* trigger = &g_pTriggerObjects[g_pNumTriggers];
        trigger->m_flags = 0;
        trigger->m_data = data;
        trigger->m_object = NULL;
        g_cloneOrdinals[g_pNumTriggers - g_firstClone] = thisOrdinal;
        g_pNumTriggers++;
        cloned++;
    }

    // The edits to the disc's records.
    for (int i = 0; i < count; i++) {
        const NativeOverlayEdit& e = edits[i];
        if (e.flags & NATIVE_OVERLAY_CLONE) {
            continue;
        }
        if (!Matches(mission, stage, e, discRecords)) {
            skipped++;
            continue;
        }
        TriggerObjectData_struct* data = g_pTriggerObjects[e.record].m_data;
        u8* bytes = (u8*)data;
        int size = (int)*(u32*)(bytes + 4);
        const int type = data->m_type;
        WriteSets(mission, stage, e.record, bytes, type, size, e);
        WriteLight(mission, stage, e.record, bytes, type, size, e);
        if (e.flags & NATIVE_OVERLAY_MOVE) {
            memcpy(data->m_position, e.position, sizeof(data->m_position));
            memcpy(data->m_orientation, e.orientation, sizeof(data->m_orientation));
        }
        if (e.flags & NATIVE_OVERLAY_DELETE) {
            data->m_type = 0;
        }
        applied++;
    }
    if (count > 0) {
        fprintf(stderr, "frontline: overlay %d_%d: %d record(s) edited, %d cloned, %d skipped\n", mission, stage,
                applied, cloned, skipped);
    }

    NativeLevelLighting lighting;
    memset(&lighting, 0, sizeof(lighting));
    NativeLevelLightingFor(mission, stage, &lighting);
    TintLightVolumes(mission, stage, lighting);
}
