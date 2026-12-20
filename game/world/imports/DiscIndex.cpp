// Every stage's level.viv: found by probing data/<m>/<m>_<s>/level.viv, its
// header read with FILE_loadbigheader (as TLT_Init reads comp.viv's), and one
// entry read straight from the archive at the offset its header gives.

#include "world/imports/DiscIndex.h"

#include <stdio.h>

#include "types.h"
#include "ea/real.h"

namespace frontline {
namespace imports {
namespace {

enum {
    kMaxStages = 40,
    kMaxMission = 9,  // folders 1-7 on the disc; probed a little past them
    kMaxStage = 9,
    kSyncPriority = 100,  // the sync file helpers' (hlsfile.cpp)
};

struct Stage {
    int mission, stage;
    void* header;  // FILE_loadbigheader's (the game's heap; a reboot clears it)
};

Stage g_stages[kMaxStages];
int g_numStages = -1;  // -1: not probed yet this boot

void Path(const Stage& s, char* out, int size) {
    snprintf(out, size, "data/%d/%d_%d/level.viv", s.mission, s.mission, s.stage);
}

void Probe() {
    if (g_numStages >= 0) {
        return;
    }
    g_numStages = 0;
    for (int m = 1; m <= kMaxMission; m++) {
        for (int s = 1; s <= kMaxStage && g_numStages < kMaxStages; s++) {
            Stage st = {m, s, NULL};
            char path[64];
            Path(st, path, sizeof(path));
            if (FILE_sizez(path) <= 0) {
                continue;
            }
            st.header = FILE_loadbigheader(path, 0x400);
            if (st.header != NULL) {
                g_stages[g_numStages++] = st;
            }
        }
    }
}

bool Locate(const Stage& s, const char* name, int* offset, int* size) {
    return s.header != NULL && BIG_locateentryz(s.header, name, 0, offset, size) != 0;
}

struct ReadArgs {
    const char* path;
    int offset;
    int size;
    void* buffer;
};

// As loadfileatom (hlsfile.cpp): runs as a FILESYS_atomic block, its own
// operations one priority better.
int ReadAtom(int priority, void* data) {
    ReadArgs* a = (ReadArgs*)data;
    int file;
    if (!(u8)FILESYS_opensync(a->path, 1, priority, &file)) {
        return 0;
    }
    int n = FILESYS_readsync(file, a->offset, a->buffer, a->size, priority - 1);
    FILESYS_closesync(file, priority - 1);
    return n == a->size;
}

}  // namespace

int FindOnDisc(const char* name, int preferMission, int preferStage, int* offset, int* size) {
    Probe();
    for (int i = 0; i < g_numStages; i++) {
        if (g_stages[i].mission == preferMission && g_stages[i].stage == preferStage &&
            Locate(g_stages[i], name, offset, size)) {
            return i;
        }
    }
    for (int i = 0; i < g_numStages; i++) {
        if (Locate(g_stages[i], name, offset, size)) {
            return i;
        }
    }
    return -1;
}

void DiscStage(int index, int* mission, int* stage) {
    *mission = g_stages[index].mission;
    *stage = g_stages[index].stage;
}

void* ReadFromStage(int index, int offset, int size, const char* name) {
    char path[64];
    Path(g_stages[index], path, sizeof(path));
    void* buffer = MEM_allocalign(name, size, 64, 0, 0x400);
    if (buffer == NULL) {
        return NULL;
    }
    ReadArgs args = {path, offset, size, buffer};
    if (!FILESYS_atomic(ReadAtom, 0, kSyncPriority, &args)) {
        MEM_free(buffer);
        return NULL;
    }
    return buffer;
}

}  // namespace imports
}  // namespace frontline
