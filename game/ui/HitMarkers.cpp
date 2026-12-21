// Rewritten's hit markers (ui/HitMarkers.h; the design is in
// docs/port/regen-health-plan.md, "Hit markers").
//
// The compass's own hit markers (UserInterface::DrawHitStatus) only say
// front, right, back or left, and go with the compass when the HUD setting
// hides it. These replace them then: each hit leaves a red arc on a ring
// around the crosshair, in the direction it came from, measured clockwise
// from where the player looks (ahead at the top). The source is kept as a
// point in the world, so the arc swings round as the player turns. An arc
// holds for kHold seconds, then fades out over kFade. A hit within kMerge of
// an arc's direction refreshes that arc instead of adding one.
//
// - Where hits come from: bullets and thrown objects from their shooter (or
//   back along their path), blasts from their centre, blows from whoever
//   struck (or the blow's centre), and the scripts' PlayerAddHitDirection from
//   a side. Falls mark every side in the original, so they get no arc here;
//   the damage vignette's flash shows them.
// - Drawing: from UserInterface::Draw, before the grenade indicator. The arc
//   is a texture made here (as the vignette's and the grenade glyph's are),
//   drawn as rotated quads at priority 0x6E: over the vignette (0x6D), under
//   the HUD (0x6F), on a ring outside the grenade markers'. Coordinates are
//   the 2D's 640 x 448, centred in widescreen.
//
// Switches: the HUD setting (NativeShowCompass(), FRONTLINE_COMPASS=0|1);
// FRONTLINE_HIT_TRACE=1 logs each hit and where it came from;
// FRONTLINE_HIT_TEST=<s>:<degrees>,... makes a hit `s` seconds into the stage
// from `degrees` clockwise of the view, 15 away, for checking headless.

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "world/SceneNode.h"
#include "ui/Pause.h"
#include "render/Screen.h"
#include "ui/ShellMenu.h"
#include "core/Memory.h"
#include "player/PlayerObject.h"
#include "render/Sprite.h"
#include "math/Vector.h"
#include "ui/HitMarkers.h"
#include "frontline/hooks.h"
#include "render/MakeShapeFile.h"

namespace {

const ERenderPriority kPriority = (ERenderPriority)0x6E;  // over the vignette, under the HUD
const int kTexWidth = 128;
const int kTexHeight = 32;
const float kRing = 132.0f;        // the arcs' ring around the crosshair (2D units, of 448 high)
const float kArcWidth = 118.0f;    // the quad's width (2D units); the arc spans about 52 degrees
const float kHold = 0.6f;          // s at full strength
const float kFade = 1.4f;          // s fading out after that
const float kMerge = 0.35f;        // radians: closer hits share an arc
const float kUnseenRange = 20.0f;  // a hit with no source is taken from this far back along its path
// 2D units aren't square: 640 x 448 fills a 4:3 picture, so a unit is
// 0.933 times as wide as it is tall. Widths are divided by this.
const float kUnitAspect = (448.0f * 4.0f / 3.0f) / 640.0f;
const float kFrame = 1.0f / 60.0f;  // the UI updates once a game frame

const int kMaxMarkers = 8;
struct Marker {
    bool live;
    float x, y;    // where the hit came from, in the world
    float age;     // s since the latest hit from there
};
Marker s_markers[kMaxMarkers];

CSprite* s_arc;
// The render list keeps a pointer to the vertices until the frame is drawn,
// so each arc drawn has its own.
_spritepolyvert s_verts[kMaxMarkers][4];

bool On() { return !g_bInMultiplayerMode && NativeShowCompass() == 0; }

float Clamp01(float x) { return x < 0.0f ? 0.0f : x > 1.0f ? 1.0f : x; }

bool TraceOn() {
    static const bool on = [] {
        const char* env = getenv("FRONTLINE_HIT_TRACE");
        return env != NULL && strcmp(env, "0") != 0;
    }();
    return on;
}

// The arc: part of a ring whose curve matches the drawn ring's, thickest in
// the middle and tapering to points, red with a dark edge so it reads on any
// scene. Antialiased from distances.
CSprite* MakeArc() {
    const int w = kTexWidth, h = kTexHeight;
    u8* rgba = (u8*)DWI_alloc("Native hit marker pixels", w * h * 4, 0x400);
    if (rgba == NULL) {
        return NULL;
    }
    // Pixels per 2D unit, and the ring's radius and centre in pixels.
    const float scale = w / kArcWidth;
    const float radius = kRing * scale;
    const float cx = 0.5f * w;
    const float cy = 7.0f + radius;   // the arc's top a few pixels below the texture's
    const float half = 6.0f;          // half the arc's thickness at its middle (pixels)
    const float span = 0.42f;         // radians either side of the middle
    const float edge = 1.5f;          // the dark edge (pixels)
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            float dx = x + 0.5f - cx;
            float dy = y + 0.5f - cy;
            float r = sqrtf(dx * dx + dy * dy);
            float a = atan2f(dx, -dy);             // 0 at the top
            float taper = 1.0f - (a / span) * (a / span);
            float d;                               // distance outside the arc (pixels)
            if (taper <= 0.0f) {
                d = 1e9f;
            } else {
                float t = half * sqrtf(taper);
                d = fabsf(r - (radius - half)) - t;
            }
            float fill = Clamp01(0.5f - d);
            float cover = Clamp01(0.5f - (d - edge));
            // Brighter toward the middle of the arc.
            float glow = 0.75f + 0.25f * Clamp01(taper);
            u8* out = rgba + (y * w + x) * 4;
            out[0] = (u8)(fill * 230.0f * glow + (1.0f - fill) * 40.0f);
            out[1] = (u8)(fill * 28.0f * glow + (1.0f - fill) * 4.0f);
            out[2] = (u8)(fill * 22.0f * glow + (1.0f - fill) * 4.0f);
            out[3] = (u8)(cover * 255.0f + 0.5f);
        }
    }
    ShapeFile* file = NativeMakeShapeFile(rgba, w, h, "Native hit marker");
    MEM_free(rgba);
    return new CSprite(file, kPriority);
}

// The arc's quad, centred on the ring at `angle` (clockwise from the top),
// its top facing outward, at `alpha` (0..0x80).
void DrawArc(_spritepolyvert* v, float angle, u8 alpha) {
    float ux = sinf(angle), uy = -cosf(angle);  // outward on screen, down positive
    float rx = -uy, ry = ux;                    // the quad's right
    float w = kArcWidth;
    float h = kArcWidth * kTexHeight / kTexWidth;
    // The texture's middle row sits half its height inside the ring's top.
    float c = kRing - 0.5f * h + 7.0f * kArcWidth / kTexWidth;
    float cx = 320.0f + ux * c / kUnitAspect;
    float cy = 224.0f + uy * c;
    const float corners[4][4] = {{-0.5f, -0.5f, 0, 0}, {0.5f, -0.5f, 1, 0}, {0.5f, 0.5f, 1, 1}, {-0.5f, 0.5f, 0, 1}};
    for (int i = 0; i < 4; i++) {
        float lx = corners[i][0] * w;
        float ly = corners[i][1] * h;
        float x = cx + (lx * rx - ly * ux) / kUnitAspect;
        float y = cy + (lx * ry - ly * uy);
        v[i].x = x * g_screen.m_widthScale;
        v[i].y = y * g_screen.m_heightScale;
        v[i].z = 0.0f;
        v[i].u = corners[i][2];
        v[i].v = corners[i][3];
        v[i].color[0] = 0x80;
        v[i].color[1] = 0x80;
        v[i].color[2] = 0x80;
        v[i].color[3] = alpha;
    }
    s_arc->DrawPoly(v, 4, CSprite::POLY_TRIANGLE_FAN);
}

// Clockwise from where the player looks to (x, y) in the world, across the
// ground (z up), from the camera's flattened forward and right.
bool Bearing(CPlayerObject* player, float x, float y, float* angle) {
    CVector3 me, look, side;
    player->GetPosition(me);
    player->m_camera.GetForward(look);
    player->m_camera.GetRightward(side);
    float fl = sqrtf(look.x * look.x + look.y * look.y);
    float rl = sqrtf(side.x * side.x + side.y * side.y);
    float dx = x - me.x, dy = y - me.y;
    if (fl < 1e-4f || rl < 1e-4f || dx * dx + dy * dy < 1e-6f) {
        return false;
    }
    float ahead = (dx * look.x + dy * look.y) / fl;
    float right = (dx * side.x + dy * side.y) / rl;
    *angle = atan2f(right, ahead);
    return true;
}

// The direction (x, y) world units from the player, clockwise `angle` from
// where it looks.
void FromView(CPlayerObject* player, float angle, float dist, float* x, float* y) {
    CVector3 me, look, side;
    player->GetPosition(me);
    player->m_camera.GetForward(look);
    player->m_camera.GetRightward(side);
    float fl = sqrtf(look.x * look.x + look.y * look.y);
    float rl = sqrtf(side.x * side.x + side.y * side.y);
    fl = fl > 1e-4f ? fl : 1.0f;
    rl = rl > 1e-4f ? rl : 1.0f;
    float ca = cosf(angle) * dist, sa = sinf(angle) * dist;
    *x = me.x + look.x / fl * ca + side.x / rl * sa;
    *y = me.y + look.y / fl * ca + side.y / rl * sa;
}

float AngleBetween(float a, float b) {
    float d = fmodf(fabsf(a - b), 6.2831855f);
    return d > 3.1415927f ? 6.2831855f - d : d;
}

// A hit from world point (x, y): refreshes the arc nearest its direction,
// or takes a free (or the oldest) one.
void Add(CPlayerObject* player, float x, float y, const char* what) {
    float angle;
    if (!Bearing(player, x, y, &angle)) {
        return;
    }
    Marker* best = NULL;
    for (int i = 0; i < kMaxMarkers; i++) {
        Marker& m = s_markers[i];
        float other;
        if (m.live && Bearing(player, m.x, m.y, &other) && AngleBetween(angle, other) < kMerge) {
            best = &m;
            break;
        }
    }
    if (best == NULL) {
        for (int i = 0; i < kMaxMarkers; i++) {
            Marker& m = s_markers[i];
            if (!m.live) {
                best = &m;
                break;
            }
            if (best == NULL || m.age > best->age) {
                best = &m;
            }
        }
    }
    best->live = true;
    best->x = x;
    best->y = y;
    best->age = 0.0f;
    if (TraceOn()) {
        fprintf(stderr, "[hits] %s: from %.0f degrees clockwise of the view\n", what, angle * 57.29578f);
    }
}

// FRONTLINE_HIT_TEST: when (s of drawing) and from where (degrees).
const int kMaxTests = 16;
float s_testAt[kMaxTests];
float s_testAngle[kMaxTests];
int s_numTests;
int s_nextTest;
float s_drawn;  // s the markers have been drawn this stage (unpaused)

void ReadTests() {
    static bool read;
    if (read) {
        return;
    }
    read = true;
    const char* text = getenv("FRONTLINE_HIT_TEST");
    while (text != NULL && *text != 0 && s_numTests < kMaxTests) {
        float at, angle;
        if (sscanf(text, "%f:%f", &at, &angle) != 2) {
            break;
        }
        s_testAt[s_numTests] = at;
        s_testAngle[s_numTests] = angle;
        s_numTests++;
        text = strchr(text, ',');
        if (text != NULL) {
            text++;
        }
    }
}

}  // namespace

void NativeHitFromTravel(CPlayerObject* player, ISceneNode* shooter, const CVector3& travel) {
    if (player == NULL || !On()) {
        return;
    }
    CVector3 from;
    if (shooter != NULL && shooter != (ISceneNode*)player) {
        shooter->GetPosition(from);
        Add(player, from.x, from.y, "bullet from its shooter");
        return;
    }
    float l = sqrtf(travel.x * travel.x + travel.y * travel.y);
    if (l < 1e-4f) {
        return;
    }
    player->GetPosition(from);
    Add(player, from.x - travel.x / l * kUnseenRange, from.y - travel.y / l * kUnseenRange, "bullet along its path");
}

void NativeHitFromPoint(CPlayerObject* player, ISceneNode* source, const CVector3& point) {
    if (player == NULL || !On()) {
        return;
    }
    if (source != NULL && source != (ISceneNode*)player) {
        CVector3 from;
        source->GetPosition(from);
        Add(player, from.x, from.y, "blow from its striker");
        return;
    }
    Add(player, point.x, point.y, "blast or blow from its centre");
}

void NativeHitFromSide(CPlayerObject* player, int side) {
    if (player == NULL || !On() || side < 1 || side > 4) {
        return;
    }
    // 1 front, 2 right, 3 back, 4 left: a quarter turn clockwise each.
    float x, y;
    FromView(player, (side - 1) * 1.5707964f, kUnseenRange, &x, &y);
    Add(player, x, y, "script's hit from a side");
}

void NativeHitMarkersUpdate(CPlayerObject* player) {
    if (player == NULL) {
        return;
    }
    bool paused = g_Pause.bIsGamePaused();
    ReadTests();
    if (!paused) {
        s_drawn += kFrame;
    }
    if (!On()) {
        for (int i = 0; i < kMaxMarkers; i++) {
            s_markers[i].live = false;
        }
        return;
    }
    while (s_nextTest < s_numTests && s_drawn >= s_testAt[s_nextTest]) {
        float x, y;
        FromView(player, s_testAngle[s_nextTest] * 0.017453292f, 15.0f, &x, &y);
        Add(player, x, y, "test hit");
        s_nextTest++;
    }
    for (int i = 0; i < kMaxMarkers; i++) {
        Marker& m = s_markers[i];
        if (m.live && !paused) {
            m.age += kFrame;
            m.live = m.age < kHold + kFade;
        }
    }
}

void NativeHitMarkers(CPlayerObject* player) {
    if (player == NULL || !On()) {
        return;
    }
    if (s_arc == NULL) {
        s_arc = MakeArc();
        if (s_arc == NULL) {
            return;
        }
    }
    for (int i = 0; i < kMaxMarkers; i++) {
        const Marker& m = s_markers[i];
        float angle;
        if (!m.live || !Bearing(player, m.x, m.y, &angle)) {
            continue;
        }
        float strength = m.age <= kHold ? 1.0f : 1.0f - (m.age - kHold) / kFade;
        // Ease the fade's end.
        strength = strength * strength * (3.0f - 2.0f * strength);
        u8 alpha = (u8)(Clamp01(strength) * 0x80 + 0.5f);
        DrawArc(s_verts[i], angle, alpha);
    }
}
