// Rewritten's grenade danger indicator (GP13's G4; weapons/EnemyGrenades.h).
// The design is in docs/port/enemy-grenades-plan.md.
//
// Every live hand grenade (thrown types 3 and 4, anyone's) within its blast
// radius plus kMargin of the player gets a marker: a stick grenade glyph on a
// ring around the crosshair, in the grenade's direction from where the
// player looks (ahead at the top, behind at the bottom), with an arrow
// beyond it pointing the same way. It fades in, then pulses faster and turns
// red as the fuse runs down.
//
// - Tracking: CThrownBullet::CheckEnemies (each frame of a thrown bullet's
//   update) calls NativeTrackGrenade, which marks the grenade seen.
//   NativeGrenadeIndicatorUpdate keeps the ones seen since its last call, so
//   a grenade that went off or was freed drops out by itself.
// - Drawing: from UserInterface::Draw beside the damage vignette. The glyph
//   and the arrow are textures made here (like the vignette's), drawn as
//   quads with DrawPoly at priority 0x6E: over the vignette (0x6D), under
//   the HUD (0x6F). Coordinates are the 2D's 640 x 448, centred in
//   widescreen.
//
// Switches: the Enemy grenades setting (NativeEnemyGrenades());
// FRONTLINE_GRENADE_TRACE=1 logs each grenade as its marker appears;
// FRONTLINE_GRENADE_INDICATOR_TEST=1 draws four still markers (ahead, right,
// behind, left, at fuse 100/70/40/10%) for checking the look headless;
// FRONTLINE_GRENADE_DROP=<s>[:<degrees>] drops a live stick grenade 6.5 from
// the player (inside the marker's reach, outside the blast) `s` seconds into
// the stage, `degrees` clockwise from the view (default 45).

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "script/ScriptGameObject.h"
#include "render/Screen.h"
#include "ui/ShellMenu.h"
#include "script/ScriptTypes.h"
#include "weapons/BulletFactory.h"
#include "core/Memory.h"
#include "player/PlayerObject.h"
#include "render/Sprite.h"
#include "weapons/ThrownBullet.h"
#include "math/Vector.h"
#include "weapons/EnemyGrenades.h"
#include "frontline/hooks.h"
#include "render/MakeShapeFile.h"

namespace {

const ERenderPriority kPriority = (ERenderPriority)0x6E;  // over the vignette, under the HUD
const int kGlyphSize = 64;
const int kArrowSize = 32;
const float kMargin = 1.0f;        // shown within the blast radius plus this
const float kRing = 74.0f;         // the glyphs' ring around the crosshair (2D units, of 448 high)
const float kGlyph = 44.0f;        // glyph height
const float kArrow = 22.0f;        // arrow height
const float kArrowOut = 37.0f;     // the arrow's centre beyond the glyph's
const float kFadeIn = 0.15f;       // s
// 2D units aren't square: 640 x 448 fills a 4:3 picture, so a unit is
// 0.933 times as wide as it is tall. Widths are divided by this.
const float kUnitAspect = (448.0f * 4.0f / 3.0f) / 640.0f;
const float kFrame = 1.0f / 60.0f; // the UI updates once a game frame

const int kMaxTracked = 16;
struct Tracked {
    CThrownBullet* grenade;
    bool seen;          // updated since the indicator's last update
    bool marked;        // has a marker this frame
    float shown;        // s on screen (0: not yet)
    float phase;        // the pulse's
    float closest;      // to the player, for the trace
};
Tracked s_tracked[kMaxTracked];

CSprite* s_glyph;
CSprite* s_arrow;

// Two quads per marker; the render list keeps a pointer to the vertices
// until the frame is drawn, so each draw has its own.
const int kMaxMarkers = 8;
_spritepolyvert s_verts[kMaxMarkers * 2][4];

bool Hand(const CThrownBullet* g) { return g->m_type == 3 || g->m_type == 4; }

bool Showing() { return NativeEnemyGrenades() != 0 && !g_bInMultiplayerMode; }

float Clamp01(float x) { return x < 0.0f ? 0.0f : x > 1.0f ? 1.0f : x; }

// Signed distance (in the glyph's units) from `p` to a box centred at `c`
// with half sizes `h` and corner radius `r`, in the grenade's own frame.
float BoxDistance(float px, float py, float cx, float cy, float hx, float hy, float r) {
    float qx = fabsf(px - cx) - (hx - r);
    float qy = fabsf(py - cy) - (hy - r);
    float ox = qx > 0.0f ? qx : 0.0f;
    float oy = qy > 0.0f ? qy : 0.0f;
    float inside = qx > qy ? qx : qy;
    return sqrtf(ox * ox + oy * oy) + (inside < 0.0f ? inside : 0.0f) - r;
}

// The stick grenade: a can-shaped head, a metal collar and a long wooden
// handle with a cap at its end, lying from bottom left (the cap) to top right
// (the head). Light colors with a dark outline, so it reads on any scene and
// takes the vertex color's red. Antialiased from distances, not samples.
CSprite* MakeGlyph() {
    const int n = kGlyphSize;
    u8* rgba = (u8*)DWI_alloc("Native grenade glyph pixels", n * n * 4, 0x400);
    if (rgba == NULL) {
        return NULL;
    }
    // The grenade's axis, in pixels.
    const float x0 = 0.17f * n, y0 = 0.83f * n;  // the cap's end
    const float x1 = 0.83f * n, y1 = 0.17f * n;  // the head's top
    const float len = sqrtf((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0));
    const float ax = (x1 - x0) / len, ay = (y1 - y0) / len;
    const float outline = 3.0f;  // pixels
    struct Part {
        float a0, a1, half, round;  // along the axis (0..1), half width, corner radius (of len)
        u8 r, g, b;
    };
    const Part parts[] = {
        {0.00f, 0.62f, 0.056f, 0.02f, 226, 206, 168},  // the wooden handle
        {0.00f, 0.05f, 0.078f, 0.02f, 150, 150, 150},  // its end cap
        {0.58f, 0.65f, 0.100f, 0.01f, 170, 170, 170},  // the collar
        {0.63f, 1.00f, 0.135f, 0.035f, 240, 240, 236}, // the head, a can longer than it's wide
        {0.93f, 0.97f, 0.136f, 0.01f, 120, 120, 118},  // the ring near the head's top
    };
    const int numParts = sizeof(parts) / sizeof(parts[0]);
    for (int y = 0; y < n; y++) {
        for (int x = 0; x < n; x++) {
            float dx = x + 0.5f - x0;
            float dy = y + 0.5f - y0;
            float along = (dx * ax + dy * ay) / len;      // 0..1 cap to head
            float across = (-dx * ay + dy * ax) / len;    // across the axis
            float best = 1e9f;
            int which = 0;
            for (int i = numParts - 1; i >= 0; i--) {     // the head and collar win overlaps
                const Part& p = parts[i];
                float d = BoxDistance(along, across, 0.5f * (p.a0 + p.a1), 0.0f, 0.5f * (p.a1 - p.a0), p.half,
                                      p.round) * len;
                if (d < best - 0.5f) {
                    best = d;
                    which = i;
                }
            }
            float fill = Clamp01(0.5f - best);
            float cover = Clamp01(0.5f - (best - outline));
            // A little shading across the head and handle: lighter on top.
            float shade = 1.0f - 0.18f * Clamp01(0.5f + across * 3.0f);
            const Part& p = parts[which];
            u8* out = rgba + (y * n + x) * 4;
            out[0] = (u8)(fill * p.r * shade + (1.0f - fill) * 20.0f);
            out[1] = (u8)(fill * p.g * shade + (1.0f - fill) * 16.0f);
            out[2] = (u8)(fill * p.b * shade + (1.0f - fill) * 14.0f);
            out[3] = (u8)(cover * 255.0f + 0.5f);
        }
    }
    ShapeFile* file = NativeMakeShapeFile(rgba, n, n, "Native grenade glyph");
    MEM_free(rgba);
    return new CSprite(file, kPriority);
}

// Distance (pixels, negative inside) from (x, y) to a triangle, as the
// largest of its edges' outward distances (exact enough for antialiasing).
float TriangleDistance(float x, float y, const float tx[3], const float ty[3]) {
    float cx = (tx[0] + tx[1] + tx[2]) / 3.0f, cy = (ty[0] + ty[1] + ty[2]) / 3.0f;
    float d = -1e9f;
    for (int e = 0; e < 3; e++) {
        float ex = tx[(e + 1) % 3] - tx[e], ey = ty[(e + 1) % 3] - ty[e];
        float el = sqrtf(ex * ex + ey * ey);
        float nx = ey / el, ny = -ex / el;
        if ((cx - tx[e]) * nx + (cy - ty[e]) * ny > 0.0f) {  // point it away from the middle
            nx = -nx;
            ny = -ny;
        }
        float de = (x - tx[e]) * nx + (y - ty[e]) * ny;
        d = de > d ? de : d;
    }
    return d;
}

// A chevron pointing up: a triangle with a smaller one cut from its base,
// light with a dark outline.
CSprite* MakeArrow() {
    const int n = kArrowSize;
    u8* rgba = (u8*)DWI_alloc("Native grenade arrow pixels", n * n * 4, 0x400);
    if (rgba == NULL) {
        return NULL;
    }
    // The outer triangle (tip, right, left) and the notch, whose sides run
    // parallel to the outer ones, leaving arms about a quarter wide.
    const float ox[3] = {0.50f * n, 0.90f * n, 0.10f * n};
    const float oy[3] = {0.14f * n, 0.82f * n, 0.82f * n};
    const float cx[3] = {0.50f * n, 0.90f * n, 0.10f * n};
    const float cy[3] = {0.56f * n, 1.24f * n, 1.24f * n};
    const float outline = 2.0f;
    for (int y = 0; y < n; y++) {
        for (int x = 0; x < n; x++) {
            float sx = x + 0.5f, sy = y + 0.5f;
            float outer = TriangleDistance(sx, sy, ox, oy);
            float notch = TriangleDistance(sx, sy, cx, cy);
            float d = outer > -notch ? outer : -notch;
            float fill = Clamp01(0.5f - d);
            float cover = Clamp01(0.5f - (d - outline));
            u8* out = rgba + (y * n + x) * 4;
            out[0] = (u8)(fill * 240.0f + (1.0f - fill) * 20.0f);
            out[1] = (u8)(fill * 240.0f + (1.0f - fill) * 16.0f);
            out[2] = (u8)(fill * 236.0f + (1.0f - fill) * 14.0f);
            out[3] = (u8)(cover * 255.0f + 0.5f);
        }
    }
    ShapeFile* file = NativeMakeShapeFile(rgba, n, n, "Native grenade arrow");
    MEM_free(rgba);
    return new CSprite(file, kPriority);
}

// A quad of `sprite` centred at (cx, cy) in 2D units, `w` x `h` (h in units,
// w in square units), turned so its top faces (ux, uy) (unit, screen down
// positive), in `color` (0x80 full) and `alpha` (0..0x80).
void DrawQuad(CSprite* sprite, _spritepolyvert* v, float cx, float cy, float w, float h, float ux, float uy,
              const u8 color[3], u8 alpha) {
    // The quad's right is the up direction turned clockwise.
    float rx = -uy, ry = ux;
    const float corners[4][4] = {{-0.5f, -0.5f, 0, 0}, {0.5f, -0.5f, 1, 0}, {0.5f, 0.5f, 1, 1}, {-0.5f, 0.5f, 0, 1}};
    for (int i = 0; i < 4; i++) {
        float lx = corners[i][0] * w;
        float ly = corners[i][1] * h;  // down positive; the top is -h/2
        float x = cx + (lx * rx - ly * ux) / kUnitAspect;
        float y = cy + (lx * ry - ly * uy);
        v[i].x = x * g_screen.m_widthScale;
        v[i].y = y * g_screen.m_heightScale;
        v[i].z = 0.0f;
        v[i].u = corners[i][2];
        v[i].v = corners[i][3];
        v[i].color[0] = color[0];
        v[i].color[1] = color[1];
        v[i].color[2] = color[2];
        v[i].color[3] = alpha;
    }
    sprite->DrawPoly(v, 4, CSprite::POLY_TRIANGLE_FAN);
}

// One marker: `angle` (radians, clockwise from straight ahead), `fuse`
// (1 just thrown .. 0 going off), `fade` (0..1), `phase` (the pulse's).
void DrawMarker(int index, float angle, float fuse, float fade, float phase) {
    float ux = sinf(angle), uy = -cosf(angle);   // outward on screen
    float cx = 320.0f, cy = 224.0f;
    float pulse = 0.5f + 0.5f * sinf(phase);
    float urgency = 1.0f - Clamp01(fuse);
    float size = 1.0f + 0.10f * pulse * (0.4f + urgency);
    // White to red as the fuse runs down; brighter on each pulse.
    float red = Clamp01(1.15f * urgency - 0.05f);
    u8 color[3] = {0x80, (u8)(0x80 * (1.0f - 0.65f * red)), (u8)(0x80 * (1.0f - 0.65f * red))};
    float a = fade * (0.78f + 0.22f * pulse);
    u8 alpha = (u8)(Clamp01(a) * 0x80 + 0.5f);
    _spritepolyvert* glyphVerts = s_verts[index * 2];
    _spritepolyvert* arrowVerts = s_verts[index * 2 + 1];
    float gx = cx + ux * kRing / kUnitAspect;
    float gy = cy + uy * kRing;
    DrawQuad(s_glyph, glyphVerts, gx, gy, kGlyph * size, kGlyph * size, 0.0f, -1.0f, color, alpha);
    float ax = cx + ux * (kRing + kArrowOut) / kUnitAspect;
    float ay = cy + uy * (kRing + kArrowOut);
    DrawQuad(s_arrow, arrowVerts, ax, ay, kArrow * size, kArrow * size, ux, uy, color, alpha);
}

bool Ready() {
    if (s_glyph == NULL) {
        s_glyph = MakeGlyph();
    }
    if (s_arrow == NULL) {
        s_arrow = MakeArrow();
    }
    return s_glyph != NULL && s_arrow != NULL;
}

bool TraceOn() {
    static const bool on = [] {
        const char* env = getenv("FRONTLINE_GRENADE_TRACE");
        return env != NULL && strcmp(env, "0") != 0;
    }();
    return on;
}

// FRONTLINE_GRENADE_DROP: when (s of drawing) and where; done once.
float s_dropAt = -1.0f;
float s_dropAngle = 45.0f;
float s_drawn;  // s the indicator has been called this stage
bool s_dropped;
float s_testPhase;

void ReadDrop() {
    static bool read;
    if (read) {
        return;
    }
    read = true;
    const char* env = getenv("FRONTLINE_GRENADE_DROP");
    if (env != NULL) {
        float at = 0.0f, angle = 45.0f;
        int n = sscanf(env, "%f:%f", &at, &angle);
        if (n >= 1) {
            s_dropAt = at;
            s_dropAngle = n >= 2 ? angle : 45.0f;
        }
    }
}

void Drop(CPlayerObject* player) {
    CVector3 me, look, side;
    player->GetPosition(me);
    player->m_camera.GetForward(look);
    player->m_camera.GetRightward(side);
    float a = s_dropAngle * 0.017453292f;
    float fl = sqrtf(look.x * look.x + look.y * look.y), rl = sqrtf(side.x * side.x + side.y * side.y);
    if (fl < 1e-4f || rl < 1e-4f) {
        return;
    }
    float ca = cosf(a) * 6.5f, sa = sinf(a) * 6.5f;
    CVector3 at(me.x + look.x / fl * ca + side.x / rl * sa, me.y + look.y / fl * ca + side.y / rl * sa, me.z + 1.0f);
    CVector3 down(0.0f, 0.0f, -1.0f);
    // The stick grenade's thrown type (4), as a soldier's (collision 10),
    // from no one, barely moving.
    CBullet* b = g_pBulletFactory->CreateBullet(4, false, at, down, 0.01f, (EClsnId)10, 0.0f, NULL);
    if (TraceOn()) {
        fprintf(stderr, "[grenades] test drop at %.1f s, %.0f degrees: grenade %p at %.1f %.1f %.1f\n", s_drawn,
                s_dropAngle, (void*)b, at.x, at.y, at.z);
    }
}

bool TestOn() {
    static const bool on = [] {
        const char* env = getenv("FRONTLINE_GRENADE_INDICATOR_TEST");
        return env != NULL && strcmp(env, "0") != 0;
    }();
    return on;
}

}  // namespace

void NativeTrackGrenade(CThrownBullet* grenade) {
    if (grenade == NULL || !Hand(grenade) || grenade->m_dead) {
        return;
    }
    Tracked* slot = NULL;
    for (int i = 0; i < kMaxTracked; i++) {
        if (s_tracked[i].grenade == grenade) {
            s_tracked[i].seen = true;
            return;
        }
        if (slot == NULL && s_tracked[i].grenade == NULL) {
            slot = &s_tracked[i];
        }
    }
    if (slot != NULL) {
        slot->grenade = grenade;
        slot->seen = true;
        slot->shown = 0.0f;
        slot->phase = 0.0f;
        slot->closest = 1e9f;
        if (TraceOn()) {
            fprintf(stderr, "[grenades] tracking grenade %p (thrown type %d)\n", (void*)grenade, grenade->m_type);
        }
    } else if (TraceOn()) {
        fprintf(stderr, "[grenades] indicator: no room to track grenade %p\n", (void*)grenade);
    }
}

// How far `g` may be from the player and still have a marker.
static float Reach(const CThrownBullet* g) { return g->m_pProps->m_radius * NativeGrenadeRadiusScale() + kMargin; }

// How much of its fuse is left, 1 to 0.
static float Fuse(const CThrownBullet* g) {
    float life = (float)g->m_pProps->m_lifetime;
    return life > 0.0f ? g->field_0x90 / life : 1.0f;
}

// Clockwise from where the player looks, across the ground (z up): the
// camera's forward and right, flattened.
static float Bearing(CPlayerObject* player, float dx, float dy) {
    CVector3 look, side;
    player->m_camera.GetForward(look);
    player->m_camera.GetRightward(side);
    float fl = sqrtf(look.x * look.x + look.y * look.y);
    float rl = sqrtf(side.x * side.x + side.y * side.y);
    if (!(fl > 1e-4f) || !(rl > 1e-4f)) {
        return 0.0f;
    }
    return atan2f((dx * side.x + dy * side.y) / rl, (dx * look.x + dy * look.y) / fl);
}

void NativeGrenadeIndicatorUpdate(CPlayerObject* player) {
    bool show = Showing() && player != NULL;
    int markers = 0;
    ReadDrop();
    if (player != NULL) {
        s_drawn += kFrame;
        if (s_dropAt >= 0.0f && !s_dropped && s_drawn >= s_dropAt) {
            s_dropped = true;
            Drop(player);
        }
    }
    if (show && TestOn()) {
        s_testPhase += kFrame * 10.0f;
        markers = 4;
    }
    CVector3 me;
    if (show) {
        player->GetPosition(me);
    }
    for (int i = 0; i < kMaxTracked; i++) {
        Tracked& t = s_tracked[i];
        t.marked = false;
        if (t.grenade == NULL) {
            continue;
        }
        if (!t.seen || t.grenade->m_dead || !Hand(t.grenade)) {
            if (TraceOn()) {
                CVector3 cam;
                if (player != NULL) {
                    player->m_camera.GetPosition(cam);
                }
                fprintf(stderr, "[grenades] grenade %p gone; it came within %.1f of the player (player at %.1f %.1f %.1f, "
                        "camera %.1f %.1f %.1f, grenade last at %.1f %.1f %.1f)\n", (void*)t.grenade, t.closest, me.x,
                        me.y, me.z, cam.x, cam.y, cam.z, t.grenade->m_position.x, t.grenade->m_position.y,
                        t.grenade->m_position.z);
            }
            t.grenade = NULL;  // gone off, or freed
            continue;
        }
        t.seen = false;
        if (!show || markers >= kMaxMarkers) {
            continue;
        }
        CThrownBullet* g = t.grenade;
        float dx = g->m_position.x - me.x;
        float dy = g->m_position.y - me.y;
        float dz = g->m_position.z - me.z;
        float dist = sqrtf(dx * dx + dy * dy + dz * dz);
        t.closest = dist < t.closest ? dist : t.closest;
        if (dist > Reach(g)) {
            t.shown = 0.0f;
            continue;
        }
        float fuse = Fuse(g);
        if (t.shown == 0.0f && TraceOn()) {
            fprintf(stderr, "[grenades] indicator: grenade %p %.1f away (reach %.1f), %.0f degrees clockwise, "
                    "fuse %.0f%%\n", (void*)g, dist, Reach(g), Bearing(player, dx, dy) * 57.29578f, fuse * 100.0f);
        }
        t.shown += kFrame;
        // Faster as the fuse runs down: from about 1.3 to 4 pulses a second.
        t.phase += kFrame * (8.0f + 18.0f * (1.0f - Clamp01(fuse)));
        t.marked = true;
        markers++;
    }
}

void NativeGrenadeIndicator(CPlayerObject* player) {
    if (!Showing() || player == NULL) {
        return;
    }
    int markers = 0;
    if (TestOn() && Ready()) {
        for (int i = 0; i < 4; i++) {
            DrawMarker(markers++, i * 1.5707964f, 1.0f - 0.3f * i, 1.0f, s_testPhase + i);
        }
    }
    CVector3 me;
    player->GetPosition(me);
    for (int i = 0; i < kMaxTracked; i++) {
        const Tracked& t = s_tracked[i];
        if (t.grenade == NULL || !t.marked || markers >= kMaxMarkers || !Ready()) {
            continue;
        }
        const CThrownBullet* g = t.grenade;
        float angle = Bearing(player, g->m_position.x - me.x, g->m_position.y - me.y);
        DrawMarker(markers++, angle, Fuse(g), Clamp01(t.shown / kFadeIn), t.phase);
    }
}
