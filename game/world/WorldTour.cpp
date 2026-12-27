// The picture tour (world/WorldTour.h).
#include "world/WorldTour.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ai/PathNode.h"
#include "ai/enhanced/AIInternal.h"
#include "collision/Collision.h"
#include "collision/VolFiber.h"
#include "core/GameLoop.h"
#include "math/Line.h"
#include "player/PlayerObject.h"
#include "render/Camera.h"
#include "render/Stickers.h"
#include "world/Boats.h"
#include "world/Gear.h"
#include "script/ScriptTypes.h"
#include "ui/ShellMenu.h"
#include "world/PropertyData.h"
#include "world/Scene.h"
#include "world/WorldObject.h"
#include "frontline/editor.h"
#include "frontline/scene.h"

namespace worldtour {
namespace {

const u32 kLoaderCRC = 0x4D078F23;  // (world/ProximityTrigger.cpp)
const int kMaxStops = 400;
const int kLooks = 6;           // ways to look from each
// Frames each picture is drawn before it's read: they reach the screen late.
// FRONTLINE_WORLD_TOUR_HOLD: more, to time them (tools/water_survey.py --cost).
const int kHold = getenv("FRONTLINE_WORLD_TOUR_HOLD") != NULL ? atoi(getenv("FRONTLINE_WORLD_TOUR_HOLD")) : 5;
const float kEye = 1.6f;
const float kApart = 4.0f;      // loaders of one set nearer than this are one stop
const int kOff = 24;            // of 255: a pixel this different counts
const int kOffWater = 4;        // (between two waters nothing else differs)
const int kWorthSaving = 1000;  // one in this many pixels
const int kWorthSavingWater = 50;
const int kWorthSavingRays = 200;
// FRONTLINE_WORLD_TOUR_OF: what the two pictures differ in, with FRONTLINE_WORLD_TOUR_AT.
enum Of { WATER, RAYS, SHINE };
const Of s_of = [] {
    const char* of = getenv("FRONTLINE_WORLD_TOUR_OF");
    return of == NULL ? WATER : strcmp(of, "rays") == 0 ? RAYS : strcmp(of, "shine") == 0 ? SHINE : WATER;
}();

struct Stop {
    char name[24];
    float at[3];
    CWorldObject::SCompartmentSet set;
    int look;  // the only way to look, or -1 for all
};
Stop s_stops[kMaxStops];
int s_numStops;

// How far below `at` compartment `index` has a floor (within 12), or -1.
float FloorBelow(int index, const float at[3]) {
    CVolFiber fiber(CLine3(CVector3(at[0], at[1], at[2] + 0.5f), CVector3(at[0], at[1], at[2] - 11.5f)));
    CCollision hit;
    if (g_pWorld->m_compartments[index].m_header == NULL ||
        g_pWorld->m_compartments[index].m_cdbObject.TestCollision(fiber, hit, true) == CLSN_NONE) {
        return -1.0f;
    }
    return hit.m_fraction * 12.0f;
}

// Whether compartment `index` draws anything at `at`, give or take a unit.
bool DrawsAt(int index, const float at[3]) {
    const CPTHeader* header = g_pWorld->m_compartments[index].m_header;
    for (int i = 0; header != NULL && i < header->m_numNodes; i++) {
        const CPTNode& node = header->m_nodes[i];
        const CVector3 d(at[0] - node.m_center.x, at[1] - node.m_center.y, at[2] - node.m_center.z);
        const CVector3* axes[3] = {&node.m_axisX, &node.m_axisY, &node.m_axisZ};
        bool in = node.m_numChunks > 0;
        for (int k = 0; k < 3 && in; k++) {
            in = fabsf(d.x * axes[k]->x + d.y * axes[k]->y + d.z * axes[k]->z) <= axes[k]->w + 1.0f;
        }
        if (in) {
            return true;
        }
    }
    return false;
}

// The compartment whose floor is under `at`, or -1. Big invisible planes are in
// many of them alike: then the one that draws something there.
int Under(const float at[3]) {
    int under = -1;
    float nearest = 0.0f;
    for (int i = 0; i < g_pWorld->m_numCompartments; i++) {
        const float f = FloorBelow(i, at);
        if (f >= 0.0f && (under < 0 || f < nearest - 0.05f ||
                          (f < nearest + 0.05f && DrawsAt(i, at) && !DrawsAt(under, at)))) {
            under = i;
            nearest = f;
        }
    }
    return under;
}

// Adds a stop at eye height over the floor there, unless the same one is near.
void Add(const char* name, const float at[3], const CWorldObject::SCompartmentSet& set) {
    float floor = -1.0f;
    for (int i = 0; i < g_pWorld->m_numCompartments; i++) {
        const float f = FloorBelow(i, at);
        if (f >= 0.0f && (floor < 0.0f || f < floor)) {
            floor = f;
        }
    }
    Stop stop;
    snprintf(stop.name, sizeof(stop.name), "%s", name);
    stop.at[0] = at[0];
    stop.at[1] = at[1];
    stop.at[2] = (floor < 0.0f ? at[2] : at[2] + 0.5f - floor) + kEye;
    stop.set = set;
    stop.look = -1;
    for (int i = 0; i < s_numStops; i++) {
        const Stop& other = s_stops[i];
        const float dx = other.at[0] - stop.at[0], dy = other.at[1] - stop.at[1], dz = other.at[2] - stop.at[2];
        if (dx * dx + dy * dy + dz * dz < kApart * kApart && memcmp(&other.set, &set, sizeof(set)) == 0) {
            return;
        }
    }
    if (s_numStops < kMaxStops) {
        s_stops[s_numStops++] = stop;
    }
}

// FRONTLINE_WORLD_TOUR_AT: its places, and whether the tour's own stops too.
const char* s_asked = getenv("FRONTLINE_WORLD_TOUR_AT");
const bool s_stopsToo = s_asked == NULL || strncmp(s_asked, "stops", 5) == 0;
void PlanAsked() {
    for (const char* p = s_asked; p != NULL && *p != 0 && s_numStops < kMaxStops;) {
        Stop& stop = s_stops[s_numStops];
        int set[4] = {0, 1, 2, 3};
        stop.look = -1;
        const int got = sscanf(p, "%f,%f,%f,%d,%d,%d,%d,%d", &stop.at[0], &stop.at[1], &stop.at[2], &set[0], &set[1],
                               &set[2], &set[3], &stop.look);
        if (got == 3 || got == 7 || got == 8) {
            for (int i = 0; i < 4; i++) {
                stop.set.m_ids[i] = (s16)set[i];
            }
            snprintf(stop.name, sizeof(stop.name), "at%d", s_numStops);
            s_numStops++;
        }
        p = strchr(p, ';');
        p = p != NULL ? p + 1 : NULL;
    }
}

void Plan() {
    CVector3 feet;
    g_scene.GetPlayer(0)->GetPosition(feet);
    const float start[3] = {feet.x, feet.y, feet.z};
    Add("start", start, g_idSet);
    const int firstLoader = s_numStops;
    char name[24];
    for (int i = 0; i < g_pNumTriggers; i++) {
        const u8* data = (const u8*)g_pTriggerObjects[i].m_data;
        u32 crc;
        memcpy(&crc, data, sizeof(crc));
        if (crc != kLoaderCRC) {
            continue;
        }
        s16 four[4];
        memcpy(four, data + 0x34, sizeof(four));
        snprintf(name, sizeof(name), "loader%d", i);
        Add(name, g_pTriggerObjects[i].m_data->m_position, {{four[0], four[1], four[2], four[3]}});
    }
    // A path node belongs to the compartment under it; the set for it is one a
    // loader names with that compartment first.
    const int numLoaders = s_numStops;
    const char* wanted = getenv("FRONTLINE_WORLD_TOUR_NODES");
    const int count = wanted != NULL ? atoi(wanted) : 24;
    const int nodes = nai::NavNumNodes();
    for (int n = 0; n < count && nodes > 0; n++) {
        const int node = (int)((long long)n * nodes / count);
        const nai::Vec3 p = nai::NavPos(node);
        const float at[3] = {p.x, p.y, p.z};
        const int under = Under(at);
        for (int i = firstLoader; i < numLoaders; i++) {
            if (s_stops[i].set.m_ids[0] == under) {
                snprintf(name, sizeof(name), "node%d", node);
                Add(name, at, s_stops[i].set);
                break;
            }
        }
        if (s_asked != NULL && numLoaders == firstLoader) {  // (a stage of one set)
            snprintf(name, sizeof(name), "node%d", node);
            Add(name, at, g_idSet);
        }
    }
    fprintf(stderr, "frontline: tour: %d stops, %d of them loaders, %d views\n", s_numStops, numLoaders - firstLoader,
            s_numStops * kLooks);
}

bool Blocks(int index, const float a[3], const float b[3], float height) {
    const CCompartment& c = g_pWorld->m_compartments[index];
    for (int way = 0; way < 2; way++) {
        const float* from = way == 0 ? a : b;
        const float* to = way == 0 ? b : a;
        CVolFiber fiber(CLine3(CVector3(from[0], from[1], from[2] + height), CVector3(to[0], to[1], to[2] + height)));
        CCollision hit;
        if (c.m_header != NULL && c.m_cdbObject.TestCollision(fiber, hit, true) != CLSN_NONE) {
            return true;
        }
    }
    return false;
}

// What's newly in the way (WorldTour.h).
void CheckPaths() {
    enum { STEP, SIGHT, KINDS };
    static const char* const kKinds[KINDS] = {"steps", "lines of sight"};
    const int nodes = nai::NavNumNodes(), count = g_pWorld->m_numCompartments;
    // By compartment: the sets that name it first, and what those would show;
    // and every one that any set wants beside it.
    u32 named[CPT_MAX_COMPARTMENTS] = {}, shown[CPT_MAX_COMPARTMENTS] = {}, beside[CPT_MAX_COMPARTMENTS] = {};
    for (int i = -1; i < g_pNumTriggers; i++) {
        s16 four[4] = {0, 1, 2, 3};  // (the stage's start)
        if (i >= 0) {
            const u8* data = (const u8*)g_pTriggerObjects[i].m_data;
            u32 crc;
            memcpy(&crc, data, sizeof(crc));
            if (crc != kLoaderCRC) {
                continue;
            }
            memcpy(four, data + 0x34, sizeof(four));
        }
        const u32 bits = 1u << four[0] | 1u << four[1] | 1u << four[2] | 1u << four[3];
        named[four[0]] |= bits;
        for (int k = 0; k < 4; k++) {
            beside[four[k]] |= bits;
        }
        shown[four[0]] |= g_pWorld->ShownFor({{four[0], four[1], four[2], four[3]}}, false);
    }
    int* under = (int*)malloc(nodes * sizeof(int));
    for (int n = 0; n < nodes; n++) {
        const nai::Vec3 p = nai::NavPos(n);
        const float at[3] = {p.x, p.y, p.z};
        under[n] = Under(at);
        if (n % 64 == 0) {
            NativeSpinWait();
        }
    }
    int tested[KINDS] = {}, blocked[KINDS][CPT_MAX_COMPARTMENTS] = {};
    int never[KINDS][CPT_MAX_COMPARTMENTS] = {};  // of those, where no set wants both
    float where[KINDS][CPT_MAX_COMPARTMENTS][6];
    const auto test = [&](int kind, int n, int m, float low, float high) {
        const int here = under[n], there = under[m];
        if (here < 0 || there < 0 || named[here] == 0 || !(named[here] >> there & 1)) {
            return;
        }
        const nai::Vec3 p = nai::NavPos(n), q = nai::NavPos(m);
        const float a[3] = {p.x, p.y, p.z}, b[3] = {q.x, q.y, q.z};
        const u32 before = named[here] | named[there], added = shown[here] & ~before;
        for (float height = low; height <= high; height += 0.6f) {
            bool clear = true;
            for (int k = 0; k < count && clear; k++) {
                clear = !(before >> k & 1) || !Blocks(k, a, b, height);
            }
            tested[kind] += clear;
            for (int k = 0; k < count && clear; k++) {
                if ((added >> k & 1) != 0 && Blocks(k, a, b, height)) {
                    const bool apart = !((beside[here] | beside[there]) >> k & 1);
                    never[kind][k] += apart;
                    if (blocked[kind][k]++ == 0 || (apart && never[kind][k] == 1)) {
                        memcpy(where[kind][k], a, sizeof(a));
                        memcpy(where[kind][k] + 3, b, sizeof(b));
                    }
                }
            }
        }
    };
    for (int n = 0; n < nodes; n++) {
        const CPathNode* node = nai::NavNode(n);
        for (int l = 0; l < node->m_numLinks; l++) {
            test(STEP, n, node->m_links[l], 0.5f, 1.8f);
        }
        for (int tries = 0; tries < 24; tries++) {
            const int m = (int)(((long long)(n + 1) * 7919 * (tries + 1)) % nodes);
            const nai::Vec3 p = nai::NavPos(n), q = nai::NavPos(m);
            const float dx = p.x - q.x, dy = p.y - q.y;
            if (dx * dx + dy * dy < 40.0f * 40.0f) {
                test(SIGHT, n, m, 1.5f, 1.6f);
            }
        }
        if (n % 16 == 0) {
            NativeSpinWait();
        }
    }
    free(under);
    for (int kind = 0; kind < KINDS; kind++) {
        int total = 0;
        for (int k = 0; k < count; k++) {
            total += blocked[kind][k];
            if (blocked[kind][k] != 0) {
                const float* w = where[kind][k];
                fprintf(stderr, "frontline: tour: compartment %d is newly in the way of %d %s (%d where the disc never "
                                "wants it), one from %.1f %.1f %.1f to %.1f %.1f %.1f\n",
                        k, blocked[kind][k], kKinds[kind], never[kind][k], w[0], w[1], w[2], w[3], w[4], w[5]);
            }
        }
        fprintf(stderr, "frontline: tour: %d %s clear before, %d blocked now\n", tested[kind], kKinds[kind], total);
    }
}

// The frame on the screen, RGBA; NULL if there's none.
u8* Read(int* width, int* height) {
    if (!NativeReadFrame(NULL, width, height)) {
        return NULL;
    }
    u8* rgba = (u8*)malloc((size_t)*width * *height * 4);
    NativeReadFrame(rgba, width, height);
    return rgba;
}

bool Off(const u8* a, const u8* b, int off) {
    return abs(a[0] - b[0]) > off || abs(a[1] - b[1]) > off || abs(a[2] - b[2]) > off;
}

void Compare(const Stop& stop, int look, const u8* a, const u8* b, int width, int height) {
    int off = 0;
    for (int i = 0; i < width * height; i++) {
        off += Off(a + i * 4, b + i * 4, s_asked != NULL ? kOffWater : kOff);
    }
    const int worth = s_asked == NULL ? kWorthSaving : s_of == WATER ? kWorthSavingWater : kWorthSavingRays;
    static const bool s_all = getenv("FRONTLINE_WORLD_TOUR_ALL") != NULL;
    if (off <= width * height / worth && s_stopsToo && !s_all) {
        return;
    }
    const int mission = g_Shell.Get_currentMission(), stage = g_Shell.Get_currentStage();
    if (s_asked == NULL) {
        fprintf(stderr, "frontline: tour: %d_%d %s look %d: %.1f%% differs, from %.1f %.1f %.1f with %d %d %d %d\n",
                mission, stage, stop.name, look, off * 100.0 / (width * height), stop.at[0], stop.at[1], stop.at[2],
                stop.set.m_ids[0], stop.set.m_ids[1], stop.set.m_ids[2], stop.set.m_ids[3]);
    }
    char path[1024];
    const char* folder = getenv("FRONTLINE_WORLD_TOUR");
    for (int water = 0; s_asked != NULL && water < 2; water++) {
        snprintf(path, sizeof(path), "%s/%s_%d_%s.ppm", folder, stop.name, look, water == 0 ? "original" : "realistic");
        FILE* f = fopen(path, "wb");
        if (f == NULL) {
            return;
        }
        fprintf(f, "P6\n%d %d\n255\n", width, height);
        for (int i = 0; i < width * height; i++) {
            fwrite((water == 0 ? a : b) + i * 4, 1, 3, f);
        }
        fclose(f);
    }
    if (s_asked != NULL) {
        return;
    }
    snprintf(path, sizeof(path), "%s/%d_%d_%s_%d.ppm", folder, mission, stage, stop.name, look);
    FILE* f = fopen(path, "wb");
    if (f == NULL) {
        return;
    }
    const int w = width / 2, h = height / 2;
    fprintf(f, "P6\n%d %d\n255\n", w * 2, h);
    for (int y = 0; y < h; y++) {
        for (int half = 0; half < 2; half++) {
            const u8* from = half == 0 ? a : b;
            for (int x = 0; x < w; x++) {
                fwrite(from + ((size_t)y * 2 * width + x * 2) * 4, 1, 3, f);
            }
        }
    }
    fclose(f);
}

// The way `yaw` (in radians, 0 along x) from there, level or `up` by as many.
void Look(const float at[3], float yaw, float rows[3][3], float position[3], float up = 0.0f) {
    const float c = cosf(yaw), s = sinf(yaw), cu = cosf(up), su = sinf(up);
    const float basis[3][3] = {{s, -c, 0.0f}, {c * cu, s * cu, su}, {-c * su, -s * su, cu}};  // right, front, up
    memcpy(rows, basis, sizeof(basis));
    memcpy(position, at, 3 * sizeof(float));
}

// FRONTLINE_LOOK_FROM (WorldTour.h). False without it.
bool LookFrom(float rows[3][3], float position[3]) {
    static const char* s_from = getenv("FRONTLINE_LOOK_FROM");
    static int s_frame;
    if (s_from == NULL || g_pWorld == NULL) {
        return false;
    }
    float at[6] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    if (s_frame >= 60 && s_from[strcspn(s_from, ";")] == ';') {
        s_from += strcspn(s_from, ";") + 1;
        s_frame = 0;
    }
    if (sscanf(s_from, "%f,%f,%f,%f,%f,%f", &at[0], &at[1], &at[2], &at[3], &at[4], &at[5]) < 4) {
        return false;
    }
    s_frame++;
    Look(at, (at[3] + at[4] * s_frame) * 3.14159265f / 180.0f, rows, position, at[5] * 3.14159265f / 180.0f);
    return true;
}

}  // namespace

bool Camera(float rows[3][3], float position[3]) {
    if (LookFrom(rows, position) || stickers::Camera(rows, position) || gear::Camera(rows, position) ||
        boats::Camera(rows, position)) {
        return true;
    }
    static const bool s_on = getenv("FRONTLINE_WORLD_TOUR") != NULL;
    static bool s_planned;
    static int s_view, s_frame;  // the view, and the frames drawn of it: the old picture, then the new
    static u8* s_old;
    static int s_width, s_height;
    if (!s_on || !NativeEditorFrozen() || s_view < 0) {
        return false;
    }
    if (!s_planned) {
        s_planned = true;
        g_pWorld->Show(g_pWorld->ShownFor(g_pWorld->m_set, false));
        if (s_asked == NULL) {
            CheckPaths();
        }
        if (s_stopsToo) {
            Plan();
        }
        PlanAsked();
        if (s_asked != NULL) {
            for (int i = 0; i < s_numStops; i++) {
                const Stop& stop = s_stops[i];
                fprintf(stderr, "frontline: tour: %s is %.2f,%.2f,%.2f,%d,%d,%d,%d\n", stop.name, stop.at[0], stop.at[1],
                        stop.at[2], stop.set.m_ids[0], stop.set.m_ids[1], stop.set.m_ids[2], stop.set.m_ids[3]);
            }
        }
    }
    if (s_frame == kHold) {
        s_old = Read(&s_width, &s_height);
    } else if (s_frame == kHold * 2) {
        int width = 0, height = 0;
        u8* now = Read(&width, &height);
        if (s_old != NULL && now != NULL && width == s_width && height == s_height) {
            Compare(s_stops[s_view / kLooks], s_view % kLooks, s_old, now, width, height);
        }
        free(s_old);
        free(now);
        s_old = NULL;
        s_frame = 0;
        s_view++;
    }
    while (s_view < s_numStops * kLooks && s_stops[s_view / kLooks].look >= 0 &&
           s_stops[s_view / kLooks].look != s_view % kLooks) {
        s_view++;
    }
    if (s_view == s_numStops * kLooks) {
        fprintf(stderr, "frontline: tour: done\n");
        s_view = -1;
        g_pWorld->Show(g_pWorld->ShownFor(g_pWorld->m_set, false));
        return false;
    }
    const Stop& stop = s_stops[s_view / kLooks];
    if (s_frame == 0 || s_frame == kHold) {
        if (s_asked != NULL) {
            static const char* const kWith[][2] = {{"with the disc's water", "with the new water"},
                                                   {"without rays", "with rays"},
                                                   {"without shine", "with shine"}};
            fprintf(stderr, "frontline: tour: at %s look %d %s\n", stop.name, s_view % kLooks, kWith[s_of][s_frame != 0]);
        }
        g_pWorld->Show(g_pWorld->ShownFor(stop.set, s_frame == 0 && s_asked == NULL));
        const bool hide = s_frame == 0 && s_asked != NULL;
        NativeWaterHide(hide && s_of == WATER);
        NativeRaysHide(!hide ? 0 : s_of == RAYS ? NATIVE_RAYS_ALL : s_of == SHINE ? NATIVE_RAYS_SHINE : 0);
    }
    s_frame++;
    Look(stop.at, (float)(s_view % kLooks) * 2.0f * 3.14159265f / kLooks, rows, position);
    return true;
}

}  // namespace worldtour
