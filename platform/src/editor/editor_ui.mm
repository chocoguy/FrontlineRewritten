// The level editor's panels and markers: E1, the viewer (developer only;
// docs/port/editor-status.md). On the display thread, from the game's latest
// frame (frontline/editor.h):
// - the free camera: right-drag to look, WASD to move, E/Q up and down,
//   Shift faster, the wheel for speed. It starts where the game's camera is;
//   the game draws from it (NativeEditorCamera) while the game is frozen
//   or "Free camera" is on.
// - markers over the picture for the placed objects (records) and the live
//   soldiers, tanks and boxes; hover for a label, click to select.
// - Objects: every placed and live object, filtered; double-click flies there.
// - Inspector: the selection's fields, its record's bytes, a live object's
//   script and AI state.
// E2, editing (Rewritten's level overlays, editor_doc.h):
// - a placed object moves with the gizmo (T: move, R: turn about z) or the
//   inspector's position and yaw; its named fields are edited in place;
//   Delete removes it. Each edit is pending until Apply.
// - Save writes content/levels/<m>_<s>.json; Apply saves and restarts the
//   stage (the warp), so the game loads it with its overlay. Cmd+Z undoes,
//   Cmd+Shift+Z redoes, Cmd+S saves.
//
// E3 added clones and the Limits panel; E4, day/night (the Level window):
// - the stage's lighting: fog, clear color, the ambient and directional
//   lights for characters and props outdoors, and tints of the world's baked
//   colors, the sky and the light volumes (indoors). It previews at once
//   (the volume tint on Apply); a Night variant is a file of its own.
// - light volumes drawn as boxes; an animated light's steady color.
// I7 of the imports plan (editor_imports.mm): the Imports window (what the
// stage borrows from other stages, browsing them, soldier-types.json), and a
// placed soldier's look and guns picked by name in the Inspector.
//
// FRONTLINE_EDITOR_SQUAD=1 opens the Squad window from the start,
// FRONTLINE_EDITOR_SELECT=<record> selects a record from the start, and
// FRONTLINE_EDITOR_FREEZE=0 / FRONTLINE_EDITOR_FREECAM=0 start those off (for
// display dumps).

#include "editor/editor_internal.h"

#if FRONTLINE_EDITOR

#include <pthread.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "editor/editor_doc.h"
#include "editor/editor_imports.h"
#include "editor/editor_sky.h"
#include "editor/editor_crates.h"
#include "editor/editor_water.h"
#include "editor/editor_shine.h"
#include "editor/editor_effects.h"
#include "editor/editor_speech.h"
#include "frontline/speech.h"
#include "grade.h"
#include "render/color_grade.h"
#include "render/tint.h"
#include "stickers_file.h"
#include "imgui.h"
#include "frontline/limits.h"
// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "frontline/platform.h"
#undef BOOL
// ImGuizmo.h needs imgui.h first.
#include "ImGuizmo.h"

namespace {

using frontline::editor::PictureRect;

// ---- What the records and live objects are

const char* const kTypeNames[16] = {
    "none",     "core",     "mechanic", "soldier",  "powerup",    "waypoint", "pathpoint",  "envmod",
    "mechenv",  "particle", "projgen",  "projtarget", "camshaker", "playerpath", "light",   "fog",
};

const char* TypeName(int type) { return type >= 0 && type < 16 ? kTypeNames[type] : "?"; }

// Kind CRCs named in propdat.cpp (tools/bpd.py has the same list).
const char* KindName(unsigned crc) {
    switch (crc) {
    case 0x5B607813: return "MGPoint";
    case 0x29F985D6: return "MGGun0";
    case 0xF6798FE8: return "MGGun1";
    case 0x6E39BE8F: return "MGGun2";
    case 0x271BD574: return "PlayerStart";
    case 0xFD092133: return "PlayerRestart";
    case 0x4D078F23: return "CompartmentLoader";
    case 0xD4717F38: return "PlayerPathController";
    case 0x35FB0439: return "FogParams";
    default: return nullptr;
    }
}

const char* TeamName(int team) {
    switch (team) {
    case 0: return "-";
    case 1: return "allied";
    case 2: return "enemy";
    default: return "?";
    }
}

const char* LiveKindName(int kind) {
    switch (kind) {
    case NATIVE_EDITOR_LIVE_SOLDIER: return "soldier";
    case NATIVE_EDITOR_LIVE_TANK: return "tank";
    case NATIVE_EDITOR_LIVE_BOX: return "box";
    default: return "?";
    }
}

const char* MoveModeName(int mode) {
    switch (mode) {
    case 0: return "none";
    case 1: return "spline";
    case 2: return "A*";
    case 3: return "into cover";
    case 8: return "straight";
    default: return "?";
    }
}

ImU32 TypeColor(int type) {
    switch (type) {
    case 2: return IM_COL32(120, 170, 255, 255);   // mechanic
    case 3: return IM_COL32(255, 210, 80, 255);    // soldier
    case 4: return IM_COL32(120, 230, 120, 255);   // powerup
    case 5: return IM_COL32(200, 200, 200, 255);   // waypoint
    case 6: return IM_COL32(160, 160, 160, 255);   // pathpoint
    case 9: return IM_COL32(255, 140, 220, 255);   // particle
    case 14: return IM_COL32(255, 255, 160, 255);  // light
    case 15: return IM_COL32(150, 220, 255, 255);  // fog
    default: return IM_COL32(190, 140, 255, 255);  // core and the rest
    }
}

ImU32 TeamColor(int team, bool alive) {
    if (!alive) {
        return IM_COL32(110, 110, 110, 255);
    }
    switch (team) {
    case 1: return IM_COL32(90, 220, 90, 255);
    case 2: return IM_COL32(240, 70, 60, 255);
    default: return IM_COL32(230, 230, 230, 255);
    }
}

// ---- Vectors (world: z up)

struct Vec {
    float x, y, z;
};
Vec operator+(Vec a, Vec b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec operator-(Vec a, Vec b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec operator*(Vec a, float k) { return {a.x * k, a.y * k, a.z * k}; }
float Dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec Cross(Vec a, Vec b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float Length(Vec a) { return std::sqrt(Dot(a, a)); }
Vec V(const float p[3]) { return {p[0], p[1], p[2]}; }

// ---- The free camera
//
// A CCamera's local-to-world rows are, for the view UpdateWorldToCamera
// makes of them, screen right, the view direction and screen up (its
// RotateZ(pi) negates the first two, and the eye looks down -z).

constexpr float kMaxPitch = 1.55f;

struct Camera {
    bool init = false;
    Vec pos{0, 0, 0};
    float yaw = 0, pitch = 0;
    float speed = 12;  // units a second
};
Camera g_cam;  // the display thread's

Vec Forward(const Camera& c) {
    return {std::cos(c.pitch) * std::cos(c.yaw), std::cos(c.pitch) * std::sin(c.yaw), std::sin(c.pitch)};
}
Vec Right(const Camera& c) { return {std::sin(c.yaw), -std::cos(c.yaw), 0}; }
Vec Up(const Camera& c) { return Cross(Right(c), Forward(c)); }

void LookAlong(Camera& c, Vec dir) {
    float len = Length(dir);
    if (len < 1e-5f) {
        return;
    }
    dir = dir * (1 / len);
    c.yaw = std::atan2(dir.y, dir.x);
    c.pitch = std::asin(std::clamp(dir.z, -1.0f, 1.0f));
    c.pitch = std::clamp(c.pitch, -kMaxPitch, kMaxPitch);
}

// What the game draws from (NativeEditorCamera reads it on the game thread).
pthread_mutex_t g_camLock = PTHREAD_MUTEX_INITIALIZER;
bool g_camLive;
float g_camRows[3][3], g_camPos[3];

// FRONTLINE_EDITOR_FREEZE=0 and FRONTLINE_EDITOR_FREECAM=0 start them off
// (for display dumps of the game running under the markers).
bool StartsOn(const char* name) {
    const char* value = std::getenv(name);
    return value == nullptr || std::atoi(value) != 0;
}
std::atomic<bool> g_freeze{StartsOn("FRONTLINE_EDITOR_FREEZE")};
std::atomic<bool> g_cameraReady{false};  // the free camera started from a real game camera
std::atomic<bool> g_freeCamera{StartsOn("FRONTLINE_EDITOR_FREECAM")};
std::atomic<bool> g_resetAsked{false};
std::atomic<int> g_selectedRecord{[] {
    const char* select = std::getenv("FRONTLINE_EDITOR_SELECT");
    return select != nullptr ? std::atoi(select) : -1;
}()};

void PublishCamera(bool live) {
    pthread_mutex_lock(&g_camLock);
    g_camLive = live;
    if (live) {
        Vec rows[3] = {Right(g_cam), Forward(g_cam), Up(g_cam)};
        for (int r = 0; r < 3; r++) {
            g_camRows[r][0] = rows[r].x;
            g_camRows[r][1] = rows[r].y;
            g_camRows[r][2] = rows[r].z;
        }
        g_camPos[0] = g_cam.pos.x;
        g_camPos[1] = g_cam.pos.y;
        g_camPos[2] = g_cam.pos.z;
    }
    pthread_mutex_unlock(&g_camLock);
}

// Whether the frame's game camera has been placed by the level yet: a
// camera nothing has moved is at the origin with identity rows.
bool GameCameraPlaced(const NativeEditorFrame* f) {
    const float(*r)[3] = f->gameRows;
    bool identity = r[0][0] == 1 && r[1][1] == 1 && r[2][2] == 1 && r[0][1] == 0 && r[1][0] == 0;
    return !(identity && f->gamePosition[0] == 0 && f->gamePosition[1] == 0 && f->gamePosition[2] == 0);
}

void CameraFromGame(const NativeEditorFrame* f) {
    g_cam.pos = V(f->gamePosition);
    LookAlong(g_cam, V(f->gameRows[1]));
    g_cam.init = true;
}

void FlyTo(Vec target) {
    Vec back = Forward(g_cam) * -8.0f;
    back.z = 0;
    g_cam.pos = target + back + Vec{0, 0, 3};
    LookAlong(g_cam, target - g_cam.pos);
    g_cam.init = true;
}

// ---- Projection onto the picture

struct Projected {
    bool visible;
    ImVec2 at;
    float depth;  // distance along the view
};

Projected Project(const NativeEditorFrame* f, const PictureRect& pic, Vec p) {
    const float(*v)[4] = f->view;
    float ex = v[0][0] * p.x + v[0][1] * p.y + v[0][2] * p.z + v[0][3];
    float ey = v[1][0] * p.x + v[1][1] * p.y + v[1][2] * p.z + v[1][3];
    float ez = v[2][0] * p.x + v[2][1] * p.y + v[2][2] * p.z + v[2][3];
    if (ez > -0.05f) {
        return {false, {}, 0};
    }
    float nx = f->projX * ex / -ez, ny = f->projY * ey / -ez;
    if (nx < -1.2f || nx > 1.2f || ny < -1.2f || ny > 1.2f) {
        return {false, {}, -ez};
    }
    return {true, ImVec2(pic.x + (nx + 1) * 0.5f * pic.w, pic.y + (1 - ny) * 0.5f * pic.h), -ez};
}

// The camera position of the frame's view (its inverse translation).
Vec ViewPosition(const NativeEditorFrame* f) {
    const float(*v)[4] = f->view;
    Vec t{v[0][3], v[1][3], v[2][3]};
    return {-(v[0][0] * t.x + v[1][0] * t.y + v[2][0] * t.z), -(v[0][1] * t.x + v[1][1] * t.y + v[2][1] * t.z),
            -(v[0][2] * t.x + v[1][2] * t.y + v[2][2] * t.z)};
}

// ---- Selection and the panels' state

enum class Selected { None, Placed, Live, Clone };  // Clone: one not applied yet
int g_selClone = -1;
Selected g_selKind = Selected::None;
int g_selLiveTrigger = -1;  // a live object is followed by its record and nearness
Vec g_selLivePos{0, 0, 0};

bool g_showPlaced = true, g_showLive = true, g_showLabels = false, g_hideNone = true;
float g_maxDistance = 120;
bool g_typeShown[16] = {false, true, true, true, true, true, true, true,
                        true, true, true, true, true, true, true, true};
int g_lastMission = -1, g_lastStage = -1;
char g_filter[64];
bool g_initialSelection = true;

void SelectPlaced(int index) {
    g_selKind = index >= 0 ? Selected::Placed : Selected::None;
    g_selectedRecord.store(index);
}

void SelectLive(const NativeEditorLive& l) {
    g_selKind = Selected::Live;
    g_selLiveTrigger = l.trigger;
    g_selLivePos = V(l.position);
    g_selectedRecord.store(l.trigger);
}

// The selected live object this frame: the one from the same record nearest
// to where it was.
const NativeEditorLive* FindSelectedLive(const NativeEditorFrame* f) {
    const NativeEditorLive* best = nullptr;
    float bestDist = 4.0f;
    for (int i = 0; i < f->numLive; i++) {
        const NativeEditorLive& l = f->live[i];
        if (l.trigger != g_selLiveTrigger) {
            continue;
        }
        float d = Length(V(l.position) - g_selLivePos);
        if (d < bestDist) {
            bestDist = d;
            best = &l;
        }
    }
    if (best != nullptr) {
        g_selLivePos = V(best->position);
    }
    return best;
}

const NativeEditorPlaced* FindPlaced(const NativeEditorFrame* f, int index) {
    // Records are in index order, usually one per index.
    if (index >= 0 && index < f->numPlaced && f->placed[index].index == index) {
        return &f->placed[index];
    }
    for (int i = 0; i < f->numPlaced; i++) {
        if (f->placed[i].index == index) {
            return &f->placed[i];
        }
    }
    return nullptr;
}

bool PlacedShown(const NativeEditorPlaced& p) {
    if (p.type == 0 && g_hideNone) {
        return false;
    }
    return p.type < 0 || p.type >= 16 || g_typeShown[p.type];
}

bool Matches(const char* text) {
    if (g_filter[0] == 0) {
        return true;
    }
    if (text == nullptr) {
        return false;
    }
    // Case-insensitive substring.
    for (const char* s = text; *s != 0; s++) {
        const char* a = s;
        const char* b = g_filter;
        while (*a != 0 && *b != 0 && std::tolower((unsigned char)*a) == std::tolower((unsigned char)*b)) {
            a++;
            b++;
        }
        if (*b == 0) {
            return true;
        }
    }
    return false;
}

bool PlacedMatches(const NativeEditorPlaced& p) {
    char kind[16];
    std::snprintf(kind, sizeof(kind), "%08X", p.kind);
    char index[16];
    std::snprintf(index, sizeof(index), "%d", p.index);
    return Matches(p.script) || Matches(TypeName(p.type)) || Matches(kind) || Matches(KindName(p.kind)) ||
           Matches(index);
}

float Yaw(const float q[4]) {
    float w = q[0], x = q[1], y = q[2], z = q[3];
    return std::atan2(2 * (w * z + x * y), 1 - 2 * (y * y + z * z)) * 57.29578f;
}

// ---- Editing (the stage's overlay document)

using frontline::editor::Document;
using frontline::overlay::Edit;
namespace overlay = frontline::overlay;
namespace stickers = frontline::stickers;
using frontline::editor::SpeechCategoryList;
using frontline::editor::SpeechLineBrief;
using frontline::editor::SpeechLineFind;
using frontline::editor::SpeechLineList;
using frontline::editor::SpeechPlay;

enum class Gizmo { Select, Move, Rotate };
Gizmo g_gizmo = Gizmo::Move;

Document* DocumentOf(const NativeEditorFrame* f) {
    return f != nullptr ? &frontline::editor::DocumentFor(f->mission, f->stage) : nullptr;
}

// Where a placed object will be once the overlay applies.
Vec PendingPosition(const Document* doc, const NativeEditorPlaced& p) {
    const Edit* e = doc != nullptr ? doc->FindFor(p) : nullptr;
    return e != nullptr && e->move ? V(e->position) : V(p.position);
}

const float* PendingOrientation(const Document* doc, const NativeEditorPlaced& p) {
    const Edit* e = doc != nullptr ? doc->FindFor(p) : nullptr;
    return e != nullptr && e->move ? e->orientation : p.orientation;
}

// The orientation turned to `yaw` degrees about z: a plain turn for the
// usual upright record, else the difference applied about world z.
void TurnTo(const float from[4], float yaw, float out[4]) {
    if (std::fabs(from[1]) < 1e-4f && std::fabs(from[2]) < 1e-4f) {
        float h = yaw * 0.5f / 57.29578f;
        out[0] = std::cos(h);
        out[1] = 0;
        out[2] = 0;
        out[3] = std::sin(h);
        return;
    }
    float h = (yaw - Yaw(from)) * 0.5f / 57.29578f;
    float dw = std::cos(h), dz = std::sin(h);
    // (dw, 0, 0, dz) * from
    out[0] = dw * from[0] - dz * from[3];
    out[1] = dw * from[1] - dz * from[2];
    out[2] = dw * from[2] + dz * from[1];
    out[3] = dw * from[3] + dz * from[0];
}

// An edit with nothing left in it goes.
void Prune(Document* doc, const NativeEditorPlaced& p) {
    if (p.clone >= 0) {
        return;  // a clone keeps its place (and its edit) until it's removed
    }
    const Edit* e = doc->Find(p.index);
    if (e != nullptr && !e->move && !e->erase && e->sets.empty() && e->note.empty() && !e->light) {
        doc->Revert(p.index);
    }
}

void MoveTo(Document* doc, const NativeEditorPlaced& p, Vec pos, const float orientation[4], uint32_t key) {
    doc->Checkpoint(key);
    Edit& e = doc->EditFor(p);
    float q[4];
    std::memcpy(q, orientation, sizeof(q));
    e.move = true;
    e.position[0] = pos.x;
    e.position[1] = pos.y;
    e.position[2] = pos.z;
    std::memcpy(e.orientation, q, sizeof(q));
}

void ToggleDelete(Document* doc, const NativeEditorPlaced& p) {
    doc->Checkpoint();
    Edit& e = doc->EditFor(p);
    e.erase = !e.erase;
    Prune(doc, p);
}

const frontline::overlay::Set* FindSet(const Edit* e, int offset) {
    if (e == nullptr) {
        return nullptr;
    }
    for (const auto& s : e->sets) {
        if (s.offset == offset) {
            return &s;
        }
    }
    return nullptr;
}

void SetValue(Document* doc, const NativeEditorPlaced& p, int offset, int width, uint32_t value, const char* name) {
    doc->Checkpoint(0x80000000u | (uint32_t)p.index << 12 | (uint32_t)offset);
    Edit& e = doc->EditFor(p);
    for (auto& s : e.sets) {
        if (s.offset == offset) {
            s.width = width;
            s.value = value;
            return;
        }
    }
    frontline::overlay::Set s;
    s.offset = offset;
    s.width = width;
    s.value = value;
    s.field = name;
    e.sets.push_back(s);
}

void ClearValue(Document* doc, const NativeEditorPlaced& p, int offset) {
    doc->Checkpoint();
    Edit& e = doc->EditFor(p);
    for (size_t i = 0; i < e.sets.size(); i++) {
        if (e.sets[i].offset == offset) {
            e.sets.erase(e.sets.begin() + (long)i);
            break;
        }
    }
    Prune(doc, p);
}

// ---- The free camera's controls

void ControlCamera(const NativeEditorFrame* f) {
    ImGuiIO& io = ImGui::GetIO();
    static bool looking;
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Right) && !io.WantCaptureMouse) {
        looking = true;
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
        looking = false;
    }
    if (looking) {
        constexpr float kRadiansPerPoint = 0.004f;
        g_cam.yaw -= io.MouseDelta.x * kRadiansPerPoint;
        g_cam.pitch = std::clamp(g_cam.pitch - io.MouseDelta.y * kRadiansPerPoint, -kMaxPitch, kMaxPitch);
    }
    if (!io.WantCaptureMouse && io.MouseWheel != 0) {
        g_cam.speed = std::clamp(g_cam.speed * std::pow(1.2f, io.MouseWheel), 0.5f, 400.0f);
    }
    if (!io.WantTextInput) {
        Vec move{0, 0, 0};
        Vec fwd = Forward(g_cam), right = Right(g_cam);
        if (ImGui::IsKeyDown(ImGuiKey_W)) move = move + fwd;
        if (ImGui::IsKeyDown(ImGuiKey_S)) move = move - fwd;
        if (ImGui::IsKeyDown(ImGuiKey_D)) move = move + right;
        if (ImGui::IsKeyDown(ImGuiKey_A)) move = move - right;
        if (ImGui::IsKeyDown(ImGuiKey_E)) move = move + Vec{0, 0, 1};
        if (ImGui::IsKeyDown(ImGuiKey_Q)) move = move - Vec{0, 0, 1};
        float len = Length(move);
        if (len > 0) {
            float speed = g_cam.speed * (io.KeyShift ? 4.0f : 1.0f);
            g_cam.pos = g_cam.pos + move * (speed * io.DeltaTime / len);
        }
    }
    (void)f;
}

// ---- Clones (E3): copies of placed objects, new records once applied

std::vector<int> g_cloneRecord;  // this frame: each clone ordinal's record, or -1 while it's pending
bool g_stamping;                 // clicks in the picture place copies of g_stamp
NativeEditorPlaced g_stamp;
int g_sprayCount = 10;
float g_sprayRadius = 6;
bool g_sprayFacing = true;  // spray copies face random ways

void MapClones(const NativeEditorFrame* f, const Document* doc) {
    g_cloneRecord.assign(doc != nullptr ? doc->NumClones() : 0, -1);
    for (int i = 0; i < f->numPlaced; i++) {
        int o = f->placed[i].clone;
        if (o >= 0 && o < (int)g_cloneRecord.size()) {
            g_cloneRecord[o] = f->placed[i].index;
        }
    }
}

bool ClonePending(const Document* doc, int ordinal) {
    const Edit* c = doc != nullptr ? doc->Clone(ordinal) : nullptr;
    return c != nullptr && !c->erase && (ordinal >= (int)g_cloneRecord.size() || g_cloneRecord[ordinal] < 0);
}

// A pending clone as a placed object: its source's, at the clone's place.
bool PendingClone(const NativeEditorFrame* f, const Document* doc, int ordinal, NativeEditorPlaced* out) {
    const Edit* c = doc != nullptr ? doc->Clone(ordinal) : nullptr;
    const NativeEditorPlaced* source = c != nullptr ? FindPlaced(f, c->record) : nullptr;
    if (source == nullptr) {
        return false;
    }
    *out = *source;
    out->clone = ordinal;
    out->scriptState = -1;
    std::memcpy(out->position, c->position, sizeof(out->position));
    std::memcpy(out->orientation, c->orientation, sizeof(out->orientation));
    return true;
}

void SelectClone(const Document* doc, int ordinal) {
    const Edit* c = doc->Clone(ordinal);
    g_selKind = Selected::Clone;
    g_selClone = ordinal;
    g_selectedRecord.store(c != nullptr ? c->record : -1);  // its source's bytes
}

// The selected placed object (a record, or a pending clone standing in as one).
bool SelectedPlaced(const NativeEditorFrame* f, const Document* doc, NativeEditorPlaced* out) {
    if (g_selKind == Selected::Clone) {
        return PendingClone(f, doc, g_selClone, out);
    }
    if (g_selKind == Selected::Placed) {
        if (const NativeEditorPlaced* p = FindPlaced(f, g_selectedRecord.load())) {
            *out = *p;
            return true;
        }
    }
    return false;
}

int CloneAt(Document* doc, const NativeEditorPlaced& source, Vec pos, const float orientation[4]) {
    float position[3] = {pos.x, pos.y, pos.z};
    return doc->AddClone(source, position, orientation);
}

void Spray(Document* doc, const NativeEditorPlaced& source, Vec center, const float orientation[4]) {
    doc->Checkpoint();
    for (int i = 0; i < g_sprayCount; i++) {
        // Even over the disc: sqrt of a uniform radius.
        float angle = (float)std::rand() / RAND_MAX * 6.2831853f;
        float radius = std::sqrt((float)std::rand() / RAND_MAX) * g_sprayRadius;
        Vec at = center + Vec{std::cos(angle) * radius, std::sin(angle) * radius, 0};
        float q[4];
        if (g_sprayFacing) {
            TurnTo(orientation, (float)std::rand() / RAND_MAX * 360.0f - 180.0f, q);
        } else {
            std::memcpy(q, orientation, sizeof(q));
        }
        CloneAt(doc, source, at, q);
    }
}

// Where the pointer's ray meets the plane z = `height` (the stamp's).
bool PointOnPlane(const NativeEditorFrame* f, const PictureRect& pic, ImVec2 at, float height, Vec* out) {
    if (!pic.valid || f->projX == 0 || f->projY == 0) {
        return false;
    }
    float nx = (at.x - pic.x) / pic.w * 2 - 1, ny = 1 - (at.y - pic.y) / pic.h * 2;
    Vec eye{nx / f->projX, ny / f->projY, -1};
    const float(*v)[4] = f->view;
    // World direction: the view's rotation transposed.
    Vec dir{v[0][0] * eye.x + v[1][0] * eye.y + v[2][0] * eye.z, v[0][1] * eye.x + v[1][1] * eye.y + v[2][1] * eye.z,
            v[0][2] * eye.x + v[1][2] * eye.y + v[2][2] * eye.z};
    Vec from = ViewPosition(f);
    if (std::fabs(dir.z) < 1e-5f) {
        return false;
    }
    float t = (height - from.z) / dir.z;
    if (t <= 0 || t > 2000) {
        return false;
    }
    *out = from + dir * t;
    return true;
}

// ---- The gizmo on the selected placed object

void DrawGizmo(const NativeEditorFrame* f, const PictureRect& pic, Document* doc) {
    if (!pic.valid || g_gizmo == Gizmo::Select) {
        return;
    }
    NativeEditorPlaced selected;
    if (!SelectedPlaced(f, doc, &selected) || selected.type == 0) {
        return;
    }
    const NativeEditorPlaced* p = &selected;
    // The world to eye, and a projection with the frame's scales, as
    // column-major OpenGL matrices.
    float view[16] = {0}, proj[16] = {0}, object[16] = {0};
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 4; c++) {
            view[c * 4 + r] = f->view[r][c];
        }
    }
    view[15] = 1;
    const float zn = 0.1f, zf = 2000.0f;
    proj[0] = f->projX;
    proj[5] = f->projY;
    proj[10] = -(zf + zn) / (zf - zn);
    proj[11] = -1;
    proj[14] = -2 * zf * zn / (zf - zn);
    Vec pos = PendingPosition(doc, *p);
    const float* q = PendingOrientation(doc, *p);
    float yaw = Yaw(q) / 57.29578f;
    object[0] = std::cos(yaw);
    object[1] = std::sin(yaw);
    object[4] = -std::sin(yaw);
    object[5] = std::cos(yaw);
    object[10] = 1;
    object[12] = pos.x;
    object[13] = pos.y;
    object[14] = pos.z;
    object[15] = 1;

    ImGuizmo::SetOrthographic(false);
    ImGuizmo::SetDrawlist(ImGui::GetBackgroundDrawList());
    ImGuizmo::SetRect(pic.x, pic.y, pic.w, pic.h);
    ImGuizmo::OPERATION op = g_gizmo == Gizmo::Move ? ImGuizmo::TRANSLATE : ImGuizmo::ROTATE_Z;
    if (ImGuizmo::Manipulate(view, proj, op, ImGuizmo::WORLD, object)) {
        float turned[4];
        TurnTo(q, std::atan2(object[1], object[0]) * 57.29578f, turned);
        // One undo step a drag.
        MoveTo(doc, *p, Vec{object[12], object[13], object[14]}, turned,
               0x40000000u | (uint32_t)(p->clone >= 0 ? 0x8000 + p->clone : p->index));
    }
}

// ---- Markers

void DrawMarkers(const NativeEditorFrame* f, const PictureRect& pic) {
    if (!pic.valid || frontline::editor::PickingShine()) {  // (they'd hide the surfaces, and take the clicks)
        return;
    }
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    ImGuiIO& io = ImGui::GetIO();
    draw->PushClipRect(ImVec2(pic.x, pic.y), ImVec2(pic.x + pic.w, pic.y + pic.h), true);

    // What's under the pointer: the nearest marker within reach.
    const bool pointerFree = !io.WantCaptureMouse && !ImGuizmo::IsOver() && !ImGuizmo::IsUsing();
    const Document* doc = DocumentOf(f);
    float hoverDist = 9.0f;
    int hoverPlaced = -1, hoverLive = -1, hoverClone = -1;
    ImVec2 hoverAt;

    if (g_showPlaced) {
        for (int i = 0; i < f->numPlaced; i++) {
            const NativeEditorPlaced& p = f->placed[i];
            if (!PlacedShown(p)) {
                continue;
            }
            Projected pr = Project(f, pic, V(p.position));
            if (!pr.visible || pr.depth > g_maxDistance) {
                continue;
            }
            float r = std::clamp(60.0f / pr.depth, 2.5f, 7.0f);
            bool selected = g_selKind == Selected::Placed && g_selectedRecord.load() == p.index;
            draw->AddCircle(pr.at, r, TypeColor(p.type), 12, selected ? 2.5f : 1.5f);
            if (selected) {
                draw->AddCircle(pr.at, r + 5, IM_COL32(255, 255, 255, 255), 16, 2.0f);
            }
            if (const Edit* e = doc != nullptr ? doc->FindFor(p) : nullptr) {
                if (e->erase) {
                    const ImU32 red = IM_COL32(255, 60, 60, 255);
                    draw->AddLine(ImVec2(pr.at.x - r - 2, pr.at.y - r - 2), ImVec2(pr.at.x + r + 2, pr.at.y + r + 2),
                                  red, 2.5f);
                    draw->AddLine(ImVec2(pr.at.x - r - 2, pr.at.y + r + 2), ImVec2(pr.at.x + r + 2, pr.at.y - r - 2),
                                  red, 2.5f);
                }
                if (e->move && Length(V(e->position) - V(p.position)) > 0.01f) {
                    // Where it will be: a diamond, joined to where it is.
                    Projected to = Project(f, pic, V(e->position));
                    if (to.visible) {
                        const ImU32 cyan = IM_COL32(80, 230, 255, 255);
                        float d = r + 2;
                        draw->AddQuad(ImVec2(to.at.x, to.at.y - d), ImVec2(to.at.x + d, to.at.y),
                                      ImVec2(to.at.x, to.at.y + d), ImVec2(to.at.x - d, to.at.y), cyan, 2.0f);
                        draw->AddLine(pr.at, to.at, IM_COL32(80, 230, 255, 140), 1.0f);
                    }
                }
            }
            if (g_showLabels || selected) {
                char label[64];
                std::snprintf(label, sizeof(label), "%d %s", p.index, p.script[0] ? p.script : TypeName(p.type));
                draw->AddText(ImVec2(pr.at.x + r + 3, pr.at.y - 7), IM_COL32(255, 255, 255, 220), label);
            }
            if (pointerFree) {
                float d = std::hypot(pr.at.x - io.MousePos.x, pr.at.y - io.MousePos.y);
                if (d < hoverDist) {
                    hoverDist = d;
                    hoverPlaced = i;
                    hoverLive = -1;
                    hoverClone = -1;
                    hoverAt = pr.at;
                }
            }
        }
    }
    // Clones not applied yet: a cyan cross where each will be.
    if (g_showPlaced && doc != nullptr) {
        for (int o = 0; o < doc->NumClones(); o++) {
            if (!ClonePending(doc, o)) {
                continue;
            }
            Projected pr = Project(f, pic, V(doc->Clone(o)->position));
            if (!pr.visible || pr.depth > g_maxDistance) {
                continue;
            }
            float r = std::clamp(60.0f / pr.depth, 3.0f, 7.0f);
            const ImU32 cyan = IM_COL32(80, 230, 255, 255);
            draw->AddLine(ImVec2(pr.at.x - r, pr.at.y), ImVec2(pr.at.x + r, pr.at.y), cyan, 2.0f);
            draw->AddLine(ImVec2(pr.at.x, pr.at.y - r), ImVec2(pr.at.x, pr.at.y + r), cyan, 2.0f);
            if (g_selKind == Selected::Clone && g_selClone == o) {
                draw->AddCircle(pr.at, r + 5, IM_COL32(255, 255, 255, 255), 16, 2.0f);
            }
            if (pointerFree) {
                float d = std::hypot(pr.at.x - io.MousePos.x, pr.at.y - io.MousePos.y);
                if (d < hoverDist) {
                    hoverDist = d;
                    hoverClone = o;
                    hoverPlaced = -1;
                    hoverLive = -1;
                    hoverAt = pr.at;
                }
            }
        }
    }
    const NativeEditorLive* selectedLive = g_selKind == Selected::Live ? FindSelectedLive(f) : nullptr;
    if (g_showLive) {
        for (int i = 0; i < f->numLive; i++) {
            const NativeEditorLive& l = f->live[i];
            Projected pr = Project(f, pic, V(l.position));
            if (!pr.visible || pr.depth > g_maxDistance * 2) {
                continue;
            }
            float r = std::clamp(80.0f / pr.depth, 3.0f, 8.0f);
            ImU32 color = TeamColor(l.team, l.alive != 0);
            if (l.kind == NATIVE_EDITOR_LIVE_SOLDIER) {
                draw->AddCircleFilled(pr.at, r, color, 12);
            } else {
                draw->AddRectFilled(ImVec2(pr.at.x - r, pr.at.y - r), ImVec2(pr.at.x + r, pr.at.y + r), color);
            }
            draw->AddCircle(pr.at, r, IM_COL32(0, 0, 0, 200), 12, 1.0f);
            if (&l == selectedLive) {
                draw->AddCircle(pr.at, r + 5, IM_COL32(255, 255, 255, 255), 16, 2.0f);
                if (l.hasTarget) {
                    Projected t = Project(f, pic, V(l.targetPosition));
                    if (t.visible) {
                        draw->AddLine(pr.at, t.at, IM_COL32(255, 80, 80, 200), 1.5f);
                    }
                }
            }
            if (pointerFree) {
                float d = std::hypot(pr.at.x - io.MousePos.x, pr.at.y - io.MousePos.y);
                if (d < hoverDist) {
                    hoverDist = d;
                    hoverLive = i;
                    hoverPlaced = -1;
                    hoverClone = -1;
                    hoverAt = pr.at;
                }
            }
        }
    }
    draw->PopClipRect();

    if (g_stamping && pointerFree) {
        // Placing copies: the click places one where the pointer meets the stamp's height.
        Vec at;
        if (PointOnPlane(f, pic, io.MousePos, g_stamp.position[2], &at)) {
            Projected pr = Project(f, pic, at);
            if (pr.visible) {
                draw->AddCircle(pr.at, 6, IM_COL32(80, 230, 255, 200), 16, 1.5f);
            }
            ImGui::SetTooltip("Click to place a copy of #%d (Esc stops)", g_stamp.index);
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && doc != nullptr) {
                Document* writable = const_cast<Document*>(doc);
                writable->Checkpoint();
                CloneAt(writable, g_stamp, at, g_stamp.orientation);
            }
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            g_stamping = false;
        }
        return;
    }
    if (hoverPlaced >= 0 || hoverLive >= 0 || hoverClone >= 0) {
        ImGui::BeginTooltip();
        if (hoverClone >= 0) {
            ImGui::Text("Clone %d of #%d (not applied yet)", hoverClone, doc->Clone(hoverClone)->record);
        } else if (hoverPlaced >= 0) {
            const NativeEditorPlaced& p = f->placed[hoverPlaced];
            const char* kind = KindName(p.kind);
            ImGui::Text("#%d %s", p.index, TypeName(p.type));
            ImGui::Text("%s", p.script[0] ? p.script : "(no script)");
            if (kind != nullptr) {
                ImGui::Text("%s", kind);
            }
        } else {
            const NativeEditorLive& l = f->live[hoverLive];
            ImGui::Text("%s (live) %s", LiveKindName(l.kind), l.alive ? "" : "dead");
            ImGui::Text("%s", l.script);
            ImGui::Text("record #%d, %s, health %d", l.trigger, TeamName(l.team), l.health);
        }
        ImGui::EndTooltip();
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            if (hoverClone >= 0) {
                SelectClone(doc, hoverClone);
            } else if (hoverPlaced >= 0) {
                SelectPlaced(f->placed[hoverPlaced].index);
            } else {
                SelectLive(f->live[hoverLive]);
            }
        }
    } else if (pointerFree && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        SelectPlaced(-1);
    }
}

// ---- Panels

void MainWindow(const NativeEditorFrame* f) {
    ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Editor", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::End();
        return;
    }
    if (f != nullptr) {
        ImGui::Text("Stage %d_%d: %d placed, %d live%s", f->mission, f->stage, f->numPlaced, f->numLive,
                    f->frozen ? ", frozen" : "");
    } else {
        ImGui::TextDisabled("No level drawn yet");
    }
    bool freeze = g_freeze.load();
    if (ImGui::Checkbox("Freeze game", &freeze)) {
        g_freeze.store(freeze);
    }
    ImGui::SameLine();
    bool freeCam = g_freeCamera.load();
    if (ImGui::Checkbox("Free camera", &freeCam)) {
        g_freeCamera.store(freeCam);
    }
    ImGui::SameLine();
    if (ImGui::Button("Camera to game's") && f != nullptr) {
        CameraFromGame(f);
    }
    ImGui::SliderFloat("Speed", &g_cam.speed, 0.5f, 400.0f, "%.1f u/s", ImGuiSliderFlags_Logarithmic);
    ImGui::Text("Camera %.1f %.1f %.1f, yaw %.0f, pitch %.0f", g_cam.pos.x, g_cam.pos.y, g_cam.pos.z,
                g_cam.yaw * 57.29578f, g_cam.pitch * 57.29578f);
    if (ImGui::CollapsingHeader("Markers")) {
        ImGui::Checkbox("Placed", &g_showPlaced);
        ImGui::SameLine();
        ImGui::Checkbox("Live", &g_showLive);
        ImGui::SameLine();
        ImGui::Checkbox("Labels", &g_showLabels);
        ImGui::SliderFloat("Distance", &g_maxDistance, 10, 1000, "%.0f", ImGuiSliderFlags_Logarithmic);
        for (int t = 1; t < 16; t++) {
            ImGui::PushStyleColor(ImGuiCol_Text, TypeColor(t));
            ImGui::Checkbox(TypeName(t), &g_typeShown[t]);
            ImGui::PopStyleColor();
            if (t % 4 != 0) {
                ImGui::SameLine(t % 4 * 110.0f);
            }
        }
        ImGui::NewLine();
    }
    if (Document* doc = DocumentOf(f)) {
        ImGui::SeparatorText("Overlay");
        ImGui::Text("%d_%d: %d edited record(s)%s%s", f->mission, f->stage, doc->Count(),
                    doc->Dirty() ? ", unsaved" : "", doc->Pending() ? ", not applied" : "");
        ImGui::BeginDisabled(!doc->Dirty());
        if (ImGui::Button("Save")) {
            doc->Save();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(!doc->Dirty() && !doc->Pending());
        if (ImGui::Button("Apply (restart stage)")) {
            if (doc->Save()) {
                frontline::editor::RestartStage(f->mission, f->stage, f->difficulty);
                doc->status += "; restarting the stage";
            }
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(!doc->CanUndo());
        if (ImGui::Button("Undo")) {
            doc->Undo();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(!doc->CanRedo());
        if (ImGui::Button("Redo")) {
            doc->Redo();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(!doc->Dirty());
        if (ImGui::Button("Revert")) {
            doc->Checkpoint();
            doc->RevertAll();
        }
        ImGui::EndDisabled();
        int gizmo = (int)g_gizmo;
        ImGui::RadioButton("Select", &gizmo, (int)Gizmo::Select);
        ImGui::SameLine();
        ImGui::RadioButton("Move (T)", &gizmo, (int)Gizmo::Move);
        ImGui::SameLine();
        ImGui::RadioButton("Turn (R)", &gizmo, (int)Gizmo::Rotate);
        g_gizmo = (Gizmo)gizmo;
        if (!doc->status.empty()) {
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 380);
            ImGui::TextDisabled("%s", doc->status.c_str());
            ImGui::PopTextWrapPos();
        }
        if (ImGui::CollapsingHeader("Limits")) {
            auto limit = [](const char* name, int used, int capacity) {
                float full = capacity > 0 ? (float)used / capacity : 0;
                ImVec4 color = full >= 0.9f ? ImVec4(1, 0.35f, 0.35f, 1)
                               : full >= 0.7f ? ImVec4(1, 0.7f, 0.3f, 1)
                                              : ImGui::GetStyleColorVec4(ImGuiCol_Text);
                ImGui::TextColored(color, "%-20s %5d / %d", name, used, capacity);
            };
            limit("Placed objects", f->numPlaced, f->maxRecords);
            ImGui::SameLine();
            ImGui::TextDisabled("(%d disc, %d clones)", f->discRecords, f->numPlaced - f->discRecords);
            limit("Soldiers alive", f->activeSoldiers, f->maxActiveSoldiers);
            ImGui::SameLine();
            ImGui::TextDisabled("(the level's own cap: %d)", f->levelMaxActiveSoldiers);
            limit("Soldier/tank pool", f->actorsUsed, f->actorsCapacity);
            limit("Object slots", f->factorySlots - f->factoryFree, f->factorySlots);
            limit("Script objects", f->scriptObjectsUsed, f->scriptObjectsCapacity);
            limit("Draw list KB (peak)", f->renderListPeak / 1024, f->renderListCapacity / 1024);
            limit("Animated lights", f->animLightsUsed, f->animLightsCapacity);
            static const char* const kPools[3] = {"Script memory S", "Script memory M", "Script memory L"};
            for (int i = 0; i < 3; i++) {
                limit(kPools[i], f->scriptPoolUsed[i], f->scriptPoolCapacity[i]);
            }
            int max = doc->MaxActiveSoldiers();
            ImGui::SetNextItemWidth(120);
            if (ImGui::InputInt("Soldiers alive at once (overlay; 0: the level's)", &max, 1, 10)) {
                doc->Checkpoint(0x04000000u);
                doc->SetMaxActiveSoldiers(std::clamp(max, 0, NATIVE_MAX_ACTORS));
            }
        }
    }
    ImGui::TextDisabled("Right-drag look, WASD move, E/Q up/down, Shift faster,\n"
                        "wheel speed, click a marker to select. F1 closes.\n"
                        "Cmd+S save, Cmd+Z undo, Cmd+Shift+Z redo, Delete removes.");
    ImGui::End();
}

void ObjectsWindow(const NativeEditorFrame* f) {
    ImGui::SetNextWindowPos(ImVec2(12, 360), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(520, 380), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Objects")) {
        ImGui::End();
        return;
    }
    if (f == nullptr) {
        ImGui::TextDisabled("No level drawn yet");
        ImGui::End();
        return;
    }
    ImGui::SetNextItemWidth(200);
    ImGui::InputTextWithHint("##filter", "filter: script, type, kind, #", g_filter, sizeof(g_filter));
    ImGui::SameLine();
    ImGui::Checkbox("Hide type 0", &g_hideNone);
    Vec cam = ViewPosition(f);
    const Document* doc = DocumentOf(f);
    static bool editedOnly;
    ImGui::SameLine();
    ImGui::Checkbox("Edited only", &editedOnly);
    const ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerV |
                                  ImGuiTableFlags_Resizable;
    if (ImGui::BeginTabBar("objects")) {
        if (ImGui::BeginTabItem("Placed")) {
            std::vector<int> rows;
            rows.reserve(f->numPlaced);
            for (int i = 0; i < f->numPlaced; i++) {
                const bool edited = doc != nullptr && doc->FindFor(f->placed[i]) != nullptr;
                if (editedOnly ? edited : PlacedShown(f->placed[i]) && PlacedMatches(f->placed[i])) {
                    rows.push_back(i);
                }
            }
            std::vector<int> pending;
            if (doc != nullptr) {
                for (int o = 0; o < doc->NumClones(); o++) {
                    if (ClonePending(doc, o)) {
                        pending.push_back(o);
                    }
                }
            }
            ImGui::TextDisabled("%zu of %d, and %zu clone(s) not applied yet", rows.size(), f->numPlaced,
                                pending.size());
            if (ImGui::BeginTable("placed", 6, flags)) {
                ImGui::TableSetupScrollFreeze(0, 1);
                ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 40);
                ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed, 72);
                ImGui::TableSetupColumn("Kind", ImGuiTableColumnFlags_WidthFixed, 110);
                ImGui::TableSetupColumn("Script");
                ImGui::TableSetupColumn("Team", ImGuiTableColumnFlags_WidthFixed, 50);
                ImGui::TableSetupColumn("Dist", ImGuiTableColumnFlags_WidthFixed, 50);
                ImGui::TableHeadersRow();
                ImGuiListClipper clipper;
                clipper.Begin((int)rows.size());
                while (clipper.Step()) {
                    for (int r = clipper.DisplayStart; r < clipper.DisplayEnd; r++) {
                        const NativeEditorPlaced& p = f->placed[rows[r]];
                        ImGui::TableNextRow();
                        ImGui::TableNextColumn();
                        char id[24];
                        const Edit* edited = doc != nullptr ? doc->FindFor(p) : nullptr;
                        std::snprintf(id, sizeof(id), "%s%d##p", edited == nullptr ? "" : edited->erase ? "x " : "* ",
                                      p.index);
                        bool selected = g_selKind == Selected::Placed && g_selectedRecord.load() == p.index;
                        if (ImGui::Selectable(id, selected,
                                              ImGuiSelectableFlags_SpanAllColumns |
                                                  ImGuiSelectableFlags_AllowDoubleClick)) {
                            SelectPlaced(p.index);
                            if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                                FlyTo(V(p.position));
                            }
                        }
                        ImGui::TableNextColumn();
                        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(TypeColor(p.type)), "%s",
                                           TypeName(p.type));
                        ImGui::TableNextColumn();
                        if (const char* kind = KindName(p.kind)) {
                            ImGui::TextUnformatted(kind);
                        } else if (p.kind != 0) {
                            ImGui::Text("%08X", p.kind);
                        }
                        ImGui::TableNextColumn();
                        ImGui::TextUnformatted(p.script);
                        ImGui::TableNextColumn();
                        ImGui::TextUnformatted(TeamName(p.team));
                        ImGui::TableNextColumn();
                        ImGui::Text("%.0f", Length(V(p.position) - cam));
                    }
                }
                for (int o : pending) {
                    const Edit* c = doc->Clone(o);
                    const NativeEditorPlaced* source = FindPlaced(f, c->record);
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    char id[24];
                    std::snprintf(id, sizeof(id), "+%d##c", o);
                    if (ImGui::Selectable(id, g_selKind == Selected::Clone && g_selClone == o,
                                          ImGuiSelectableFlags_SpanAllColumns |
                                              ImGuiSelectableFlags_AllowDoubleClick)) {
                        SelectClone(doc, o);
                        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                            FlyTo(V(c->position));
                        }
                    }
                    ImGui::TableNextColumn();
                    ImGui::TextColored(ImVec4(0.3f, 0.9f, 1, 1), "%s", source != nullptr ? TypeName(source->type) : "?");
                    ImGui::TableNextColumn();
                    ImGui::Text("clone of #%d", c->record);
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(source != nullptr ? source->script : "");
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(source != nullptr ? TeamName(source->team) : "");
                    ImGui::TableNextColumn();
                    ImGui::Text("%.0f", Length(V(c->position) - cam));
                }
                ImGui::EndTable();
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Live")) {
            ImGui::TextDisabled("%d live objects", f->numLive);
            if (ImGui::BeginTable("live", 6, flags)) {
                ImGui::TableSetupScrollFreeze(0, 1);
                ImGui::TableSetupColumn("Kind", ImGuiTableColumnFlags_WidthFixed, 60);
                ImGui::TableSetupColumn("Record", ImGuiTableColumnFlags_WidthFixed, 55);
                ImGui::TableSetupColumn("Script");
                ImGui::TableSetupColumn("Team", ImGuiTableColumnFlags_WidthFixed, 50);
                ImGui::TableSetupColumn("Health", ImGuiTableColumnFlags_WidthFixed, 55);
                ImGui::TableSetupColumn("Dist", ImGuiTableColumnFlags_WidthFixed, 50);
                ImGui::TableHeadersRow();
                const NativeEditorLive* selectedLive = g_selKind == Selected::Live ? FindSelectedLive(f) : nullptr;
                for (int i = 0; i < f->numLive; i++) {
                    const NativeEditorLive& l = f->live[i];
                    if (!Matches(l.script) && !Matches(LiveKindName(l.kind))) {
                        continue;
                    }
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    char id[24];
                    std::snprintf(id, sizeof(id), "%s##l%d", LiveKindName(l.kind), i);
                    if (ImGui::Selectable(id, &l == selectedLive,
                                          ImGuiSelectableFlags_SpanAllColumns |
                                              ImGuiSelectableFlags_AllowDoubleClick)) {
                        SelectLive(l);
                        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                            FlyTo(V(l.position));
                        }
                    }
                    ImGui::TableNextColumn();
                    ImGui::Text("%d", l.trigger);
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(l.script);
                    ImGui::TableNextColumn();
                    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(TeamColor(l.team, l.alive != 0)), "%s",
                                       l.alive ? TeamName(l.team) : "dead");
                    ImGui::TableNextColumn();
                    ImGui::Text("%d", l.health);
                    ImGui::TableNextColumn();
                    ImGui::Text("%.0f", Length(V(l.position) - cam));
                }
                ImGui::EndTable();
            }
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::End();
}

// The record's core fields by offset (tools/bpd.py's CORE_FIELDS).
struct Field {
    int offset;
    char format;  // I unsigned, i signed, h s16, B u8, f float
    const char* name;
};
const Field kCoreFields[] = {
    {0x08, 'I', "word08"},       {0x2C, 'h', "p8 shape"},      {0x2E, 'x', "p9 extent0"},
    {0x30, 'x', "p10 extent1"},  {0x32, 'x', "p11 extent2"},   {0x34, 'B', "flags (p18, p20)"},
    {0x36, 'h', "p0 category"},  {0x38, 'h', "p2"},            {0x3A, 'h', "p19"},
    {0x3C, 'h', "p21"},          {0x50, 'I', "p7 creates"},
};
const Field kSoldierFields[] = {
    {0x70, 'B', "p22"},          {0x71, 'B', "drop type"},     {0x73, 'B', "skill"},
    {0x75, 'B', "aim time"},     {0x79, 'B', "search delay"},  {0x7E, 'x', "range"},
    {0x80, 'x', "sight"},        {0x82, 'x', "hearing"},       {0x90, 'i', "drop id"},
};

// Animated lights (type 14; MOH_animatedLight_Struct): the radius, and how
// the color frames play (0 once, then gone: lights made by id; 1 loop; 2
// ping-pong). Their colors are behind pointers: "Steady color" replaces them.
const Field kLightFields[] = {
    {0x2E, 'x', "radius"}, {0x48, 'I', "id"}, {0x70, 'B', "mode"}, {0x72, 'h', "frames"},
};
// Fog records (type 15): what the FogParams script reads as its properties
// 22-26 (it hands them to SetFogParams).
const Field kFogFields[] = {
    {0x78, 'f', "p22 start"}, {0x7C, 'f', "p23 end"},   {0x70, 'h', "p24 red"},
    {0x72, 'h', "p25 green"}, {0x74, 'h', "p26 blue"},
};

int WidthOf(char format) { return format == 'B' ? 1 : format == 'h' || format == 'x' ? 2 : 4; }

// A field's value as the overlay will leave it: the edit's, else the record's.
bool FieldValue(const NativeEditorFrame* f, const Edit* e, const NativeEditorPlaced& p, const Field& field,
                uint32_t* raw) {
    if (const frontline::overlay::Set* s = FindSet(e, field.offset)) {
        *raw = s->value;
        return true;
    }
    int width = WidthOf(field.format);
    if (f->selected != p.index || field.offset + width > f->selectedSize) {
        return false;
    }
    uint32_t v = 0;
    std::memcpy(&v, f->selectedBytes + field.offset, (size_t)width);
    *raw = v;
    return true;
}

void EditField(const NativeEditorFrame* f, Document* doc, const NativeEditorPlaced& p, const Field& field) {
    const int width = WidthOf(field.format);
    const Edit* e = doc->FindFor(p);
    uint32_t raw;
    if (field.offset + width > p.size || !FieldValue(f, e, p, field, &raw)) {
        return;
    }
    const bool edited = FindSet(e, field.offset) != nullptr;
    // The loader refuses the header (below 0x2C); edits elsewhere are allowed.
    const bool editable = field.offset >= 0x2C && p.type != 0;
    ImGui::PushID(field.offset);
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::Text("%02X", field.offset);
    ImGui::TableNextColumn();
    if (edited) {
        ImGui::TextColored(ImVec4(0.3f, 0.9f, 1, 1), "%s", field.name);
    } else {
        ImGui::TextUnformatted(field.name);
    }
    ImGui::TableNextColumn();
    ImGui::SetNextItemWidth(130);
    ImGui::BeginDisabled(!editable);
    switch (field.format) {
    case 'B': {
        int v = (int)(raw & 0xFF);
        if (ImGui::InputInt("##v", &v, 1, 10) && editable) {
            SetValue(doc, p, field.offset, 1, (uint32_t)std::clamp(v, 0, 255), field.name);
        }
        break;
    }
    case 'h': {
        int v = (int16_t)(raw & 0xFFFF);
        if (ImGui::InputInt("##v", &v, 1, 16) && editable) {
            SetValue(doc, p, field.offset, 2, (uint16_t)(int16_t)std::clamp(v, -32768, 32767), field.name);
        }
        break;
    }
    case 'f': {
        float v;
        std::memcpy(&v, &raw, 4);
        if (ImGui::InputFloat("##v", &v, 0.5f, 5.0f, "%.2f") && editable) {
            uint32_t bits;
            std::memcpy(&bits, &v, 4);
            SetValue(doc, p, field.offset, 4, bits, field.name);
        }
        break;
    }
    case 'x': {
        float v = (int16_t)(raw & 0xFFFF) / 16.0f;
        if (ImGui::InputFloat("##v", &v, 0.0625f, 1.0f, "%.3f") && editable) {
            int fixed = std::clamp((int)std::lround(v * 16), -32768, 32767);
            SetValue(doc, p, field.offset, 2, (uint16_t)(int16_t)fixed, field.name);
        }
        break;
    }
    default: {
        int v = (int)raw;
        if (ImGui::InputInt("##v", &v, 1, 10) && editable) {
            SetValue(doc, p, field.offset, 4, (uint32_t)v, field.name);
        }
        break;
    }
    }
    ImGui::EndDisabled();
    if (edited) {
        ImGui::SameLine();
        if (ImGui::SmallButton("x")) {
            ClearValue(doc, p, field.offset);
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Back to the record's own value");
        }
    }
    ImGui::PopID();
}

void EditPlacement(const NativeEditorFrame* f, Document* doc, const NativeEditorPlaced& p) {
    const Edit* e = doc->FindFor(p);
    const bool editable = p.type != 0;
    if (e != nullptr) {
        // The game checks each edit against its record and skips one made
        // for other data. A different class always means that (a position
        // check here would misfire on a record moved again since Apply).
        const bool matches = e->classCRC == p.classCRC;
        if (!matches) {
            ImGui::TextColored(ImVec4(1, 0.7f, 0.3f, 1), "This edit was made for other data (class %08X at\n"
                                                         "%.2f %.2f %.2f): the game skips it.",
                               e->classCRC, e->at[0], e->at[1], e->at[2]);
        } else if (e->erase) {
            ImGui::TextColored(ImVec4(1, 0.35f, 0.35f, 1), "Deleted when the overlay applies");
        } else {
            ImGui::TextColored(ImVec4(0.3f, 0.9f, 1, 1), "Edited in the overlay");
        }
    } else if (p.type == 0) {
        ImGui::TextDisabled("Type 0: the game makes nothing from this record");
    }
    ImGui::BeginDisabled(!editable);
    Vec pos = PendingPosition(doc, p);
    const float* q = PendingOrientation(doc, p);
    float position[3] = {pos.x, pos.y, pos.z};
    ImGui::SetNextItemWidth(240);
    if (ImGui::DragFloat3("position", position, 0.05f, 0, 0, "%.2f") && editable) {
        MoveTo(doc, p, Vec{position[0], position[1], position[2]}, q, 0x20000000u | (uint32_t)p.index);
    }
    float yaw = Yaw(q);
    ImGui::SetNextItemWidth(240);
    if (ImGui::DragFloat("yaw", &yaw, 0.5f, -180, 180, "%.1f") && editable) {
        float turned[4];
        TurnTo(q, yaw, turned);
        MoveTo(doc, p, pos, turned, 0x10000000u | (uint32_t)p.index);
    }
    if (p.size >= 0x70) {
        // The team (p4) is a byte at 0x35.
        const Field team{0x35, 'B', "team"};
        uint32_t raw;
        if (FieldValue(f, e, p, team, &raw)) {
            int t = (int)(raw & 0xFF);
            ImGui::SetNextItemWidth(240);
            if (ImGui::Combo("team", &t, "- (neutral)\0allied\0enemy\0") && editable) {
                SetValue(doc, p, 0x35, 1, (uint32_t)t, "team");
            }
        }
    }
    const char* deleteLabel = p.clone >= 0 ? (e != nullptr && e->erase ? "Restore clone" : "Remove clone")
                                           : (e != nullptr && e->erase ? "Undelete" : "Delete");
    if (ImGui::Button(deleteLabel)) {
        ToggleDelete(doc, p);
    }
    ImGui::EndDisabled();
    if (e != nullptr && p.clone < 0) {
        ImGui::SameLine();
        if (ImGui::Button("Revert this record")) {
            doc->Checkpoint();
            doc->Revert(p.index);
        }
        e = doc->FindFor(p);
    }
    // Copies (GP2: more soldiers): each a clone of this object's record.
    if (editable) {
        ImGui::SeparatorText("Copies");
        if (ImGui::Button("Clone")) {
            doc->Checkpoint();
            Vec at = pos + Right(g_cam) * 1.5f;
            SelectClone(doc, CloneAt(doc, p, at, q));
        }
        ImGui::SameLine();
        if (ImGui::Checkbox("Place by clicking", &g_stamping) && g_stamping) {
            g_stamp = p;
            g_stamp.position[0] = pos.x;
            g_stamp.position[1] = pos.y;
            g_stamp.position[2] = pos.z;
            std::memcpy(g_stamp.orientation, q, sizeof(g_stamp.orientation));
        }
        ImGui::SetNextItemWidth(70);
        ImGui::DragInt("##count", &g_sprayCount, 0.2f, 1, 100);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(90);
        ImGui::DragFloat("##radius", &g_sprayRadius, 0.1f, 0.5f, 100.0f, "r %.1f");
        ImGui::SameLine();
        ImGui::Checkbox("turn", &g_sprayFacing);
        ImGui::SameLine();
        if (ImGui::Button("Spray")) {
            Spray(doc, p, pos, q);
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%d copies around it, within the radius, at its height", g_sprayCount);
        }
    }
    if (e != nullptr) {
        char note[256];
        std::snprintf(note, sizeof(note), "%s", e->note.c_str());
        ImGui::SetNextItemWidth(240);
        if (ImGui::InputTextWithHint("note", "why (saved in the file)", note, sizeof(note))) {
            doc->Checkpoint(0x08000000u | (uint32_t)p.index);
            doc->EditFor(p).note = note;
            Prune(doc, p);
        }
    }
}

// An animated light's steady color (the overlay's "light"): one frame,
// looping, so it's made at the level's start and stays lit.
void SteadyLight(const NativeEditorFrame* f, Document* doc, const NativeEditorPlaced& p) {
    const Edit* e = doc->FindFor(p);
    bool on = e != nullptr && e->light;
    if (ImGui::Checkbox("Steady color (overlay)", &on)) {
        doc->Checkpoint();
        doc->EditFor(p).light = on;
        Prune(doc, p);
        e = doc->FindFor(p);
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Replaces the light's color frames with one color, looping:\n"
                          "it's made when the level starts and stays lit (Apply to see it).");
    }
    if (on && e != nullptr) {
        float color[3] = {e->lightColor[0] / 255.0f, e->lightColor[1] / 255.0f, e->lightColor[2] / 255.0f};
        if (ImGui::ColorEdit3("Color", color)) {
            doc->Checkpoint(0x06000000u | (uint32_t)p.index);
            Edit& ed = doc->EditFor(p);
            for (int c = 0; c < 3; c++) {
                ed.lightColor[c] = std::clamp((int)std::lround(color[c] * 255.0f), 0, 255);
            }
        }
        float intensity = e->lightIntensity;
        if (ImGui::DragFloat("Intensity", &intensity, 0.01f, 0.0f, 4.0f, "%.2f")) {
            doc->Checkpoint(0x06100000u | (uint32_t)p.index);
            doc->EditFor(p).lightIntensity = intensity;
        }
        ImGui::TextDisabled("Set the radius in Fields. Clone it to add lights.");
    }
}

const char* const kRankKeys[] = {"contractor", "grunt", "guard", "nco", "officer"};
const char* const kRankLabels[] = {"contractor", "grunt", "guard", "NCO", "officer"};

const char* RankLabel(int rank) { return rank >= 0 && rank < 5 ? kRankLabels[rank] : "unranked"; }

// One letter for the overlay: Contractor, Grunt, gUard, Nco, Officer.
const char* RankLetter(int rank) {
    static const char* const letters[] = {"C", "G", "U", "N", "O"};
    return rank >= 0 && rank < 5 ? letters[rank] : "";
}

// An enemy soldier's rank (K4): the rules' choice (what the game handed out
// at the stage's start), or one set by hand in the overlay's "ranks" block.
void RankPicker(const NativeEditorFrame* f, Document* doc, const NativeEditorPlaced& p) {
    const std::string hand = doc->RankFor(p);
    int handIndex = -1;
    for (int i = 0; i < 5; i++) {
        if (hand == kRankKeys[i]) {
            handIndex = i;
        }
    }
    char automatic[64];
    std::snprintf(automatic, sizeof(automatic), "by the rules (%s)",
                  f->selectedRank >= 0 ? RankLabel(f->selectedRank) : "none: not an enemy, or ranks are off");
    ImGui::AlignTextToFramePadding();
    if (handIndex >= 0) {
        ImGui::TextColored(ImVec4(0.3f, 0.9f, 1, 1), "rank");
    } else {
        ImGui::TextUnformatted("rank");
    }
    ImGui::SameLine(0, 52);
    ImGui::SetNextItemWidth(250);
    if (ImGui::BeginCombo("##rank", handIndex >= 0 ? kRankLabels[handIndex] : automatic)) {
        if (ImGui::Selectable(automatic, handIndex < 0) && handIndex >= 0) {
            doc->Checkpoint();
            doc->SetRank(p, "");
        }
        for (int i = 0; i < 5; i++) {
            if (ImGui::Selectable(kRankLabels[i], handIndex == i) && handIndex != i) {
                doc->Checkpoint();
                doc->SetRank(p, kRankKeys[i]);
            }
        }
        ImGui::EndCombo();
    }
    if (handIndex >= 0 && handIndex != f->selectedRank) {
        ImGui::TextDisabled("Set by hand; applies when the stage restarts (Apply).");
    }
}

// A placed soldier's patches and rank insignia (stickers_file.h): what the rules
// give his look and rank, and more sets given by hand in the overlay's
// "insignia" block.
void InsigniaPicker(const NativeEditorFrame* f, Document* doc, const NativeEditorPlaced& p) {
    // The file as it is on disk, read again for each soldier selected.
    static stickers::File s_file;
    static std::string s_error;
    static int s_for = -1, s_stage = -1;
    if (s_for != p.index || s_stage != f->mission * 10 + f->stage) {
        s_for = p.index;
        s_stage = f->mission * 10 + f->stage;
        stickers::ReadFile(s_file, s_error);
    }
    const std::vector<std::string> hand = doc->InsigniaFor(p);
    std::vector<int> rules;
    if (f->selectedBody[0] != 0) {
        rules = stickers::RuleSets(s_file, {f->selectedBody, f->selectedUniform, f->selectedLookMission,
                                            f->selectedLookStage, f->selectedRank});
    }
    std::string worn;
    for (int set : rules) {
        worn += (worn.empty() ? "" : ", ") + s_file.sets[(size_t)set].name;
    }
    std::string label = worn.empty() ? "none" : worn + " (by the rules)";
    if (!hand.empty()) {
        label = worn;
        for (const std::string& name : hand) {
            label += (label.empty() ? "" : " + ") + name;
        }
    }
    ImGui::AlignTextToFramePadding();
    if (!hand.empty()) {
        ImGui::TextColored(ImVec4(0.3f, 0.9f, 1, 1), "insignia");
    } else {
        ImGui::TextUnformatted("insignia");
    }
    ImGui::SameLine(0, 24);
    ImGui::SetNextItemWidth(250);
    if (ImGui::BeginCombo("##insignia", label.c_str(), ImGuiComboFlags_HeightLarge)) {
        if (ImGui::Selectable("only what the rules give", hand.empty()) && !hand.empty()) {
            doc->Checkpoint();
            doc->SetInsignia(p, {});
        }
        ImGui::Separator();
        std::vector<std::string> wear = hand;
        for (int i = 0; i < (int)s_file.sets.size(); i++) {
            const std::string& name = s_file.sets[(size_t)i].name;
            const auto& worn = s_file.sets[(size_t)i].stickers;
            if (!worn.empty() &&
                s_file.places[(size_t)stickers::PlaceOf(worn[0])].spot.joint == "prop") {
                continue;  // (the ammo crates')
            }
            const bool ruled = std::find(rules.begin(), rules.end(), i) != rules.end();
            const auto at = std::find(wear.begin(), wear.end(), name);
            bool on = ruled || at != wear.end();
            ImGui::BeginDisabled(ruled && at == wear.end());
            if (ImGui::Checkbox(name.c_str(), &on)) {
                if (at != wear.end()) {
                    wear.erase(at);
                } else {
                    wear.push_back(name);
                }
                doc->Checkpoint();
                doc->SetInsignia(p, wear);
            }
            ImGui::EndDisabled();
        }
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered() && f->selectedBody[0] != 0) {
        ImGui::SetTooltip("%s\n%s in %s, as in %d_%d", label.c_str(), f->selectedBody, f->selectedUniform,
                          f->selectedLookMission, f->selectedLookStage);
    }
    if (!s_error.empty()) {
        ImGui::TextColored(ImVec4(1, 0.5f, 0.4f, 1), "%s", s_error.c_str());
    }
    for (const std::string& name : hand) {
        if (stickers::SetNamed(s_file, name) < 0) {
            ImGui::TextColored(ImVec4(1, 0.5f, 0.4f, 1), "stickers.json has no \"%s\"", name.c_str());
        }
    }
    if (!hand.empty()) {
        ImGui::TextDisabled("Given by hand; seen when the stage restarts (Apply).");
    }
}

// A placed soldier's own lines (the overlay's "speech" block): lines only he
// says in this stage, when their category's moment comes, whatever the
// stage's fit tags; "only these" keeps him to them (his shouts still play);
// a voice pins his shouts to one of the stage's Load banks.
char g_speechFilter[64];
int g_speechCategory;  // 0 all, else SpeechCategoryList()[i - 1]

void SpeechSection(const NativeEditorFrame* f, Document* doc, const NativeEditorPlaced& p) {
    if (!ImGui::TreeNodeEx("own lines", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    const overlay::SpeechEntry* e = doc->SpeechFor(p);
    const ImVec4 own(0.3f, 0.9f, 1, 1);
    const ImVec4 dim(0.6f, 0.6f, 0.6f, 1);
    if (e == nullptr || e->lines.empty()) {
        ImGui::TextColored(dim, "None: he says what his rank and the stage allow.");
    }
    int remove = -1;
    if (e != nullptr) {
        for (int i = 0; i < (int)e->lines.size(); i++) {
            ImGui::PushID(i);
            if (ImGui::SmallButton(">")) {
                SpeechPlay(e->lines[i]);
            }
            ImGui::SameLine();
            const SpeechLineBrief* b = SpeechLineFind(e->lines[i]);
            ImGui::TextColored(own, "%s", e->lines[i].c_str());
            ImGui::SameLine();
            ImGui::TextColored(dim, "%s", b != nullptr ? b->category.c_str() : "not in lines.json");
            ImGui::SameLine();
            ImGui::TextUnformatted(b != nullptr ? b->text.c_str() : "");
            ImGui::SameLine();
            if (ImGui::SmallButton("x")) {
                remove = i;
            }
            ImGui::PopID();
        }
    }
    if (remove >= 0) {
        doc->Checkpoint();
        doc->SpeechEdit(p)->lines.erase(doc->SpeechEdit(p)->lines.begin() + remove);
        doc->PruneSpeech();
        e = doc->SpeechFor(p);
    }
    bool only = e != nullptr && e->only;
    ImGui::BeginDisabled(e == nullptr || e->lines.empty());
    if (ImGui::Checkbox("only these lines", &only)) {
        doc->Checkpoint();
        doc->SpeechEdit(p)->only = only;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    int voice = e != nullptr ? e->voice : 0;
    char voiceLabel[48];
    std::snprintf(voiceLabel, sizeof(voiceLabel), voice > 0 ? "Load%d's voice set" : "the director's choice", voice);
    ImGui::SetNextItemWidth(170);
    if (ImGui::BeginCombo("shouts", voiceLabel)) {
        for (int v = 0; v <= 10; v++) {
            char label[48];
            std::snprintf(label, sizeof(label), v > 0 ? "Load%d's voice set" : "the director's choice", v);
            if (ImGui::Selectable(label, voice == v) && voice != v) {
                doc->Checkpoint();
                if (overlay::SpeechEntry* w = doc->SpeechEdit(p)) {
                    w->voice = v;
                }
                doc->PruneSpeech();
            }
        }
        ImGui::EndCombo();
    }
    if (e != nullptr) {
        char note[128];
        std::snprintf(note, sizeof(note), "%s", e->note.c_str());
        ImGui::SetNextItemWidth(-1);
        if (ImGui::InputTextWithHint("##speechnote", "note (who he is)", note, sizeof(note))) {
            doc->Checkpoint(0x5E5C0001u + (uint32_t)p.index);
            doc->SpeechEdit(p)->note = note;
        }
    }
    // Adding: the lines, filtered by category and text.
    const std::vector<std::string>& cats = SpeechCategoryList();
    ImGui::SetNextItemWidth(120);
    if (ImGui::BeginCombo("##speechcat", g_speechCategory == 0 || g_speechCategory > (int)cats.size()
                                             ? "all categories"
                                             : cats[g_speechCategory - 1].c_str())) {
        if (ImGui::Selectable("all categories", g_speechCategory == 0)) {
            g_speechCategory = 0;
        }
        for (int i = 0; i < (int)cats.size(); i++) {
            if (ImGui::Selectable(cats[i].c_str(), g_speechCategory == i + 1)) {
                g_speechCategory = i + 1;
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##speechfind", "find a line to add (text or id)", g_speechFilter,
                             sizeof(g_speechFilter));
    if (ImGui::BeginChild("speechadd", ImVec2(0, 130), true)) {
        const std::string cat = g_speechCategory > 0 && g_speechCategory <= (int)cats.size()
                                    ? cats[g_speechCategory - 1]
                                    : std::string();
        const std::string find = g_speechFilter;
        int shown = 0;
        for (const SpeechLineBrief& b : SpeechLineList()) {
            if (!cat.empty() && b.category != cat) {
                continue;
            }
            if (!find.empty() && strcasestr(b.text.c_str(), find.c_str()) == nullptr &&
                b.id.find(find) == std::string::npos) {
                continue;
            }
            bool has = false;
            for (const std::string& l : e != nullptr ? e->lines : std::vector<std::string>()) {
                has = has || l == b.id;
            }
            ImGui::PushID(b.id.c_str());
            if (ImGui::SmallButton(">")) {
                SpeechPlay(b.id);
            }
            ImGui::SameLine();
            ImGui::BeginDisabled(has || (e != nullptr && (int)e->lines.size() >= NATIVE_SPEECH_MAX_ASSIGNED));
            if (ImGui::SmallButton("+")) {
                doc->Checkpoint();
                if (overlay::SpeechEntry* w = doc->SpeechEdit(p)) {
                    w->lines.push_back(b.id);
                }
                e = doc->SpeechFor(p);
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::TextColored(dim, "%-12s %-10s", b.id.c_str(), b.category.c_str());
            ImGui::SameLine();
            ImGui::TextUnformatted(b.text.c_str());
            ImGui::PopID();
            if (++shown >= 200) {
                ImGui::TextColored(dim, "... narrow the filter");
                break;
            }
        }
    }
    ImGui::EndChild();
    if (e != nullptr) {
        ImGui::TextDisabled("His lines are his alone in this stage; applies when the stage restarts (Apply).");
    }
    (void)f;
    ImGui::TreePop();
}

// A placed soldier's look and guns, picked by name (I7): the stage's own and
// what it imports. Picking a gun the stage lacks imports its model.
void SoldierPickers(const NativeEditorFrame* f, Document* doc, const NativeEditorPlaced& p) {
    struct Pick {
        int offset;
        const char* name;
        bool gun;
    };
    static const Pick kPicks[] = {
        {0x48, "kind", false}, {0x98, "gun 1", true}, {0x9C, "gun 2", true}, {0xA0, "gun 3", true}};
    const Edit* e = doc->FindFor(p);
    if (!ImGui::BeginTable("soldier", 3, ImGuiTableFlags_SizingFixedFit)) {
        return;
    }
    for (const Pick& pick : kPicks) {
        const Field field = {pick.offset, 'I', pick.name};
        uint32_t raw = 0;
        if (pick.offset + 4 > p.size || !FieldValue(f, e, p, field, &raw)) {
            continue;
        }
        const bool edited = FindSet(e, pick.offset) != nullptr;
        ImGui::PushID(pick.offset);
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        if (edited) {
            ImGui::TextColored(ImVec4(0.3f, 0.9f, 1, 1), "%s", pick.name);
        } else {
            ImGui::TextUnformatted(pick.name);
        }
        ImGui::TableNextColumn();
        ImGui::SetNextItemWidth(250);
        uint32_t picked = raw;
        const bool chosen = pick.gun ? frontline::editor::GunCombo("##v", *doc, raw, &picked)
                                     : frontline::editor::LookCombo("##v", *doc, raw, &picked);
        if (chosen && picked != raw) {
            const std::string label =
                std::string(pick.name) + ": " +
                (pick.gun ? frontline::editor::GunName(picked) : frontline::editor::LookName(*doc, picked));
            SetValue(doc, p, pick.offset, 4, picked, label.c_str());
            // SetValue keeps a set's first name; this one says what it is now.
            for (auto& set : doc->EditFor(p).sets) {
                if (set.offset == pick.offset) {
                    set.field = label;
                }
            }
            int m = 0, st = 0;
            if (pick.gun && frontline::editor::ImportGunIfNeeded(*doc, picked, &m, &st)) {
                char line[128];
                std::snprintf(line, sizeof(line), "Imported %s's model from %d_%d (Imports window)",
                              frontline::editor::GunName(picked).c_str(), m, st);
                doc->status = line;
            }
        }
        ImGui::TableNextColumn();
        if (edited) {
            if (ImGui::SmallButton("x")) {
                ClearValue(doc, p, pick.offset);
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Back to the record's own value");
            }
        }
        ImGui::PopID();
    }
    ImGui::EndTable();
}

void PlacedInspector(const NativeEditorFrame* f, const NativeEditorPlaced& p) {
    Document* doc = DocumentOf(f);
    if (p.clone >= 0) {
        const Edit* c = doc->Clone(p.clone);
        ImGui::Text("Clone %d of #%d: %s%s", p.clone, c != nullptr ? c->record : -1, TypeName(p.type),
                    g_selKind == Selected::Clone ? " (not applied yet)" : "");
    } else {
        ImGui::Text("Placed #%d: %s", p.index, TypeName(p.type));
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Go to")) {
        FlyTo(PendingPosition(doc, p));
    }
    if (ImGui::CollapsingHeader("Edit", ImGuiTreeNodeFlags_DefaultOpen)) {
        EditPlacement(f, doc, p);
    }
    if (ImGui::BeginTable("summary", 2, ImGuiTableFlags_SizingFixedFit)) {
        auto row = [](const char* name, const char* format, auto... args) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", name);
            ImGui::TableNextColumn();
            ImGui::Text(format, args...);
        };
        row("script", "%s", p.script[0] ? p.script : "(none)");
        const char* kind = KindName(p.kind);
        row("kind", "%08X %s", p.kind, kind != nullptr ? kind : "");
        row("class", "%08X", p.classCRC);
        row("team", "%s (%d)", TeamName(p.team), p.team);
        row("in the game at", "%.2f  %.2f  %.2f", p.position[0], p.position[1], p.position[2]);
        row("facing (yaw)", "%.1f", Yaw(p.orientation));
        row("size", "%d bytes", p.size);
        if (p.scriptState >= 0) {
            row("script state", "%d (thread 0)", p.scriptState);
        } else {
            row("script state", "%s", "no live script");
        }
        ImGui::EndTable();
    }
    if (f->selected != p.index || f->selectedSize <= 0) {
        ImGui::TextDisabled("(record bytes next frame)");
        return;
    }
    if (p.type == 3 && ImGui::CollapsingHeader("Soldier", ImGuiTreeNodeFlags_DefaultOpen)) {
        SoldierPickers(f, doc, p);
        RankPicker(f, doc, p);
        InsigniaPicker(f, doc, p);
        SpeechSection(f, doc, p);
    }
    if (ImGui::CollapsingHeader("Fields", ImGuiTreeNodeFlags_DefaultOpen)) {
        if (ImGui::BeginTable("fields", 3, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg)) {
            for (const Field& field : kCoreFields) {
                EditField(f, doc, p, field);
            }
            if (p.type == 3) {
                for (const Field& field : kSoldierFields) {
                    EditField(f, doc, p, field);
                }
            }
            if (p.type == 14) {
                for (const Field& field : kLightFields) {
                    EditField(f, doc, p, field);
                }
            }
            if (p.type == 15) {
                for (const Field& field : kFogFields) {
                    EditField(f, doc, p, field);
                }
            }
            ImGui::EndTable();
        }
    }
    if (p.type == 14 && ImGui::CollapsingHeader("Light", ImGuiTreeNodeFlags_DefaultOpen)) {
        SteadyLight(f, doc, p);
    }
    if (ImGui::CollapsingHeader("Record bytes")) {
        for (int o = 0; o < f->selectedSize; o += 16) {
            char line[80];
            int n = std::snprintf(line, sizeof(line), "%04X ", o);
            for (int k = o; k < o + 16 && k < f->selectedSize; k++) {
                n += std::snprintf(line + n, sizeof(line) - n, " %02X", f->selectedBytes[k]);
            }
            ImGui::TextUnformatted(line);
        }
    }
}

void LiveInspector(const NativeEditorFrame* f, const NativeEditorLive& l) {
    ImGui::Text("Live %s%s", LiveKindName(l.kind), l.alive ? "" : " (dead)");
    ImGui::SameLine();
    if (ImGui::SmallButton("Go to")) {
        FlyTo(V(l.position));
    }
    if (l.trigger >= 0) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Its record")) {
            SelectPlaced(l.trigger);
        }
    }
    if (ImGui::BeginTable("live", 2, ImGuiTableFlags_SizingFixedFit)) {
        auto row = [](const char* name, const char* format, auto... args) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", name);
            ImGui::TableNextColumn();
            ImGui::Text(format, args...);
        };
        row("script", "%s", l.script);
        row("record", "#%d", l.trigger);
        row("team", "%s", TeamName(l.team));
        row("position", "%.2f  %.2f  %.2f", l.position[0], l.position[1], l.position[2]);
        row("health", "%d", l.health);
        if (l.kind == NATIVE_EDITOR_LIVE_SOLDIER) {
            row("moving", "%s (%d)", MoveModeName(l.moveMode), l.moveMode);
            if (l.hasTarget) {
                row("target at", "%.1f  %.1f  %.1f", l.targetPosition[0], l.targetPosition[1], l.targetPosition[2]);
            } else {
                row("target", "%s", "none");
            }
        }
        for (int t = 0; t < l.numThreads && t < NATIVE_EDITOR_MAX_THREADS; t++) {
            char name[24];
            std::snprintf(name, sizeof(name), "thread %d state", t);
            row(name, "%u", l.threadStates[t]);
        }
        ImGui::EndTable();
    }
    (void)f;
}

void InspectorWindow(const NativeEditorFrame* f) {
    ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x - 372, 12), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(360, 520), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Inspector")) {
        ImGui::End();
        return;
    }
    if (f == nullptr || g_selKind == Selected::None) {
        ImGui::TextDisabled("Nothing selected: click a marker, or a row in Objects.");
    } else if (g_selKind == Selected::Placed) {
        if (const NativeEditorPlaced* p = FindPlaced(f, g_selectedRecord.load())) {
            PlacedInspector(f, *p);
        } else {
            ImGui::TextDisabled("Record #%d isn't in this level.", g_selectedRecord.load());
        }
    } else if (g_selKind == Selected::Clone) {
        NativeEditorPlaced clone;
        if (PendingClone(f, DocumentOf(f), g_selClone, &clone)) {
            PlacedInspector(f, clone);
        } else {
            ImGui::TextDisabled("That clone is gone (undone, or its source isn't here).");
        }
    } else if (const NativeEditorLive* l = FindSelectedLive(f)) {
        LiveInspector(f, *l);
    } else {
        ImGui::TextDisabled("The live object is gone.");
    }
    ImGui::End();
}

// ---- E4: the stage's lighting (day/night) and its light volumes

bool g_showVolumes = false;
// What the game was last asked to show (PreviewLighting), to send changes only.
frontline::overlay::Lighting g_previewed;
bool g_previewValid = false;

// Sends the document's lighting to the game when it changed: the game part
// (from the next drawn frame) and the renderer's tints (at once).
void SendLightingPreview(const NativeEditorFrame* f, const Document* doc) {
    if (f == nullptr || doc == nullptr) {
        return;
    }
    const frontline::overlay::Lighting& l = doc->Lighting();
    if (g_previewValid && l == g_previewed) {
        return;
    }
    g_previewed = l;
    g_previewValid = true;
    NativeLevelLighting game = l.game;
    game.flags &= 0xFFFF & ~NATIVE_LEVEL_VOLUME_TINT;  // the volumes' tint is applied once a load
    frontline::editor::PreviewLighting(game);
    const int flags = l.game.flags;
    frontline::render::SetLevelTints((flags & frontline::overlay::kLevelWorldTint) ? l.worldTint : nullptr,
                                 (flags & frontline::overlay::kLevelSkyTint) ? l.skyTint : nullptr, l.worldLift);
}

// The night look tried on D-Day stage 2 (docs/port/editor-status.md, E4).
void NightPreset(frontline::overlay::Lighting& l) {
    NativeLevelLighting& g = l.game;
    const int fog[3] = {12, 16, 30}, clear[3] = {6, 8, 18}, ambient[3] = {60, 70, 110}, moon[3] = {90, 110, 170};
    std::memcpy(g.fogColor, fog, sizeof(fog));
    g.fogStart = 5;
    g.fogEnd = 70;
    std::memcpy(g.clearColor, clear, sizeof(clear));
    std::memcpy(g.ambientColor, ambient, sizeof(ambient));
    g.ambientIntensity = 0.35f;
    const float dir[3] = {0.3f, -0.5f, 0.8f};
    std::memcpy(g.lightDir[0], dir, sizeof(dir));
    std::memcpy(g.lightColor[0], moon, sizeof(moon));
    g.lightIntensity[0] = 0.4f;
    const float world[3] = {0.28f, 0.32f, 0.5f}, sky[3] = {0.15f, 0.17f, 0.32f}, volume[3] = {0.6f, 0.6f, 0.75f};
    std::memcpy(l.worldTint, world, sizeof(world));
    std::memcpy(l.skyTint, sky, sizeof(sky));
    std::memcpy(g.volumeTint, volume, sizeof(volume));
    g.flags |= NATIVE_LEVEL_FOG | NATIVE_LEVEL_CLEAR | NATIVE_LEVEL_AMBIENT | NATIVE_LEVEL_LIGHT1 |
               NATIVE_LEVEL_VOLUME_TINT | frontline::overlay::kLevelWorldTint | frontline::overlay::kLevelSkyTint;
}

bool FileExists(const std::string& path) {
    if (FILE* file = std::fopen(path.c_str(), "r")) {
        std::fclose(file);
        return true;
    }
    return false;
}

// A 0..255 color as a color picker; true (and `rgb`) when changed.
bool ColorInts(const char* label, const int in[3], int out[3]) {
    float c[3] = {in[0] / 255.0f, in[1] / 255.0f, in[2] / 255.0f};
    if (!ImGui::ColorEdit3(label, c)) {
        return false;
    }
    for (int i = 0; i < 3; i++) {
        out[i] = std::clamp((int)std::lround(c[i] * 255.0f), 0, 255);
    }
    return true;
}

void LightingControls(const NativeEditorFrame* f, Document* doc) {
    using frontline::overlay::kLevelSkyTint;
    using frontline::overlay::kLevelWorldTint;
    const NativeLevelLighting& own = f->levelLighting;
    const frontline::overlay::Lighting& l = doc->Lighting();
    const NativeLevelLighting& g = l.game;
    // A part's checkbox: on starts it from the level's own values.
    auto part = [&](const char* label, int flag, auto start) {
        bool on = (g.flags & flag) != 0;
        if (ImGui::Checkbox(label, &on)) {
            doc->Checkpoint();
            frontline::overlay::Lighting& e = doc->EditLighting();
            if (on) {
                e.game.flags |= flag;
                start(e);
            } else {
                e.game.flags &= ~flag;
            }
        }
        return (doc->Lighting().game.flags & flag) != 0;
    };
    uint32_t key = 0x05000000u;
    auto changed = [&](uint32_t k) -> frontline::overlay::Lighting& {
        doc->Checkpoint(key | k);
        return doc->EditLighting();
    };

    ImGui::SeparatorText("Outdoors: fog, sky, lights");
    if (part("Fog", NATIVE_LEVEL_FOG, [&](frontline::overlay::Lighting& e) {
            std::memcpy(e.game.fogColor, own.fogColor, sizeof(own.fogColor));
            e.game.fogStart = own.fogStart;
            e.game.fogEnd = own.fogEnd;
        })) {
        int rgb[3];
        if (ColorInts("Fog color", g.fogColor, rgb)) {
            std::memcpy(changed(1).game.fogColor, rgb, sizeof(rgb));
        }
        float range[2] = {g.fogStart, g.fogEnd};
        if (ImGui::DragFloat2("Fog start, end", range, 0.5f, -200.0f, 2000.0f, "%.1f")) {
            auto& e = changed(2);
            e.game.fogStart = range[0];
            e.game.fogEnd = range[1];
        }
    } else {
        ImGui::SameLine();
        ImGui::TextDisabled("level's: %d %d %d, %.0f to %.0f", own.fogColor[0], own.fogColor[1], own.fogColor[2],
                            own.fogStart, own.fogEnd);
    }
    if (part("Clear color", NATIVE_LEVEL_CLEAR, [&](frontline::overlay::Lighting& e) {
            std::memcpy(e.game.clearColor, own.clearColor, sizeof(own.clearColor));
        })) {
        int rgb[3];
        if (ColorInts("Behind everything", g.clearColor, rgb)) {
            std::memcpy(changed(3).game.clearColor, rgb, sizeof(rgb));
        }
    }
    if (part("Sky tint", kLevelSkyTint, [](frontline::overlay::Lighting& e) {
            e.skyTint[0] = e.skyTint[1] = e.skyTint[2] = 1.0f;
        })) {
        float t[3] = {l.skyTint[0], l.skyTint[1], l.skyTint[2]};
        if (ImGui::ColorEdit3("Sky", t, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR)) {
            std::memcpy(changed(4).skyTint, t, sizeof(t));
        }
    }
    if (part("World tint", kLevelWorldTint, [](frontline::overlay::Lighting& e) {
            e.worldTint[0] = e.worldTint[1] = e.worldTint[2] = 1.0f;
        })) {
        float t[3] = {l.worldTint[0], l.worldTint[1], l.worldTint[2]};
        if (ImGui::ColorEdit3("Baked colors", t, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR)) {
            std::memcpy(changed(5).worldTint, t, sizeof(t));
        }
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Times the level's baked vertex colors (1 = unchanged, up to 2)");
    }
    float lift = l.worldLift;
    if (ImGui::SliderFloat("World lift", &lift, 0.0f, 1.0f, "%.2f")) {
        changed(9).worldLift = lift;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Evens the baked colors out before their tint: for a night's lamplight by day");
    }
    if (part("Ambient light", NATIVE_LEVEL_AMBIENT, [&](frontline::overlay::Lighting& e) {
            std::memcpy(e.game.ambientColor, own.ambientColor, sizeof(own.ambientColor));
            e.game.ambientIntensity = own.ambientIntensity;
        })) {
        int rgb[3];
        if (ColorInts("Ambient", g.ambientColor, rgb)) {
            std::memcpy(changed(6).game.ambientColor, rgb, sizeof(rgb));
        }
        float v = g.ambientIntensity;
        if (ImGui::DragFloat("Ambient intensity", &v, 0.01f, 0.0f, 4.0f, "%.2f")) {
            changed(7).game.ambientIntensity = v;
        }
    }
    for (int i = 0; i < 3; i++) {
        char label[32];
        std::snprintf(label, sizeof(label), "Light %d", i + 1);
        ImGui::PushID(i);
        if (part(label, NATIVE_LEVEL_LIGHT1 << i, [&](frontline::overlay::Lighting& e) {
                std::memcpy(e.game.lightDir[i], own.lightDir[i], sizeof(own.lightDir[i]));
                std::memcpy(e.game.lightColor[i], own.lightColor[i], sizeof(own.lightColor[i]));
                e.game.lightIntensity[i] = own.lightIntensity[i];
            })) {
            float dir[3] = {g.lightDir[i][0], g.lightDir[i][1], g.lightDir[i][2]};
            if (ImGui::DragFloat3("Direction", dir, 0.01f, -1.0f, 1.0f, "%.2f")) {
                std::memcpy(changed(0x10 + i).game.lightDir[i], dir, sizeof(dir));
            }
            int rgb[3];
            if (ColorInts("Color", g.lightColor[i], rgb)) {
                std::memcpy(changed(0x20 + i).game.lightColor[i], rgb, sizeof(rgb));
            }
            float v = g.lightIntensity[i];
            if (ImGui::DragFloat("Intensity", &v, 0.01f, 0.0f, 4.0f, "%.2f")) {
                changed(0x30 + i).game.lightIntensity[i] = v;
            }
        }
        ImGui::PopID();
    }
    ImGui::SeparatorText("Indoors: light volumes");
    if (part("Volume tint", NATIVE_LEVEL_VOLUME_TINT, [](frontline::overlay::Lighting& e) {
            e.game.volumeTint[0] = e.game.volumeTint[1] = e.game.volumeTint[2] = 1.0f;
        })) {
        float t[3] = {g.volumeTint[0], g.volumeTint[1], g.volumeTint[2]};
        if (ImGui::ColorEdit3("Volumes' lights", t, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR)) {
            std::memcpy(changed(8).game.volumeTint, t, sizeof(t));
        }
        ImGui::TextDisabled("(applied when the stage restarts)");
    }
}

// ---- GR7: the color palette's grade (content/levels/grade.json, grade.h)
//
// Its own file, not the stage's overlay: one default for every stage and
// each stage's changes to it. Edits preview at once (with the Color palette
// setting on Vivid) and are kept here until Save; a stage restart keeps
// them.

frontline::grade::File g_gradeFile;
bool g_gradeLoaded, g_gradeDirty;
std::string g_gradeError;
bool g_gradeEditDefault;      // the sliders edit the default, not the stage's entry
std::string g_gradeSentKey;   // the stage the preview was last sent for
frontline::render::Grade g_gradeSent;
bool g_gradeSentOn, g_gradeSentValid;

void LoadGradeFile() {
    g_gradeError.clear();
    if (!frontline::grade::Read(g_gradeFile, g_gradeError)) {
        g_gradeFile = frontline::grade::File();
    }
    g_gradeLoaded = true;
    g_gradeDirty = false;
    g_gradeSentValid = false;
}

// Sends the stage's grade to the renderer when it changed.
void SendGradePreview(const NativeEditorFrame* f) {
    frontline::render::Grade grade;
    const bool on = frontline::grade::Resolve(g_gradeFile, f->mission, f->stage, &grade);
    const std::string key = frontline::grade::StageKey(f->mission, f->stage);
    if (g_gradeSentValid && key == g_gradeSentKey && on == g_gradeSentOn &&
        std::memcmp(&grade, &g_gradeSent, sizeof(grade)) == 0) {
        return;
    }
    frontline::render::SetGrade(on ? &grade : nullptr);
    g_gradeSentKey = key;
    g_gradeSent = grade;
    g_gradeSentOn = on;
    g_gradeSentValid = true;
}

void GradeControls(const NativeEditorFrame* f) {
    using namespace frontline::grade;
    namespace render = frontline::render;
    if (!g_gradeLoaded) {
        LoadGradeFile();
    }
    ImGui::SeparatorText("Color grade");
    if (!g_gradeError.empty()) {
        ImGui::TextColored(ImVec4(1, 0.4f, 0.4f, 1), "%s", g_gradeError.c_str());
    }
    const std::string key = StageKey(f->mission, f->stage);
    const std::string plain = std::to_string(f->mission) + "_" + std::to_string(f->stage);
    // The entry this stage uses: its variant's, else the plain stage's.
    std::string entryKey;
    const Entry* entry = nullptr;
    auto lookUp = [&] {
        entryKey = g_gradeFile.stages.count(key) != 0 ? key : plain;
        auto found = g_gradeFile.stages.find(entryKey);
        entry = found != g_gradeFile.stages.end() ? &found->second : nullptr;
    };
    lookUp();
    ImGui::Text("Stage %s: %s", key.c_str(),
                entry == nullptr ? "the default"
                : entry->original ? (entryKey == key ? "original (no grade)" : "original, from its day entry")
                                  : (entryKey == key ? "its own changes" : "its day entry's changes"));
    int editing = g_gradeEditDefault ? 1 : 0;
    ImGui::RadioButton("Edit this stage", &editing, 0);
    ImGui::SameLine();
    ImGui::RadioButton("Edit the default", &editing, 1);
    g_gradeEditDefault = editing == 1;
    bool compare = frontline::render::GradeCompare();
    if (ImGui::Checkbox("Compare (left half original)", &compare)) {
        frontline::render::SetGradeCompare(compare);
    }

    render::Grade values;
    unsigned fields = kAllFields;
    bool editable = true;
    if (g_gradeEditDefault) {
        values = g_gradeFile.fallback;
    } else {
        // The stage's: its own entry's fields, else the default's. A new entry
        // is made for `key` (the variant playing) on the first change.
        bool original = entry != nullptr && entry->original;
        if (ImGui::Checkbox("Original (no grade, as D-Day)", &original)) {
            Entry& e = g_gradeFile.stages[key];
            e = Entry();
            e.original = original;
            if (!original) {
                g_gradeFile.stages.erase(key);
            }
            g_gradeDirty = true;
            lookUp();
        }
        editable = !original;
        Resolve(g_gradeFile, f->mission, f->stage, &values);
        fields = entry != nullptr && !entry->original ? entry->fields : 0;
        if (entry != nullptr) {
            ImGui::SameLine();
            if (ImGui::Button("Use default")) {
                g_gradeFile.stages.erase(entryKey);
                g_gradeDirty = true;
                lookUp();
            }
        }
    }

    ImGui::BeginDisabled(!editable);
    render::Grade edited = values;
    unsigned touched = 0;
    auto slider = [&](const char* label, float* v, float lo, float hi, unsigned bit, const char* tip) {
        const bool own = g_gradeEditDefault || (fields & bit) != 0;
        if (!own) {
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.6f, 0.6f, 0.6f, 1));
        }
        if (ImGui::SliderFloat(label, v, lo, hi, "%.3f")) {
            touched |= bit;
        }
        if (!own) {
            ImGui::PopStyleColor();
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s%s", tip, own ? "" : "\n(gray: the default's; a change makes it this stage's)");
        }
    };
    slider("Temperature", &edited.temperature, -0.3f, 0.3f, kTemperature, "+ warmer, - cooler (white balance)");
    slider("Tint", &edited.tint, -0.3f, 0.3f, kTint, "+ greener, - more magenta (white balance)");
    slider("Exposure", &edited.exposure, 0.5f, 1.5f, kExposure, "Times every channel");
    slider("Contrast", &edited.contrast, 0.5f, 1.5f, kContrast, "Around a mid gray");
    slider("Saturation", &edited.saturation, 0.0f, 2.0f, kSaturation, "1 unchanged, 0 gray");
    slider("Vibrance", &edited.vibrance, 0.0f, 1.0f, kVibrance, "More saturation for the least colorful pixels");
    if (ImGui::DragFloat3("Shadows tint", edited.shadows, 0.001f, -0.1f, 0.1f, "%.3f")) {
        touched |= kShadows;
    }
    if (ImGui::DragFloat3("Highlights tint", edited.highlights, 0.001f, -0.1f, 0.1f, "%.3f")) {
        touched |= kHighlights;
    }
    ImGui::EndDisabled();
    if (touched != 0) {
        if (g_gradeEditDefault) {
            g_gradeFile.fallback = edited;
        } else {
            Entry& e = g_gradeFile.stages[g_gradeFile.stages.count(key) != 0 ? key : entryKey];
            if (entry == nullptr) {  // a new entry: for the version playing
                e = Entry();
            }
            e.original = false;
            e.fields |= touched;
            e.values = edited;
        }
        g_gradeDirty = true;
    }

    if (ImGui::Button(g_gradeDirty ? "Save grade.json *" : "Save grade.json")) {
        g_gradeError.clear();
        if (Write(g_gradeFile, g_gradeError)) {
            g_gradeDirty = false;
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Reload")) {
        LoadGradeFile();
    }
    ImGui::SameLine();
    if (ImGui::Button("Original values")) {
        if (g_gradeEditDefault) {
            g_gradeFile.fallback = render::Grade();
        } else {
            Entry& e = g_gradeFile.stages[key];
            e = Entry();
            e.fields = kAllFields;
        }
        g_gradeDirty = true;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Sets every value to its no-change one (this stage's entry, or the default)");
    }
    SendGradePreview(f);
}

// The Viewmodel window: Rewritten's iron sights for the gun in the player's
// hand (docs/port/iron-sights-plan.md). It holds the gun raised, tunes the gun's sight entry live, and copies it as a line for
// game/weapons/IronSights.cpp's table. Edits are kept per gun here and sent
// again whenever the game's entry differs (a stage restart forgets them).
struct SightEdit {
    bool used = false;
    NativeEditorSights sights{};
};
SightEdit g_sightEdits[64];
bool g_sightsHold;
bool g_sightsMarkers = true;

bool SameSights(const NativeEditorSights& a, const NativeEditorSights& b) {
    return a.mode == b.mode && std::strncmp(a.joint, b.joint, sizeof(a.joint)) == 0 &&
           std::memcmp(a.rear, b.rear, sizeof(a.rear)) == 0 && std::memcmp(a.front, b.front, sizeof(a.front)) == 0 &&
           std::memcmp(a.up, b.up, sizeof(a.up)) == 0 && a.relief == b.relief && a.raiseTime == b.raiseTime &&
           a.lag == b.lag && a.animDamp == b.animDamp && a.nearClip == b.nearClip;
}

void CopySightsLine(const NativeEditorSights& g) {
    static const char* const kModes[] = {"kIronSight", "kRaiseThenOverlay", "kFallback"};
    char line[512];
    std::snprintf(line, sizeof(line),
                  "{%d /* %s */, \"%s\", {%.4ff, %.4ff, %.4ff}, {%.4ff, %.4ff, %.4ff}, {%g, %g, %g}, %.3ff, %.3ff, "
                  "%.3ff, %.2ff, %.2ff, %s},",
                  g.weaponType, g.name, g.joint, g.rear[0], g.rear[1], g.rear[2], g.front[0], g.front[1], g.front[2],
                  g.up[0], g.up[1], g.up[2], g.relief, g.raiseTime, g.lag, g.animDamp, g.nearClip,
                  kModes[g.mode >= 0 && g.mode <= 2 ? g.mode : 2]);
    ImGui::SetClipboardText(line);
}

void ViewmodelWindow(const NativeEditorFrame* f, const PictureRect& pic) {
    frontline::editor::SetSightsFlags(g_sightsHold ? NATIVE_EDITOR_SIGHTS_HOLD : 0);
    ImGui::SetNextWindowPos(ImVec2(12, 800), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowCollapsed(true, ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Viewmodel")) {
        ImGui::End();
        return;
    }
    ImGui::Checkbox("Hold raised", &g_sightsHold);
    ImGui::SameLine();
    ImGui::Checkbox("Markers", &g_sightsMarkers);
    if (f == nullptr || !f->sights.valid) {
        ImGui::TextDisabled("No gun with a sight entry in hand");
        ImGui::End();
        return;
    }
    const NativeEditorSights& game = f->sights;
    if (!game.acting) {
        ImGui::TextDisabled("Not acting: pick Iron sights as the mode");
    }
    ImGui::Text("%s (weapon type %d)", game.name, game.weaponType);
    SightEdit* edit = game.weaponType >= 0 && game.weaponType < 64 ? &g_sightEdits[game.weaponType] : nullptr;
    if (edit == nullptr) {
        ImGui::End();
        return;
    }
    NativeEditorSights& e = edit->sights;
    if (!edit->used) {
        e = game;
    }
    bool changed = false;
    static const char* const kModeNames[] = {"Iron sights", "Raise, then overlay", "Original zoom"};
    changed |= ImGui::Combo("Mode", &e.mode, kModeNames, 3);
    changed |= ImGui::InputText("Joint", e.joint, sizeof(e.joint));
    changed |= ImGui::DragFloat3("Rear sight", e.rear, 0.0005f, -2.0f, 2.0f, "%.4f");
    changed |= ImGui::DragFloat3("Front sight", e.front, 0.0005f, -2.0f, 2.0f, "%.4f");
    changed |= ImGui::DragFloat3("Up", e.up, 0.01f, -1.0f, 1.0f, "%.2f");
    changed |= ImGui::DragFloat("Eye relief (m)", &e.relief, 0.005f, 0.02f, 1.0f, "%.3f");
    changed |= ImGui::DragFloat("Raise time (s)", &e.raiseTime, 0.005f, 0.0f, 1.0f, "%.3f");
    changed |= ImGui::DragFloat("Lag (s)", &e.lag, 0.002f, 0.0f, 0.5f, "%.3f");
    changed |= ImGui::SliderFloat("Animation held still", &e.animDamp, 0.0f, 1.0f, "%.2f");
    changed |= ImGui::DragFloat("Near clip raised (m)", &e.nearClip, 0.005f, 0.0f, 0.3f, "%.3f");
    if (changed) {
        edit->used = true;
        frontline::editor::PreviewSights(e);
    } else if (edit->used && !SameSights(e, game)) {
        frontline::editor::PreviewSights(e);  // the stage restarted, or an earlier send is pending
    }
    ImGui::ProgressBar(game.raise, ImVec2(-1, 0), game.raise >= 1.0f ? "Raised" : "Raising");
    if (game.drawn && pic.valid) {
        float hx = pic.w * 0.5f, hy = pic.h * 0.5f;
        ImGui::Text("Front sight off centre: %+.1f, %+.1f pt", game.frontNdc[0] * hx, game.frontNdc[1] * hy);
        ImGui::Text("Rear sight off centre:  %+.1f, %+.1f pt", game.rearNdc[0] * hx, game.rearNdc[1] * hy);
    }
    if (ImGui::Button("Copy table line")) {
        CopySightsLine(edit->used ? e : game);
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!edit->used);
    if (ImGui::Button("Stop sending edits")) {
        edit->used = false;  // the game keeps the last one until the stage restarts
    }
    ImGui::EndDisabled();
    ImGui::TextDisabled("Points are in the joint's space, metres; tools/viewmodel.py draws them");
    ImGui::End();

    if (g_sightsMarkers && game.drawn && pic.valid) {
        ImDrawList* draw = ImGui::GetBackgroundDrawList();
        auto at = [&](const float ndc[2]) {
            return ImVec2(pic.x + (ndc[0] + 1) * 0.5f * pic.w, pic.y + (1 - ndc[1]) * 0.5f * pic.h);
        };
        ImVec2 centre(pic.x + pic.w * 0.5f, pic.y + pic.h * 0.5f);
        draw->AddLine(ImVec2(centre.x - 10, centre.y), ImVec2(centre.x + 10, centre.y), IM_COL32(255, 70, 70, 220));
        draw->AddLine(ImVec2(centre.x, centre.y - 10), ImVec2(centre.x, centre.y + 10), IM_COL32(255, 70, 70, 220));
        draw->AddCircle(at(game.rearNdc), 5.0f, IM_COL32(90, 230, 120, 255), 12, 2.0f);
        draw->AddCircle(at(game.frontNdc), 3.0f, IM_COL32(255, 220, 60, 255), 12, 2.0f);
    }
}

// FRONTLINE_EDITOR_LEVEL=1 opens the Level window from the start (for display dumps).
void LevelWindow(const NativeEditorFrame* f, const PictureRect& pic) {
    static const bool open = [] {
        const char* v = std::getenv("FRONTLINE_EDITOR_LEVEL");
        return v != nullptr && std::atoi(v) != 0;
    }();
    if (open) {
        ImGui::SetNextWindowPos(ImVec2(440, 12), ImGuiCond_Once);
        ImGui::SetNextWindowSize(ImVec2(480, 1000), ImGuiCond_Once);
        static int s_front = 0;  // in front of the others as they open (always would close its lists)
        if (s_front < 10) {
            s_front++;
            ImGui::SetNextWindowFocus();
        }
    } else {
        ImGui::SetNextWindowPos(ImVec2(12, 750), ImGuiCond_FirstUseEver);
    }
    ImGui::SetNextWindowCollapsed(!open, ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Level")) {
        ImGui::End();
        return;
    }
    Document* doc = DocumentOf(f);
    if (doc == nullptr) {
        ImGui::TextDisabled("No level drawn yet");
        ImGui::End();
        return;
    }
    // The version (variant) being played and edited.
    int time = frontline::TimeOfDay();
    ImGui::TextUnformatted("Version");
    ImGui::SameLine();
    bool changedTime = ImGui::RadioButton("The disc's", &time, frontline::kTimeOfDayOriginal);
    ImGui::SameLine();
    changedTime |= ImGui::RadioButton("Night", &time, frontline::kTimeOfDayNight);
    ImGui::SameLine();
    changedTime |= ImGui::RadioButton("Day", &time, frontline::kTimeOfDayDay);
    if (changedTime && time != frontline::TimeOfDay()) {
        frontline::SetTimeOfDay(time);
        frontline::editor::RestartStage(f->mission, f->stage, f->difficulty);
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Restarts the stage at that time of day. Night is for a stage that's by day on the disc,\n"
                          "Day for one by night: the menus offer whichever there's a file for.");
    }
    const bool exists = FileExists(doc->LightingPath());
    ImGui::TextDisabled("%s%s", doc->LightingPath().c_str(), exists ? "" : " (Save makes it)");
    if (!doc->Variant().empty()) {
        ImGui::TextDisabled("Only the lighting is this version's: other edits are for both.");
    }
    frontline::editor::CrateControls(f, [](const float from[3], const float at[3]) {
        g_cam.pos = {from[0], from[1], from[2]};
        LookAlong(g_cam, Vec{at[0], at[1], at[2]} - g_cam.pos);
        g_cam.init = true;
    });
    ImGui::SeparatorText("Lighting");
    if (ImGui::Button("Night preset")) {
        doc->Checkpoint();
        NightPreset(doc->EditLighting());
    }
    ImGui::SameLine();
    if (ImGui::Button("Level's own lighting")) {
        doc->Checkpoint();
        doc->EditLighting() = frontline::overlay::Lighting();
    }
    ImGui::SameLine();
    ImGui::TextDisabled("(Save or Apply in Editor)");
    LightingControls(f, doc);
    frontline::editor::SkyControls(f);
    frontline::editor::WaterControls(f);
    frontline::editor::ShineControls(f, pic);
    frontline::editor::EffectsControls(f);
    GradeControls(f);

    ImGui::Checkbox("Show light volumes", &g_showVolumes);
    ImGui::SameLine();
    ImGui::TextDisabled("%d in this stage", f->numVolumes);
    if (g_showVolumes && ImGui::BeginTable("volumes", 5,
                                           ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit,
                                           ImVec2(0, 160))) {
        ImGui::TableSetupColumn("#");
        ImGui::TableSetupColumn("prio");
        ImGui::TableSetupColumn("ambient");
        ImGui::TableSetupColumn("light");
        ImGui::TableSetupColumn("size");
        ImGui::TableHeadersRow();
        for (int i = 0; i < f->numVolumes; i++) {
            const NativeEditorVolume& v = f->volumes[i];
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            char id[16];
            std::snprintf(id, sizeof(id), "%d", i);
            if (ImGui::Selectable(id, false, ImGuiSelectableFlags_SpanAllColumns)) {
                FlyTo({(v.box[0] + v.box[3]) * 0.5f, (v.box[1] + v.box[4]) * 0.5f, (v.box[2] + v.box[5]) * 0.5f});
            }
            ImGui::TableNextColumn();
            ImGui::Text("%d", v.priority);
            ImGui::TableNextColumn();
            ImGui::ColorButton("##a", ImVec4(v.ambient[0], v.ambient[1], v.ambient[2], 1), ImGuiColorEditFlags_NoTooltip,
                               ImVec2(14, 14));
            ImGui::SameLine();
            ImGui::Text("%.2f %.2f %.2f", v.ambient[0], v.ambient[1], v.ambient[2]);
            ImGui::TableNextColumn();
            ImGui::ColorButton("##l", ImVec4(v.light[0], v.light[1], v.light[2], 1), ImGuiColorEditFlags_NoTooltip,
                               ImVec2(14, 14));
            ImGui::TableNextColumn();
            ImGui::Text("%.0f x %.0f x %.0f", v.box[3] - v.box[0], v.box[4] - v.box[1], v.box[5] - v.box[2]);
        }
        ImGui::EndTable();
    }
    ImGui::End();
}

// The light volumes' boxes over the picture, colored by their ambient light.
void DrawVolumes(const NativeEditorFrame* f, const PictureRect& pic) {
    if (!g_showVolumes || !pic.valid) {
        return;
    }
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    draw->PushClipRect(ImVec2(pic.x, pic.y), ImVec2(pic.x + pic.w, pic.y + pic.h), true);
    const Vec cam = ViewPosition(f);
    static const int kEdges[12][2] = {{0, 1}, {1, 3}, {3, 2}, {2, 0}, {4, 5}, {5, 7},
                                      {7, 6}, {6, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    for (int i = 0; i < f->numVolumes; i++) {
        const NativeEditorVolume& v = f->volumes[i];
        Vec center{(v.box[0] + v.box[3]) * 0.5f, (v.box[1] + v.box[4]) * 0.5f, (v.box[2] + v.box[5]) * 0.5f};
        if (Length(center - cam) > g_maxDistance) {
            continue;
        }
        Projected corner[8];
        for (int c = 0; c < 8; c++) {
            Vec p{v.box[(c & 1) ? 3 : 0], v.box[(c & 2) ? 4 : 1], v.box[(c & 4) ? 5 : 2]};
            corner[c] = Project(f, pic, p);
        }
        float bright = std::max({v.ambient[0], v.ambient[1], v.ambient[2], 0.05f});
        ImU32 color = ImGui::ColorConvertFloat4ToU32(
            ImVec4(0.3f + 0.7f * v.ambient[0] / bright, 0.3f + 0.7f * v.ambient[1] / bright,
                   0.3f + 0.7f * v.ambient[2] / bright, 0.8f));
        for (const auto& e : kEdges) {
            if (corner[e[0]].visible && corner[e[1]].visible) {
                draw->AddLine(corner[e[0]].at, corner[e[1]].at, color, 1.2f);
            }
        }
    }
    draw->PopClipRect();
}

// ---- The squad AI (GP9): the A* graph, cover points and squads

bool g_showNav = false;
bool g_showNavLinks = true;
bool g_showNavCovers = true;
bool g_showSquads = true;
bool g_colorPockets = true;
bool g_showThreat = true;

const char* JobName(int job) {
    static const char* const kNames[] = {"-", "hold", "overwatch", "bound", "flank", "assault", "fall back", "search"};
    return job >= 0 && job < (int)(sizeof(kNames) / sizeof(kNames[0])) ? kNames[job] : "?";
}

ImU32 JobColor(int job, float alpha) {
    static const ImVec4 kColors[] = {
        {0.7f, 0.7f, 0.7f, 1}, {0.9f, 0.9f, 0.3f, 1}, {0.3f, 0.6f, 1.0f, 1}, {0.3f, 1.0f, 0.5f, 1},
        {1.0f, 0.5f, 0.1f, 1}, {1.0f, 0.2f, 0.2f, 1}, {0.7f, 0.4f, 1.0f, 1}, {0.2f, 0.9f, 0.9f, 1},
    };
    ImVec4 c = job >= 0 && job < (int)(sizeof(kColors) / sizeof(kColors[0])) ? kColors[job] : kColors[0];
    c.w = alpha;
    return ImGui::ColorConvertFloat4ToU32(c);
}

const char* SquadStateName(int state) {
    static const char* const kNames[] = {"unaware", "alerted", "engage", "assault", "fall back", "search"};
    return state >= 0 && state < (int)(sizeof(kNames) / sizeof(kNames[0])) ? kNames[state] : "?";
}

ImU32 SquadStateColor(int state, float alpha) {
    static const ImVec4 kColors[] = {
        {0.6f, 0.6f, 0.6f, 1}, {0.9f, 0.9f, 0.3f, 1}, {1.0f, 0.5f, 0.2f, 1},
        {1.0f, 0.2f, 0.2f, 1}, {0.7f, 0.4f, 1.0f, 1}, {0.2f, 0.9f, 0.9f, 1},
    };
    ImVec4 c = state >= 0 && state < 6 ? kColors[state] : kColors[0];
    c.w = alpha;
    return ImGui::ColorConvertFloat4ToU32(c);
}

ImU32 PocketColor(int pocket, float alpha) {
    if (!g_colorPockets || pocket < 0) {
        return ImGui::ColorConvertFloat4ToU32(ImVec4(0.4f, 0.8f, 1.0f, alpha));
    }
    float r, g, b;
    ImGui::ColorConvertHSVtoRGB(std::fmod(pocket * 0.618034f, 1.0f), 0.65f, 1.0f, r, g, b);
    return ImGui::ColorConvertFloat4ToU32(ImVec4(r, g, b, alpha));
}

// FRONTLINE_EDITOR_SQUAD=1 opens the Squad window from the start (for display dumps).
void SquadWindow(const NativeEditorFrame* f) {
    static const bool open = [] {
        const char* v = std::getenv("FRONTLINE_EDITOR_SQUAD");
        return v != nullptr && std::atoi(v) != 0;
    }();
    if (open) {
        ImGui::SetNextWindowPos(ImVec2(440, 80), ImGuiCond_Once);
        ImGui::SetNextWindowSize(ImVec2(640, 640), ImGuiCond_Once);
        ImGui::SetNextWindowFocus();
    } else {
        ImGui::SetNextWindowPos(ImVec2(560, 12), ImGuiCond_FirstUseEver);
    }
    ImGui::SetNextWindowCollapsed(!open, ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Squad")) {
        ImGui::End();
        return;
    }
    if (f == nullptr) {
        ImGui::TextDisabled("No level drawn yet");
        ImGui::End();
        return;
    }
    const NativeEditorSquadView& v = f->squad;
    if (!v.valid) {
        ImGui::TextColored(ImVec4(1, 0.7f, 0.3f, 1), "Rewritten's AI isn't running here (multiplayer or FRONTLINE_AI=off).");
        ImGui::End();
        return;
    }
    ImGui::Text("Squad AI: %s", v.squadAI ? "on" : "off");
    ImGui::Text("Graph: %d nodes, %d links, %d pockets, %d cover points", v.totalNodes, v.totalLinks, v.numPockets,
                v.totalCovers);
    ImGui::TextDisabled("Near the camera: %d nodes, %d links, %d cover points", v.numNodes, v.numLinks, v.numCovers);
    if (v.sightReady) {
        ImGui::Text("Sight cache: %d node pairs, %s in %.2f s", v.sightPairs, v.sightFromDisk ? "read" : "built",
                    v.sightSeconds);
    } else {
        ImGui::TextDisabled("Sight cache: none (no path nodes or collision)");
    }
    if (v.lineTestMicros > 0) {
        ImGui::Text("Probe: %.2f us a sight test; enemy shots at you: %d seen, %d hidden", v.lineTestMicros,
                    v.shotsSeen, v.shotsHidden);
    }
    ImGui::SeparatorText("Show");
    ImGui::Checkbox("Path nodes", &g_showNav);
    ImGui::SameLine();
    ImGui::Checkbox("Links", &g_showNavLinks);
    ImGui::SameLine();
    ImGui::Checkbox("Pocket colors", &g_colorPockets);
    ImGui::SameLine();
    ImGui::Checkbox("Threat map", &g_showThreat);
    ImGui::Checkbox("Cover points", &g_showNavCovers);
    ImGui::SameLine();
    ImGui::Checkbox("Soldiers' jobs", &g_showSquads);
    for (int job = 1; job <= NATIVE_EDITOR_JOB_SEARCH; job++) {
        ImGui::PushStyleColor(ImGuiCol_Text, JobColor(job, 1));
        ImGui::TextUnformatted(JobName(job));
        ImGui::PopStyleColor();
        if (job != NATIVE_EDITOR_JOB_SEARCH) {
            ImGui::SameLine();
        }
    }
    if (v.squadAI) {
        ImGui::SeparatorText("Squads");
        if (ImGui::BeginTable("squads", 7, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingFixedFit,
                              ImVec2(0, 140))) {
            ImGui::TableSetupColumn("Squad");
            ImGui::TableSetupColumn("State");
            ImGui::TableSetupColumn("Leader");
            ImGui::TableSetupColumn("Teams");
            ImGui::TableSetupColumn("Alive / most");
            ImGui::TableSetupColumn("See him");
            ImGui::TableSetupColumn("Last sighting");
            ImGui::TableHeadersRow();
            for (int i = 0; i < v.numSquads; i++) {
                const NativeEditorSquadInfo& q = v.squads[i];
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::Text("%d", q.id);
                ImGui::TableNextColumn();
                ImGui::PushStyleColor(ImGuiCol_Text, SquadStateColor(q.state, 1));
                ImGui::TextUnformatted(SquadStateName(q.state));
                ImGui::PopStyleColor();
                ImGui::TableNextColumn();
                if (q.hasLeader) {
                    ImGui::TextUnformatted(RankLabel(q.leaderRank));
                } else if (q.regroup > 0) {
                    ImGui::TextColored(ImVec4(1, 0.6f, 0.3f, 1), "none, %.0f s", q.regroup);
                } else {
                    ImGui::TextDisabled("none");
                }
                ImGui::TableNextColumn();
                ImGui::Text("%d", q.teams);
                ImGui::TableNextColumn();
                ImGui::Text("%d / %d", q.members, q.peak);
                ImGui::TableNextColumn();
                ImGui::Text("%d", q.seeing);
                ImGui::TableNextColumn();
                if (q.known) {
                    ImGui::Text("%.0f s ago", q.knownAge);
                } else {
                    ImGui::TextDisabled("never");
                }
            }
            ImGui::EndTable();
        }
    }
    ImGui::SeparatorText("Enemy soldiers");
    if (ImGui::BeginTable("soldiers", 8, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingFixedFit,
                          ImVec2(0, 220))) {
        ImGui::TableSetupColumn("Squad.team");
        ImGui::TableSetupColumn("Rank");
        ImGui::TableSetupColumn("Leads");
        ImGui::TableSetupColumn("Job");
        ImGui::TableSetupColumn("Sees");
        ImGui::TableSetupColumn("Token");
        ImGui::TableSetupColumn("Moves");
        ImGui::TableSetupColumn("Distance");
        ImGui::TableHeadersRow();
        const Vec cam = ViewPosition(f);
        for (int i = 0; i < v.numSoldiers; i++) {
            const NativeEditorSquadSoldier& s = v.soldiers[i];
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            if (s.squad >= 0) {
                ImGui::Text("%d.%d", s.squad, s.team);
            } else {
                ImGui::TextDisabled("-");
            }
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(RankLabel(s.rank));
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(s.leads == 2 ? "squad" : s.leads == 1 ? "team" : "");
            ImGui::TableNextColumn();
            ImGui::PushStyleColor(ImGuiCol_Text, JobColor(s.job, 1));
            ImGui::TextUnformatted(JobName(s.job));
            ImGui::PopStyleColor();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(s.suppressing ? "suppr." : s.seesPlayer ? "yes" : "");
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(s.token ? "yes" : "");
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(s.roamer ? "yes" : "no");
            ImGui::TableNextColumn();
            ImGui::Text("%.0f", Length(V(s.position) - cam));
        }
        ImGui::EndTable();
    }
    ImGui::End();
}

void DrawSquad(const NativeEditorFrame* f, const PictureRect& pic) {
    const NativeEditorSquadView& v = f->squad;
    if (!pic.valid || !v.valid) {
        return;
    }
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    draw->PushClipRect(ImVec2(pic.x, pic.y), ImVec2(pic.x + pic.w, pic.y + pic.h), true);
    if (g_showNav) {
        static std::vector<Projected> projected;
        projected.resize(v.numNodes);
        for (int i = 0; i < v.numNodes; i++) {
            projected[i] = Project(f, pic, V(v.nodes[i].position) + Vec{0, 0, 0.1f});
        }
        if (g_showNavLinks) {
            for (int i = 0; i < v.numLinks; i++) {
                const Projected& a = projected[v.links[i][0]];
                const Projected& b = projected[v.links[i][1]];
                if (a.visible && b.visible) {
                    draw->AddLine(a.at, b.at, PocketColor(v.nodes[v.links[i][0]].pocket, 0.35f), 1.0f);
                }
            }
        }
        for (int i = 0; i < v.numNodes; i++) {
            const Projected& p = projected[i];
            if (!p.visible) {
                continue;
            }
            const NativeEditorNavNode& n = v.nodes[i];
            float r = std::clamp(40.0f / p.depth, 1.5f, 4.0f);
            ImU32 color = (n.flags & NATIVE_EDITOR_NAV_DISABLED) ? IM_COL32(110, 110, 110, 200) : PocketColor(n.pocket, 0.9f);
            draw->AddCircleFilled(p.at, r, color);
            if (g_showThreat) {
                // Red: the player sees it (filled when he's looking there);
                // orange: he could see it after a few seconds' walk.
                if (n.flags & NATIVE_EDITOR_NAV_WATCHED) {
                    draw->AddCircleFilled(p.at, r + 1.5f, IM_COL32(255, 40, 40, 200));
                } else if (n.flags & NATIVE_EDITOR_NAV_SEEN) {
                    draw->AddCircle(p.at, r + 2, IM_COL32(255, 60, 60, 220), 0, 1.5f);
                } else if (n.flags & NATIVE_EDITOR_NAV_SOON) {
                    draw->AddCircle(p.at, r + 2, IM_COL32(255, 170, 40, 200), 0, 1.0f);
                }
            }
        }
    }
    if (g_showNavCovers) {
        for (int i = 0; i < v.numCovers; i++) {
            const NativeEditorNavCover& c = v.covers[i];
            Vec at = V(c.position) + Vec{0, 0, 0.3f};
            Projected p = Project(f, pic, at);
            if (!p.visible) {
                continue;
            }
            float r = std::clamp(70.0f / p.depth, 3.0f, 7.0f);
            ImU32 color = c.occupied ? IM_COL32(255, 160, 60, 230) : IM_COL32(120, 255, 140, 230);
            draw->AddRect(ImVec2(p.at.x - r, p.at.y - r), ImVec2(p.at.x + r, p.at.y + r), color, 0, 0, 1.5f);
            Projected out = Project(f, pic, at + Vec{c.facing[0], c.facing[1], 0});
            if (out.visible) {
                draw->AddLine(p.at, out.at, color, 1.5f);
            }
        }
    }
    if (g_showSquads) {
        for (int i = 0; i < v.numSoldiers; i++) {
            const NativeEditorSquadSoldier& s = v.soldiers[i];
            Projected p = Project(f, pic, V(s.position) + Vec{0, 0, 2.2f});
            if (!p.visible || p.depth > g_maxDistance) {
                continue;
            }
            float r = std::clamp(90.0f / p.depth, 4.0f, 10.0f);
            draw->AddCircle(p.at, r, JobColor(s.job, 0.95f), 0, s.token ? 3.0f : 1.5f);
            if (s.seesPlayer) {
                draw->AddCircleFilled(p.at, r * 0.35f, IM_COL32(255, 60, 60, 230));
            }
            if (s.suppressing) {
                // A dotted red line to where it fires.
                Projected t = Project(f, pic, V(s.suppressAt) + Vec{0, 0, 1.0f});
                if (t.visible) {
                    for (int k = 0; k < 10; k += 2) {
                        ImVec2 a(p.at.x + (t.at.x - p.at.x) * k / 10.0f, p.at.y + (t.at.y - p.at.y) * k / 10.0f);
                        ImVec2 b(p.at.x + (t.at.x - p.at.x) * (k + 1) / 10.0f, p.at.y + (t.at.y - p.at.y) * (k + 1) / 10.0f);
                        draw->AddLine(a, b, IM_COL32(255, 60, 60, 220), 1.5f);
                    }
                }
            }
            if (s.hasOrder) {
                Projected o = Project(f, pic, V(s.order) + Vec{0, 0, 0.2f});
                if (o.visible) {
                    draw->AddLine(p.at, o.at, JobColor(s.job, 0.7f), 1.5f);
                    draw->AddCircle(o.at, 4, JobColor(s.job, 0.9f), 0, 1.5f);
                }
            }
            if (s.squad >= 0 || s.rank >= 0) {
                // Squad.team, its rank's letter, and * for a team leader, ** a squad's.
                char where[16] = "";
                if (s.squad >= 0) {
                    std::snprintf(where, sizeof(where), "%d.%d ", s.squad, s.team);
                }
                char text[48];
                std::snprintf(text, sizeof(text), "%s%s%s", where, RankLetter(s.rank),
                              s.leads == 2 ? "**" : s.leads == 1 ? "*" : "");
                draw->AddText(ImVec2(p.at.x + r + 2, p.at.y - 7), JobColor(s.job, 1), text);
            }
        }
        // Each squad: its state over its middle, and a cross where it last saw the player.
        for (int i = 0; i < v.numSquads; i++) {
            const NativeEditorSquadInfo& q = v.squads[i];
            Projected c = Project(f, pic, V(q.center) + Vec{0, 0, 3.2f});
            if (c.visible && c.depth < g_maxDistance) {
                char label[40];
                std::snprintf(label, sizeof(label), "squad %d: %s", q.id, SquadStateName(q.state));
                draw->AddText(ImVec2(c.at.x - 30, c.at.y - 8), SquadStateColor(q.state, 1), label);
            }
            if (q.known) {
                Projected k = Project(f, pic, V(q.knownAt) + Vec{0, 0, 0.2f});
                if (k.visible && k.depth < g_maxDistance) {
                    ImU32 col = SquadStateColor(q.state, 0.9f);
                    draw->AddLine(ImVec2(k.at.x - 5, k.at.y - 5), ImVec2(k.at.x + 5, k.at.y + 5), col, 2);
                    draw->AddLine(ImVec2(k.at.x - 5, k.at.y + 5), ImVec2(k.at.x + 5, k.at.y - 5), col, 2);
                }
            }
        }
    }
    draw->PopClipRect();
}

}  // namespace

std::string frontline::editor::SpeechOwners(const NativeEditorFrame* f, const std::string& id) {
    Document* doc = f != nullptr ? DocumentOf(f) : nullptr;
    std::string out;
    if (doc == nullptr) {
        return out;
    }
    for (const overlay::SpeechEntry& e : doc->SpeechEntries()) {
        for (const std::string& l : e.lines) {
            if (l == id) {
                char who[160];
                std::snprintf(who, sizeof(who), "%s %d%s%s", e.clone ? "clone" : "record", e.record,
                              e.note.empty() ? "" : " ", e.note.c_str());
                out += (out.empty() ? "" : ", ") + std::string(who);
            }
        }
    }
    return out;
}

bool frontline::editor::GiveSelectedSoldier(const NativeEditorFrame* f, const std::string& id) {
    Document* doc = f != nullptr ? DocumentOf(f) : nullptr;
    NativeEditorPlaced p;
    if (doc == nullptr || !SelectedPlaced(f, doc, &p) || p.type != 3) {
        return false;
    }
    if (const overlay::SpeechEntry* e = doc->SpeechFor(p)) {
        for (const std::string& l : e->lines) {
            if (l == id) {
                return true;
            }
        }
        if ((int)e->lines.size() >= NATIVE_SPEECH_MAX_ASSIGNED) {
            return false;
        }
    }
    doc->Checkpoint();
    if (overlay::SpeechEntry* w = doc->SpeechEdit(p)) {
        w->lines.push_back(id);
    }
    return true;
}

// Cmd shortcuts (ImGui turns the Mac's Cmd into its Ctrl), and the gizmo's
// and Delete's keys while nothing takes text.
static void Shortcuts(const NativeEditorFrame* f) {
    Document* doc = DocumentOf(f);
    if (doc == nullptr) {
        return;
    }
    ImGuiIO& io = ImGui::GetIO();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S)) {
        doc->Save();
    }
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z)) {
        doc->Redo();
    } else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Z)) {
        doc->Undo();
    }
    if (io.WantTextInput || io.KeyCtrl || io.KeySuper) {
        return;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_T, false)) {
        g_gizmo = Gizmo::Move;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_R, false)) {
        g_gizmo = Gizmo::Rotate;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Delete, false) || ImGui::IsKeyPressed(ImGuiKey_Backspace, false)) {
        NativeEditorPlaced p;
        if (SelectedPlaced(f, doc, &p) && p.type != 0) {
            ToggleDelete(doc, p);
        }
    }
}

static void MarkApplied(Document& doc) { doc.MarkApplied(); }

void frontline::editor::BuildUI(const NativeEditorFrame* f, const PictureRect& picture) {
    ImGuizmo::BeginFrame();
    if (g_resetAsked.exchange(false)) {
        // The stage restarted (Apply, or a level change): the game loaded each
        // overlay as saved. The camera and the selection stay for the same
        // stage; another stage resets them below.
        frontline::editor::ForEachDocument(MarkApplied);
        frontline::editor::Types().MarkApplied();
        g_previewValid = false;  // the game applied the files' lighting anew
    }
    if (f != nullptr && (f->mission != g_lastMission || f->stage != g_lastStage)) {
        // A new level: start from its camera, and forget a selection from another.
        if (g_lastMission != -1) {
            SelectPlaced(-1);
        }
        g_lastMission = f->mission;
        g_lastStage = f->stage;
        g_cam.init = false;
    }
    if (f != nullptr) {
        // Which clones are records now; a selected pending clone that was
        // applied becomes that record.
        MapClones(f, DocumentOf(f));
        if (g_selKind == Selected::Clone && g_selClone >= 0 && g_selClone < (int)g_cloneRecord.size() &&
            g_cloneRecord[g_selClone] >= 0) {
            SelectPlaced(g_cloneRecord[g_selClone]);
        }
    }
    if (f != nullptr && !g_cam.init && GameCameraPlaced(f)) {
        CameraFromGame(f);
    }
    // The game freezes only once the camera has started from the level's:
    // frozen sooner (the overlay shown from boot), it would never be placed.
    g_cameraReady.store(g_cam.init);
    if (g_initialSelection && g_selectedRecord.load() >= 0) {
        g_selKind = Selected::Placed;  // FRONTLINE_EDITOR_SELECT
    }
    g_initialSelection = false;
    if (g_cam.init) {
        ControlCamera(f);
    }
    PublishCamera(g_cam.init && g_freeCamera.load());

    MainWindow(f);
    ObjectsWindow(f);
    InspectorWindow(f);
    LevelWindow(f, picture);
    ViewmodelWindow(f, picture);
    SquadWindow(f);
    frontline::editor::ImportsWindow(f != nullptr ? f->mission : 0, f != nullptr ? f->stage : 0,
                                     f != nullptr ? f->difficulty : 0, DocumentOf(f));
    frontline::editor::SpeechWindow(f);
    // FRONTLINE_EDITOR_SPEECH_GIVE=<line id> (with FRONTLINE_EDITOR_SELECT and
    // FRONTLINE_OVERLAYS at a scratch folder): the selected soldier is given the
    // line and the stage's overlay saved, once the game runs (headless tests).
    static bool gaveFromEnv = false;
    if (!gaveFromEnv && f != nullptr && frontline::editor::FramesSinceReset() > 5) {
        gaveFromEnv = true;
        if (const char* give = std::getenv("FRONTLINE_EDITOR_SPEECH_GIVE"); give != nullptr && *give != 0) {
            Document* doc = DocumentOf(f);
            bool ok = frontline::editor::GiveSelectedSoldier(f, give) && doc != nullptr && doc->Save();
            std::fprintf(stderr, "frontline: editor speech give test: %s (%s)\n", ok ? "saved" : "failed",
                         doc != nullptr ? doc->status.c_str() : "no document");
        }
    }
    // FRONTLINE_EDITOR_INSIGNIA_GIVE=<set> (stickers.json's): the same with a set
    // of insignia.
    static bool gaveInsignia = false;
    if (!gaveInsignia && f != nullptr && f->selected >= 0 && frontline::editor::FramesSinceReset() > 5) {
        gaveInsignia = true;
        const char* give = std::getenv("FRONTLINE_EDITOR_INSIGNIA_GIVE");
        for (int i = 0; give != nullptr && *give != 0 && i < f->numPlaced; i++) {
            if (f->placed[i].index == f->selected) {
                Document* doc = DocumentOf(f);
                std::vector<std::string> wear = doc->InsigniaFor(f->placed[i]);
                wear.push_back(give);
                doc->SetInsignia(f->placed[i], wear);
                std::fprintf(stderr, "frontline: editor insignia give test: %s (%s)\n", doc->Save() ? "saved" : "failed",
                             doc->status.c_str());
            }
        }
    }
    if (f != nullptr) {
        SendLightingPreview(f, DocumentOf(f));
        Shortcuts(f);
        DrawGizmo(f, picture, DocumentOf(f));
        DrawVolumes(f, picture);
        DrawSquad(f, picture);
        DrawMarkers(f, picture);
    }
}

bool frontline::editor::FreezeWanted() {
    // After a restart, the stage runs a moment (its scripts start, soldiers
    // appear) before it freezes again.
    constexpr int kRunFrames = 90;
    return g_freeze.load(std::memory_order_relaxed) && g_cameraReady.load(std::memory_order_relaxed) &&
           frontline::editor::FramesSinceReset() >= kRunFrames;
}

int frontline::editor::SelectedRecord() { return g_selectedRecord.load(std::memory_order_relaxed); }

void frontline::editor::ResetUI() {
    pthread_mutex_lock(&g_camLock);
    g_camLive = false;
    pthread_mutex_unlock(&g_camLock);
    g_cameraReady.store(false);
    g_resetAsked.store(true);
}

extern "C" int NativeEditorCamera(float rows[3][3], float position[3]) {
    pthread_mutex_lock(&g_camLock);
    const bool live = g_camLive && frontline::editor::OverlayVisible();
    if (live) {
        std::memcpy(rows, g_camRows, sizeof(g_camRows));
        std::memcpy(position, g_camPos, sizeof(g_camPos));
    }
    pthread_mutex_unlock(&g_camLock);
    return live;
}

#endif  // FRONTLINE_EDITOR
