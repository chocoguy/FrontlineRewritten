// Cross-stage imports: the stage's import list, the borrow set and the
// borrowed files (see Imports.h).

#include "world/imports/Imports.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ea/real.h"
#include "frontline/overlay.h"
#include "world/imports/DiscIndex.h"
#include "world/imports/ImportsInternal.h"

namespace frontline {
namespace imports {
namespace {

enum {
    kMaxImports = 64,
    kNameLength = 64,
};

NativeImport g_imports[kMaxImports];
int g_numImports;
int g_mission, g_stage;

// A file name some import may borrow, and the stage to prefer for it.
struct Allowed {
    char name[kNameLength];
    int fromMission, fromStage;
};
Allowed g_allowed[kMaxFiles];
int g_numAllowed;

// A borrowed file: shared (mission 0, from the borrow set) or a stage's own
// copy (LoadFromStage).
struct Borrowed {
    char name[kNameLength];
    int mission, stage;
    u32 owner;  // LoadFromStage's
    void* data;
    int size;
};
Borrowed g_borrowed[kMaxFiles];
int g_numBorrowed;

// The name without directories ('\' or '/' separated) or a "device:".
const char* BaseName(const char* path) {
    const char* name = path;
    for (const char* p = path; *p != 0; p++) {
        if (*p == '\\' || *p == '/' || *p == ':') {
            name = p + 1;
        }
    }
    return name;
}

}  // namespace

void AllowFile(const char* name, int fromMission, int fromStage, const char* why) {
    for (int i = 0; i < g_numAllowed; i++) {
        if (stricmp(g_allowed[i].name, name) == 0) {
            return;
        }
    }
    if (g_numAllowed == kMaxFiles || strlen(name) >= kNameLength) {
        fprintf(stderr, "[imports] can't borrow %s (%s): too many files or too long a name\n", name, why);
        return;
    }
    Allowed& a = g_allowed[g_numAllowed++];
    strcpy(a.name, name);
    a.fromMission = fromMission;
    a.fromStage = fromStage;
    if (Tracing()) {
        fprintf(stderr, "[imports] %d_%d may borrow %s (%s)\n", g_mission, g_stage, name, why);
    }
}

int NumImports() {
    return g_numImports;
}

const NativeImport& ImportAt(int index) {
    return g_imports[index];
}

void CurrentStage(int* mission, int* stage) {
    *mission = g_mission;
    *stage = g_stage;
}

static void TraceImport(const NativeImport& im, const char* source) {
    if (Tracing()) {
        if (im.kind == NATIVE_IMPORT_SPEECH) {
            fprintf(stderr, "[imports] %d_%d imports kind %d (%s): speech bank %d from %d_%d\n", g_mission, g_stage,
                    im.kind, source, im.bank, im.fromMission, im.fromStage);
            return;
        }
        fprintf(stderr, "[imports] %d_%d imports kind %d (%s): weapon type %d, CRC %08X, alias %08X, from %d_%d\n",
                g_mission, g_stage, im.kind, source, im.weaponType, im.crc, im.alias, im.fromMission, im.fromStage);
    }
}

void AddImport(const NativeImport& import) {
    if (g_numImports == kMaxImports) {
        fprintf(stderr, "[imports] more than %d imports; kind %d CRC %08X dropped\n", (int)kMaxImports, import.kind,
                import.crc);
        return;
    }
    g_imports[g_numImports++] = import;
    TraceImport(import, "code");
}

bool Tracing() {
    static const bool on = [] {
        const char* env = getenv("FRONTLINE_IMPORT_TRACE");
        return env != NULL && strcmp(env, "0") != 0;
    }();
    return on;
}

void LevelStart(int mission, int stage, bool multiplayer) {
    g_numImports = 0;
    g_numAllowed = 0;
    g_numBorrowed = 0;
    g_mission = mission;
    g_stage = stage;
    ResetRecords();
    if (multiplayer) {
        return;
    }
    const NativeImport* list = NULL;
    int n = NativeLevelImports(mission, stage, &list);
    if (n > kMaxImports) {
        fprintf(stderr, "[imports] %d_%d lists %d imports; only the first %d are used\n", mission, stage, n,
                kMaxImports);
        n = kMaxImports;
    }
    for (int i = 0; i < n; i++) {
        g_imports[g_numImports++] = list[i];
        TraceImport(list[i], "overlay");
    }
}

void AllowWeaponFiles(int type, u32 crc, const char* model, const char* icon) {
    for (int i = 0; i < g_numImports; i++) {
        const NativeImport& im = g_imports[i];
        if (IsGun(im, type, crc)) {
            char why[48];
            if (model != NULL && model[0] != 0) {
                snprintf(why, sizeof(why), "weapon type %d's model", type);
                AllowFile(BaseName(model), im.fromMission, im.fromStage, why);
            }
            if (icon != NULL && icon[0] != 0) {
                snprintf(why, sizeof(why), "weapon type %d's icon", type);
                AllowFile(BaseName(icon), im.fromMission, im.fromStage, why);
            }
        }
    }
}

void* LoadBorrowed(const char* path, int* size) {
    const char* name = BaseName(path);
    const Allowed* allowed = NULL;
    for (int i = 0; i < g_numAllowed; i++) {
        if (stricmp(g_allowed[i].name, name) == 0) {
            allowed = &g_allowed[i];
            break;
        }
    }
    if (allowed == NULL) {
        return NULL;
    }
    for (int i = 0; i < g_numBorrowed; i++) {
        if (g_borrowed[i].mission == 0 && stricmp(g_borrowed[i].name, name) == 0) {
            if (size != NULL) {
                *size = g_borrowed[i].size;
            }
            return g_borrowed[i].data;
        }
    }
    int offset = 0;
    int bytes = 0;
    int index = FindOnDisc(name, allowed->fromMission, allowed->fromStage, &offset, &bytes);
    if (index < 0) {
        fprintf(stderr, "[imports] %s: no stage on the disc has it\n", name);
        return NULL;
    }
    int mission = 0;
    int stage = 0;
    DiscStage(index, &mission, &stage);
    if (g_numBorrowed == kMaxFiles) {
        fprintf(stderr, "[imports] %s: more than %d borrowed files; not loaded\n", name, (int)kMaxFiles);
        return NULL;
    }
    void* data = ReadFromStage(index, offset, bytes, name);
    if (data == NULL) {
        fprintf(stderr, "[imports] %s: reading it from %d_%d failed\n", name, mission, stage);
        return NULL;
    }
    Borrowed& b = g_borrowed[g_numBorrowed++];
    strcpy(b.name, allowed->name);
    b.mission = 0;
    b.stage = 0;
    b.owner = 0;
    b.data = data;
    b.size = bytes;
    if (Tracing()) {
        fprintf(stderr, "[imports] %d_%d borrowed %s from %d_%d (%d bytes)\n", g_mission, g_stage, name, mission,
                stage, bytes);
    }
    if (size != NULL) {
        *size = bytes;
    }
    return data;
}

void* LoadFromStage(const char* path, int mission, int stage, int* size, bool* alreadyLoaded, u32 owner) {
    const char* name = BaseName(path);
    *alreadyLoaded = false;
    for (int i = 0; i < g_numBorrowed; i++) {
        const Borrowed& b = g_borrowed[i];
        if (b.mission == mission && b.stage == stage && b.owner == owner && stricmp(b.name, name) == 0) {
            *alreadyLoaded = true;
            if (size != NULL) {
                *size = b.size;
            }
            return b.data;
        }
    }
    int offset = 0;
    int bytes = 0;
    int found = 0;
    int foundStage = 0;
    int index = FindOnDisc(name, mission, stage, &offset, &bytes);
    if (index >= 0) {
        DiscStage(index, &found, &foundStage);
    }
    if (index < 0 || found != mission || foundStage != stage) {
        fprintf(stderr, "[imports] %d_%d has no %s\n", mission, stage, name);
        return NULL;
    }
    if (g_numBorrowed == kMaxFiles || strlen(name) >= kNameLength) {
        fprintf(stderr, "[imports] %s: more than %d borrowed files or too long a name; not loaded\n", name,
                (int)kMaxFiles);
        return NULL;
    }
    void* data = ReadFromStage(index, offset, bytes, name);
    if (data == NULL) {
        fprintf(stderr, "[imports] %s: reading it from %d_%d failed\n", name, mission, stage);
        return NULL;
    }
    Borrowed& b = g_borrowed[g_numBorrowed++];
    strcpy(b.name, name);
    b.mission = mission;
    b.stage = stage;
    b.owner = owner;
    b.data = data;
    b.size = bytes;
    if (Tracing()) {
        fprintf(stderr, "[imports] %d_%d loaded %d_%d's own copy of %s (%d bytes)\n", g_mission, g_stage, mission,
                stage, name, bytes);
    }
    if (size != NULL) {
        *size = bytes;
    }
    return data;
}

bool OwnsFile(const void* data) {
    for (int i = 0; i < g_numBorrowed; i++) {
        if (g_borrowed[i].data == data) {
            return true;
        }
    }
    return false;
}

}  // namespace imports
}  // namespace frontline
