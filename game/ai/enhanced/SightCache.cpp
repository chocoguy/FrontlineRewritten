// Rewritten's squad AI (GP9; docs/port/squad-ai-plan.md): which path nodes can
// see which, precomputed per level.
//
// - The world: every compartment's collision database (.cdb) of the stage,
//   read whole into the game's memory as the AI's own copies. The game streams
//   compartments in and out as the player moves, so its live world holds only
//   some of them; the copies hold all, and no game code touches them.
// - The test: CCDBObject::LineBlocked, the collision tree's line test without
//   the visited marks the game's own test writes into the database, so worker
//   threads can share the copies. It's the AI's vision test against the static
//   world (see-through triangles let it pass; doors and props don't count).
// - The cache: for each node, the nodes within kRange, and whether the line
//   between them is clear at standing eye height (1.5) and at crouching (1.0).
//   Rows are sorted, both directions stored (a row is what one spot sees).
// - Building: worker pthreads (std::thread aborts at exit in the game image),
//   while the game thread waits at safe points so interrupts are delivered. It
//   runs once per stage per machine: the result is saved in the cache folder
//   (NativeCacheFolder), keyed by a hash of the stage's collision and nodes.
//
// Switches: FRONTLINE_NAV_CACHE=0 never reads or writes the disk cache;
// FRONTLINE_NAV_THREADS=<n> sets the workers (default: the CPUs less one).

#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sysctl.h>
#include <unistd.h>

#include <atomic>
#include <chrono>

#include "ai/enhanced/AIInternal.h"
#include "ea/real.h"
#include "ui/ShellMenu.h"
#include "collision/CollisionDatabase.h"
#include "collision/CDBObject.h"
#include "math/Line.h"
#include "core/Memory.h"
#include "world/LevelFile.h"
#include "frontline/hooks.h"

namespace nai {
namespace {

const int kMaxCompartments = 32;
const int kMaxWorkers = 16;
const u32 kMagic = 0x4E415631;  // "NAV1"
const u32 kVersion = 1;
const float kRange = 60.0f;
const float kStand = 1.5f;
const float kCrouch = 1.0f;

struct World {
    CCDBObject* object;
    Vec3 min, max;
};
World s_world[kMaxCompartments];
int s_numWorld;

int s_numNodes;
const Vec3* s_pos;
// The rows: s_rowStart[n]..s_rowStart[n + 1] in s_nbr/s_bits.
int* s_rowStart;
u16* s_nbr;
u8* s_bits;
int s_entries;
bool s_ready;
float s_buildSeconds;
bool s_fromDisk;

std::atomic<int> s_nextRow;
std::atomic<int> s_rowsDone;
int s_pass;  // 0: test (j > i), 1: mirror (j < i)

// ---- The world

u64 Fnv(u64 h, const void* data, size_t size) {
    const u8* p = (const u8*)data;
    for (size_t i = 0; i < size; i++) {
        h = (h ^ p[i]) * 0x100000001B3ull;
    }
    return h;
}

// Reads the stage's compartment databases; returns the hash of their bytes.
u64 LoadWorld() {
    u64 hash = 0xCBF29CE484222325ull;
    s_numWorld = 0;
    for (int index = 0; index < 64 && s_numWorld < kMaxCompartments; index++) {
        char name[0x80];
        GetCompartmentCDBNameFromIndex(index, name, sizeof(name));
        if (name[0] == 0) {
            continue;
        }
        int file = 0;
        FILESYS_opensync(name, 0x21, 100, &file);
        if (file == 0) {
            Trace("sight: can't open %s", name);
            continue;
        }
        int size = FILESYS_sizesync(file, 100);
        if (size <= 0) {
            FILESYS_closesync(file, 100);
            continue;
        }
        void* data = DWI_allocalign("squad AI world", size, 0x20, 0x400);
        int read = FILESYS_readsync(file, 0, data, size, 100);
        FILESYS_closesync(file, 100);
        if (data == NULL || read < size) {
            Trace("sight: short read of %s (%d of %d)", name, read, size);
            continue;
        }
        hash = Fnv(hash, data, size);
        NativeSpinWait();
        CCDBObject* object = new CCDBObject((CDB*)data);
        object->Init((CDB*)data);
        World& w = s_world[s_numWorld++];
        w.object = object;
        w.min = Vec3(object->m_min.x, object->m_min.y, object->m_min.z);
        w.max = Vec3(object->m_max.x, object->m_max.y, object->m_max.z);
    }
    return hash;
}

// ---- Building

int Cpus() {
    if (const char* env = getenv("FRONTLINE_NAV_THREADS")) {
        int n = atoi(env);
        return n < 1 ? 1 : n > kMaxWorkers ? kMaxWorkers : n;
    }
    int n = 1;
    size_t size = sizeof(n);
    sysctlbyname("hw.ncpu", &n, &size, NULL, 0);
    n -= 1;
    return n < 1 ? 1 : n > kMaxWorkers ? kMaxWorkers : n;
}

int Find(int row, int node) {
    int lo = s_rowStart[row], hi = s_rowStart[row + 1] - 1;
    while (lo <= hi) {
        int mid = (lo + hi) >> 1;
        int v = s_nbr[mid];
        if (v == node) {
            return mid;
        }
        if (v < node) {
            lo = mid + 1;
        } else {
            hi = mid - 1;
        }
    }
    return -1;
}

void* Work(void*) {
    for (;;) {
        int i = s_nextRow.fetch_add(1);
        if (i >= s_numNodes) {
            break;
        }
        for (int e = s_rowStart[i]; e < s_rowStart[i + 1]; e++) {
            int j = s_nbr[e];
            if (s_pass == 0) {
                if (j < i) {
                    continue;
                }
                u8 bits = 0;
                if (!SightBlocked(Up(s_pos[i], kStand), Up(s_pos[j], kStand))) {
                    bits |= SIGHT_STAND;
                }
                if (!SightBlocked(Up(s_pos[i], kCrouch), Up(s_pos[j], kCrouch))) {
                    bits |= SIGHT_CROUCH;
                }
                s_bits[e] = bits;
            } else if (j < i) {
                int other = Find(j, i);
                s_bits[e] = other >= 0 ? s_bits[other] : 0;
            }
        }
        s_rowsDone.fetch_add(1);
    }
    return NULL;
}

// Runs one pass on the workers; the game thread waits at safe points.
void RunPass(int pass, int workers) {
    s_pass = pass;
    s_nextRow = 0;
    s_rowsDone = 0;
    pthread_t threads[kMaxWorkers];
    int started = 0;
    for (int i = 0; i < workers; i++) {
        if (pthread_create(&threads[started], NULL, Work, NULL) == 0) {
            started++;
        }
    }
    if (started == 0) {
        Work(NULL);
    }
    while (s_rowsDone.load() < s_numNodes) {
        NativeSpinWait();  // delivers the game's interrupts while it waits
        usleep(1000);
    }
    for (int i = 0; i < started; i++) {
        pthread_join(threads[i], NULL);
    }
}

// The rows' layout: every node within kRange, by a grid of kRange cells.
void Layout() {
    const int kBuckets = 4096;
    static int head[kBuckets];
    static int next[8192];
    static int cellX[8192], cellY[8192];
    for (int b = 0; b < kBuckets; b++) {
        head[b] = -1;
    }
    auto bucket = [](int x, int y) { return (int)(((u32)x * 73856093u ^ (u32)y * 19349663u) % kBuckets); };
    for (int i = 0; i < s_numNodes; i++) {
        cellX[i] = (int)floorf(s_pos[i].x / kRange);
        cellY[i] = (int)floorf(s_pos[i].y / kRange);
        int b = bucket(cellX[i], cellY[i]);
        next[i] = head[b];
        head[b] = i;
    }
    const float r2 = kRange * kRange;
    for (int pass = 0; pass < 2; pass++) {
        int entries = 0;
        for (int i = 0; i < s_numNodes; i++) {
            if ((i & 255) == 0) {
                NativeSpinWait();  // long on big stages: let the game's interrupts in
            }
            if (pass == 0) {
                s_rowStart[i] = entries;
            }
            int first = entries;
            for (int dx = -1; dx <= 1; dx++) {
                for (int dy = -1; dy <= 1; dy++) {
                    for (int j = head[bucket(cellX[i] + dx, cellY[i] + dy)]; j >= 0; j = next[j]) {
                        if (j == i || cellX[j] != cellX[i] + dx || cellY[j] != cellY[i] + dy) {
                            continue;
                        }
                        Vec3 d = s_pos[j] - s_pos[i];
                        if (Dot(d, d) > r2) {
                            continue;
                        }
                        if (pass == 1) {
                            s_nbr[entries] = (u16)j;
                        }
                        entries++;
                    }
                }
            }
            if (pass == 1) {
                // Sorted, for the lookups (insertion sort: rows are short).
                for (int a = first + 1; a < entries; a++) {
                    u16 v = s_nbr[a];
                    int b = a - 1;
                    while (b >= first && s_nbr[b] > v) {
                        s_nbr[b + 1] = s_nbr[b];
                        b--;
                    }
                    s_nbr[b + 1] = v;
                }
            }
        }
        if (pass == 0) {
            s_rowStart[s_numNodes] = entries;
            s_entries = entries;
            s_nbr = (u16*)DWI_allocalign("squad AI sight", entries * 2 + 16, 0x20, 0x400);
            s_bits = (u8*)DWI_allocalign("squad AI sight", entries + 16, 0x20, 0x400);
        }
    }
}

// ---- The disk cache

bool DiskOn() {
    const char* env = getenv("FRONTLINE_NAV_CACHE");
    return env == NULL || strcmp(env, "0") != 0;
}

void CachePath(char* out, size_t size, u64 key) {
    const char* folder = NativeCacheFolder();
    snprintf(out, size, "%s/nav_%d_%d_%016llx.bin", folder != NULL ? folder : ".", g_Shell.Get_currentMission(),
             g_Shell.Get_currentStage(), (unsigned long long)key);
}

bool ReadCache(u64 key) {
    char path[1024];
    CachePath(path, sizeof(path), key);
    FILE* f = fopen(path, "rb");
    if (f == NULL) {
        return false;
    }
    u32 header[4];
    u64 fileKey = 0;
    bool ok = fread(header, sizeof(header), 1, f) == 1 && fread(&fileKey, sizeof(fileKey), 1, f) == 1 &&
              header[0] == kMagic && header[1] == kVersion && (int)header[2] == s_numNodes &&
              (int)header[3] == s_entries && fileKey == key;
    if (ok) {
        static int rows[8193];
        ok = fread(rows, sizeof(int), s_numNodes + 1, f) == (size_t)s_numNodes + 1 &&
             memcmp(rows, s_rowStart, sizeof(int) * (s_numNodes + 1)) == 0;
        for (int at = 0; ok && at < s_entries; at += 1 << 20) {
            int n = s_entries - at < (1 << 20) ? s_entries - at : 1 << 20;
            ok = fread(s_bits + at, 1, n, f) == (size_t)n;
            NativeSpinWait();
        }
    }
    fclose(f);
    return ok;
}

void WriteCache(u64 key) {
    char path[1024];
    CachePath(path, sizeof(path), key);
    char temp[1040];
    snprintf(temp, sizeof(temp), "%s.tmp", path);
    FILE* f = fopen(temp, "wb");
    if (f == NULL) {
        Trace("sight: can't write %s", temp);
        return;
    }
    u32 header[4] = {kMagic, kVersion, (u32)s_numNodes, (u32)s_entries};
    bool ok = fwrite(header, sizeof(header), 1, f) == 1 && fwrite(&key, sizeof(key), 1, f) == 1 &&
              fwrite(s_rowStart, sizeof(int), s_numNodes + 1, f) == (size_t)s_numNodes + 1 &&
              fwrite(s_bits, 1, s_entries, f) == (size_t)s_entries;
    ok = fclose(f) == 0 && ok;
    if (ok) {
        rename(temp, path);
    } else {
        unlink(temp);
    }
}

}  // namespace

bool SightBlocked(const Vec3& from, const Vec3& to) {
    Vec3 lo(fminf(from.x, to.x), fminf(from.y, to.y), fminf(from.z, to.z));
    Vec3 hi(fmaxf(from.x, to.x), fmaxf(from.y, to.y), fmaxf(from.z, to.z));
    CLine3 line(CVector3(from.x, from.y, from.z), CVector3(to.x, to.y, to.z));
    for (int i = 0; i < s_numWorld; i++) {
        const World& w = s_world[i];
        if (hi.x < w.min.x || lo.x > w.max.x || hi.y < w.min.y || lo.y > w.max.y || hi.z < w.min.z ||
            lo.z > w.max.z) {
            continue;
        }
        if (w.object->LineBlocked(line, true)) {
            return true;
        }
    }
    return false;
}

void ResetSight() {
    s_numWorld = 0;
    s_numNodes = 0;
    s_ready = false;
    s_entries = 0;
    s_buildSeconds = 0.0f;
    s_fromDisk = false;
}

void SightBuild(int numNodes, const Vec3* pos, const void* nodeData, int nodeBytes) {
    auto start = std::chrono::steady_clock::now();
    s_ready = false;
    s_numNodes = numNodes;
    s_pos = pos;
    u64 key = LoadWorld();
    key = Fnv(key, nodeData, nodeBytes);
    key = Fnv(key, &kVersion, sizeof(kVersion));
    if (numNodes == 0 || s_numWorld == 0) {
        Trace("sight: %d nodes, %d compartments: no cache", numNodes, s_numWorld);
        return;
    }
    s_rowStart = (int*)DWI_allocalign("squad AI sight", (numNodes + 1) * sizeof(int), 0x20, 0x400);
    Layout();
    s_fromDisk = DiskOn() && ReadCache(key);
    if (!s_fromDisk) {
        int workers = Cpus();
        RunPass(0, workers);
        RunPass(1, workers);
        if (DiskOn()) {
            WriteCache(key);
        }
    }
    s_ready = true;
    s_buildSeconds = std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count();
    fprintf(stderr, "Squad AI: sight between %d path nodes (%d pairs, %d compartments) %s in %.2f s\n", numNodes,
            s_entries / 2, s_numWorld, s_fromDisk ? "read from the cache" : "built", s_buildSeconds);
}

bool SightReady() { return s_ready; }
int SightEntries() { return s_entries; }
float SightBuildSeconds() { return s_buildSeconds; }
bool SightFromDisk() { return s_fromDisk; }

int SightRow(int node, const u16** nbr, const u8** bits) {
    if (!s_ready || node < 0 || node >= s_numNodes) {
        return 0;
    }
    *nbr = s_nbr + s_rowStart[node];
    *bits = s_bits + s_rowStart[node];
    return s_rowStart[node + 1] - s_rowStart[node];
}

int SightBits(int a, int b) {
    if (!s_ready || a < 0 || b < 0 || a >= s_numNodes || b >= s_numNodes) {
        return 0;
    }
    if (a == b) {
        return SIGHT_STAND | SIGHT_CROUCH;
    }
    int e = Find(a, b);
    return e >= 0 ? s_bits[e] : 0;
}

}  // namespace nai
