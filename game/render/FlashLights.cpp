// Rewritten's flash lighting (render/Lighting.h): gunfire and explosions
// light what's around them for a moment.
//
// The game has dynamic point lights (CLight): the world bin lights each
// compartment node with up to three of them over its baked color, and
// characters and props take the strongest (or, with corrected lighting, all
// of them per pixel). Levels place a few as lamps and fires, but nothing
// makes one for a shot or a blast. Here each gets one of the game's own
// instanced lights, playing a short animation that fades out and ends the
// light (CPropertyAnimLight::BeginUpdate, ANIMLIGHT_ONCE). They come from
// the instanced pool (10), so the scene's light list can't grow past what
// it was sized for; with the pool full a flash simply has no light.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "render/Light.h"
#include "math/Matrix.h"
#include "math/Vector.h"
#include "collision/Collision.h"
#include "collision/CollisionContact.h"
#include "collision/VolFiber.h"
#include "frontline/hooks.h"
#include "render/Lighting.h"
#include "world/Scene.h"
#include "world/WorldObject.h"

namespace {

// A light's animation: a color (0..255) and a strength a frame.
enum { kMostMuzzleFrames = 6, kMostBlastFrames = 40 };
AnimLightColor g_muzzleColors[kMostMuzzleFrames];
f32 g_muzzleStrengths[kMostMuzzleFrames];
AnimLightColor g_blastColors[kMostBlastFrames];
f32 g_blastStrengths[kMostBlastFrames];
MOH_animatedLight_Struct g_muzzle, g_blast;
bool g_made;

// How strong they are, in world units (a soldier stands about 3 tall) and frames.
// Without ray tracing they shine through walls, so they're kept faint and near.
// A strength over 1 is brighter than the lights on the disc can be.
struct Strength {
    f32 muzzleRadius;
    int muzzleFrames;
    f32 muzzle[kMostMuzzleFrames];
    f32 blastRadiusTimes, blastRadiusMin, blastRadiusMax;  // times how far it hurts
    int blastFrames;
    f32 blast, blastAfter;  // white-hot for two frames; and as the orange after them starts
};
const Strength kPlain = {7.0f, 4, {1.0f, 0.7f, 0.35f, 0.12f}, 3.0f, 10.0f, 36.0f, 26, 1.0f, 0.9f};
const Strength kTraced = {12.0f, 6, {1.9f, 1.6f, 1.0f, 0.55f, 0.25f, 0.1f}, 4.5f, 16.0f, 50.0f, 40, 3.5f, 2.6f};
const Strength& How() { return NativeRayTracing() != 0 ? kTraced : kPlain; }

const f32 kMuzzleAhead = 0.6f;   // in front of the muzzle, so the gun itself is lit from ahead
const f32 kPlayerAhead = 1.6f;   // the player's shots leave from the eye
const f32 kBlastRise = 0.8f;     // above the ground it went off on
// With ray tracing: how big what shines is. What's nearer to its middle doesn't
// shade it, so neither does the gun, or the barrel that blew up.
const f32 kMuzzleSize = 0.15f;
const f32 kBlastSizeTimes = 0.2f, kBlastSizeMin = 0.7f, kBlastSizeMax = 1.6f;
const f32 kOffWall = 0.2f;  // how far before a wall a light stays

void Animation(MOH_animatedLight_Struct& info, AnimLightColor* colors, f32* strengths, int frames, f32 radius) {
    info.mode = ANIMLIGHT_ONCE;
    info.numFrames = (s16)frames;
    info.radius = (s16)(radius * 16.0f);
    info.colors = colors;
    info.intensities = strengths;
}

void Make() {
    if (g_made) {
        return;
    }
    g_made = true;
    const Strength& how = How();
    // A shot: a warm white that is gone in a few frames.
    for (int i = 0; i < how.muzzleFrames; i++) {
        g_muzzleColors[i][0] = 255, g_muzzleColors[i][1] = 208, g_muzzleColors[i][2] = 140, g_muzzleColors[i][3] = 255;
        g_muzzleStrengths[i] = how.muzzle[i];
    }
    Animation(g_muzzle, g_muzzleColors, g_muzzleStrengths, how.muzzleFrames, how.muzzleRadius);
    // FRONTLINE_FLASH_HOLD=<frames>: a shot's light stays at full strength
    // that long, to catch it in a frame dump.
    if (const char* hold = getenv("FRONTLINE_FLASH_HOLD")) {
        static AnimLightColor colors[600];
        static f32 strengths[600];
        int frames = atoi(hold);
        frames = frames < 1 ? 1 : frames > 600 ? 600 : frames;
        for (int i = 0; i < frames; i++) {
            for (int c = 0; c < 4; c++) {
                colors[i][c] = g_muzzleColors[0][c];
            }
            strengths[i] = how.muzzle[0];
        }
        Animation(g_muzzle, colors, strengths, frames, how.muzzleRadius);
    }
    // A blast: white-hot for two frames, then orange dying away to red.
    for (int i = 0; i < how.blastFrames; i++) {
        const f32 t = (f32)i / (how.blastFrames - 1);
        g_blastColors[i][0] = 255;
        g_blastColors[i][1] = (u8)(i < 2 ? 236 : 190.0f - 90.0f * t);
        g_blastColors[i][2] = (u8)(i < 2 ? 200 : 110.0f - 90.0f * t);
        g_blastColors[i][3] = 255;
        g_blastStrengths[i] = i < 2 ? how.blast : (1.0f - t) * (1.0f - t) * how.blastAfter;
    }
    Animation(g_blast, g_blastColors, g_blastStrengths, how.blastFrames, how.blastRadiusMin);
}

// How far along `dir` the level's first wall is, or -1 if there's none within `end`.
f32 WallAhead(const CVector3& from, const CVector3& dir, f32 end) {
    if (g_scene.m_world == NULL) {
        return -1.0f;
    }
    CLine3 line;
    line.SetSE(from, CVector3(from.x + dir.x * end, from.y + dir.y * end, from.z + dir.z * end));
    CVolFiber probe(line);
    CCollision clsn;
    const IVolume* world = g_scene.m_world->GetWorldBoundingVolume((ISceneNode::EVolumeType)0);
    if (world->TestCollision(probe, clsn, true) == CLSN_NONE || clsn.m_pContacts == NULL) {
        return -1.0f;
    }
    const CVector3& hit = clsn.m_pContacts->m_point;
    const f32 along = (hit.x - from.x) * dir.x + (hit.y - from.y) * dir.y + (hit.z - from.z) * dir.z;
    return along > 0.0f ? along : 0.0f;
}

// `ahead` along `dir`, but not past a wall, where a light would shine into it: with
// ray tracing nothing of it would be seen on this side.
f32 BeforeWall(const CVector3& from, const CVector3& dir, f32 ahead) {
    const f32 wall = NativeRayTracing() != 0 ? WallAhead(from, dir, ahead + kOffWall) : -1.0f;
    return wall < 0.0f ? ahead : wall > kOffWall ? wall - kOffWall : 0.0f;
}

}  // namespace

void NativeMuzzleFlashLight(const CVector3& muzzle, const CVector3& dir, bool player) {
    Make();
    CLight* light = CLight::CreateFlash(&g_muzzle);
    if (light == NULL) {
        return;
    }
    light->m_flash = true;
    light->m_size = kMuzzleSize;
    const f32 ahead = BeforeWall(muzzle, dir, player ? kPlayerAhead : kMuzzleAhead);
    light->SetPosition(CVector3(muzzle.x + dir.x * ahead, muzzle.y + dir.y * ahead, muzzle.z + dir.z * ahead));
}

void NativeExplosionLight(const CVector3& center, float radius) {
    Make();
    CLight* light = CLight::CreateFlash(&g_blast);
    if (light == NULL) {
        return;
    }
    const Strength& how = How();
    const f32 reach = radius * how.blastRadiusTimes;
    light->m_radius = reach < how.blastRadiusMin ? how.blastRadiusMin : reach > how.blastRadiusMax ? how.blastRadiusMax : reach;
    light->m_flash = true;
    const f32 size = radius * kBlastSizeTimes;
    light->m_size = size < kBlastSizeMin ? kBlastSizeMin : size > kBlastSizeMax ? kBlastSizeMax : size;
    light->SetPosition(CVector3(center.x, center.y, center.z + BeforeWall(center, CVector3(0.0f, 0.0f, 1.0f), kBlastRise)));
}

// FRONTLINE_LIGHT_AT=<shot|blast|lamp>,<right>,<ahead>,<up>[,<r>,<g>,<b>][;...]: lights
// that stay, in units from the camera as it looks three seconds into a stage (or
// FRONTLINE_LIGHT_AFTER=<frames>). A shot's and a blast's are as at their brightest, the
// blast's of one that hurts 4.7 units around; a lamp's reaches 10.
// `behind` is a lamp that far behind the wall the camera looks at (<ahead>).
static void PlaceTestLights(const CMatrix& worldToCamera) {
    static const char* const s_at = getenv("FRONTLINE_LIGHT_AT");
    static const char* const s_after = getenv("FRONTLINE_LIGHT_AFTER");
    static int s_frame;
    if (s_at == NULL || s_frame++ != (s_after != NULL ? atoi(s_after) : 180)) {
        return;
    }
    f32 view[3][4];
    worldToCamera.GetGAMECUBEMatrix34(view);
    static AnimLightColor s_colors[8];
    static f32 s_strengths[8];
    static MOH_animatedLight_Struct s_info[8];
    int n = 0;
    for (const char* at = s_at; at != NULL && n < 8; n++) {
        char kind[8] = "";
        f32 e[3] = {0.0f, 0.0f, 0.0f}, c[3] = {255.0f, 200.0f, 130.0f};
        sscanf(at, "%7[a-z],%f,%f,%f,%f,%f,%f", kind, &e[0], &e[1], &e[2], &c[0], &c[1], &c[2]);
        const bool blast = kind[0] == 'b' && kind[1] == 'l', shot = kind[0] == 's';
        CVector3 pos;
        f32* out[3] = {&pos.x, &pos.y, &pos.z};
        if (kind[0] == 'b' && kind[1] == 'e') {
            CVector3 from, dir(-view[2][0], -view[2][1], -view[2][2]);
            f32* start[3] = {&from.x, &from.y, &from.z};
            for (int k = 0; k < 3; k++) {
                *start[k] = -(view[0][k] * view[0][3] + view[1][k] * view[1][3] + view[2][k] * view[2][3]);
            }
            const f32 wall = WallAhead(from, dir, 200.0f);
            fprintf(stderr, "[light] the wall is %.2f ahead\n", wall);
            e[1] += wall > 0.0f ? wall : 0.0f;
        }
        const f32 eye[3] = {e[0], e[2], -e[1]};  // (right, up, back)
        for (int k = 0; k < 3; k++) {
            *out[k] = 0.0f;
            for (int r = 0; r < 3; r++) {
                *out[k] += view[r][k] * (eye[r] - view[r][3]);
            }
            s_colors[n][k] = (u8)c[k];
        }
        s_colors[n][3] = 255;
        const Strength& how = How();
        s_strengths[n] = blast ? how.blast : shot ? how.muzzle[0] : 1.0f;
        Animation(s_info[n], &s_colors[n], &s_strengths[n], 1,
                  blast ? 4.7f * how.blastRadiusTimes : shot ? how.muzzleRadius : 10.0f);
        s_info[n].mode = ANIMLIGHT_LOOP;
        CLight* light = CLight::CreateFlash(&s_info[n]);
        if (light != NULL) {
            light->m_size = blast ? kBlastSizeMin : shot ? kMuzzleSize : light->m_size;
            light->m_flash = blast || shot;
            light->SetPosition(pos);
        }
        at = strchr(at, ';');
        at = at != NULL ? at + 1 : NULL;
    }
}

// FRONTLINE_FLASH_TEST=<units>: every four seconds a shot's light that far
// in front of the camera, reaching 16 units and pure green, for two seconds:
// to see what the lights do without anyone having to fire.
void NativeFlashLightTest(const CMatrix& worldToCamera) {
    PlaceTestLights(worldToCamera);
    static const f32 ahead = getenv("FRONTLINE_FLASH_TEST") != NULL ? (f32)atof(getenv("FRONTLINE_FLASH_TEST")) : 0.0f;
    static int frame;
    if (ahead <= 0.0f || NativeFlashLights() == 0 || frame++ % 240 != 0) {
        return;
    }
    Make();
    f32 view[3][4];
    worldToCamera.GetGAMECUBEMatrix34(view);
    // The eye-space point back in the world: R^T (e - t).
    const f32 e[3] = {0.0f, 0.0f, -ahead};
    CVector3 at;
    f32* out[3] = {&at.x, &at.y, &at.z};
    for (int c = 0; c < 3; c++) {
        *out[c] = 0.0f;
        for (int r = 0; r < 3; r++) {
            *out[c] += view[r][c] * (e[r] - view[r][3]);
        }
    }
    // Pure green, so what it lights can't be mistaken for anything else.
    static AnimLightColor colors[120];
    static f32 strengths[120];
    static MOH_animatedLight_Struct test;
    for (int i = 0; i < 120; i++) {
        colors[i][0] = 0, colors[i][1] = 255, colors[i][2] = 0, colors[i][3] = 255;
        strengths[i] = 1.0f;
    }
    Animation(test, colors, strengths, 120, 16.0f);
    CLight* light = CLight::CreateFlash(&test);
    if (light != NULL) {
        light->SetPosition(at);
    }
}
