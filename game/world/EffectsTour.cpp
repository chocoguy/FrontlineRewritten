// Effects before the camera, for the editor and the survey (EffectsTour.h).
#include "world/EffectsTour.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "collision/Collision.h"
#include "collision/CollisionContact.h"
#include "collision/VolFiber.h"
#include "math/Line.h"
#include "render/Camera.h"
#include "render/ParticleSystem.h"
#include "world/PropertyData.h"
#include "world/Scene.h"
#include "world/WorldObject.h"
#include "frontline/editor.h"
#include "frontline/scene.h"

extern BPDHeader* g_pBPDHeader;  // (world/PropertyData.cpp)

namespace effectstour {
namespace {

const char* s_folder = getenv("FRONTLINE_EFFECTS_TOUR");
// Frames each picture is drawn before it's read: they reach the screen late.
const int kHold = getenv("FRONTLINE_EFFECTS_TOUR_HOLD") != NULL ? atoi(getenv("FRONTLINE_EFFECTS_TOUR_HOLD")) : 5;
const int kOff = 3;       // of 255: a pixel this different has some of the effect in it
const int kBlock = 8;     // what's behind is compared by squares this wide
const int kMost = 24;     // systems of one entry

CParticleSystem* s_made[kMost];
int s_numMade;
bool s_hide;

void Transform(const CCamera* camera, float right, float ahead, float up, CVector3& at) {
    // (Ahead along the ground, however the camera is tilted.)
    const CMatrix& m = camera->m_localToWorld;
    const float x = m.m[1][0], y = m.m[1][1], flat = sqrtf(x * x + y * y);
    const float fx = flat > 0.01f ? x / flat : 1.0f, fy = flat > 0.01f ? y / flat : 0.0f;
    at = CVector3(m.m[3][0] + fx * ahead + fy * right, m.m[3][1] + fy * ahead - fx * right, m.m[3][2]);
    // Down to the ground, if there's any near.
    CLine3 line;
    line.SetSE(at, CVector3(at.x, at.y, at.z - 40.0f));
    CVolFiber probe(line);
    CCollision hit;
    const IVolume* world = g_scene.m_world != NULL ? g_scene.m_world->GetWorldBoundingVolume((ISceneNode::EVolumeType)0) : NULL;
    if (world != NULL && world->TestCollision(probe, hit, true) != CLSN_NONE && hit.m_pContacts != NULL) {
        at.z = hit.m_pContacts->m_point.z;
    } else {
        at.z -= 1.6f;
    }
    at.z += up;
}

// Sets off `list`: names between +, up to a comma or the end. How many there were.
int SetOff(const char* list, const CVector3& at, int seed) {
    CMatrix tm;
    tm.BuildTrans(at);
    s_numMade = 0;
    for (const char* name = list; *name != 0 && *name != ','; ) {
        const int length = (int)strcspn(name, "+,");
        char one[64];
        snprintf(one, sizeof(one), "%.*s", length, name);
        CParticleSystem* system = NULL;
        if (strncmp(one, "placed:", 7) == 0) {
            void* data = Placed(one + 7, length - 7);
            system = data != NULL ? CParticleSystem::Create(data) : NULL;
            if (system != NULL) {
                ((CPropertyParticleSystem*)system)->m_localToWorld.SetPos(at);
            }
        } else {
            system = CParticleSystem::Create(NativeEffectId(one));
            if (system != NULL) {
                system->SetLocalToWorld(tm);
                if (seed != 0) {
                    system->SetSeed(seed + s_numMade * 7919);
                }
            }
        }
        if (system == NULL) {
            fprintf(stderr, "frontline: effects: %s: there's none, or no room\n", one);
        } else if (s_numMade < kMost) {
            s_made[s_numMade++] = system;
        }
        name += length + (name[length] == '+' ? 1 : 0);
    }
    return s_numMade;
}

// The editor's Play.
struct {
    bool on;
    NativeEditorEffect what;
    int frame;
    int shots;
} s_play;

void Play(const CCamera* camera, bool frozen) {
    NativeEditorEffect wanted;
    if (NativeEditorTakeEffect(&wanted)) {
        s_play = {wanted.stop == 0, wanted, 0, s_play.shots};
    }
    if (!s_play.on) {
        return;
    }
    const NativeEditorEffect& e = s_play.what;
    const int every = e.seconds > 0.0f ? (int)(60.0f * e.seconds) : 0;
    const int frame = every > 0 ? s_play.frame % every : s_play.frame;
    s_play.frame++;
    if (e.gun >= 0) {
        // From the side: its barrel points across the picture.
        CVector3 at;
        const CMatrix& m = camera->m_localToWorld;
        const float ahead = e.ahead > 0.5f ? e.ahead : 0.5f;
        at = CVector3(m.m[3][0] + m.m[1][0] * ahead, m.m[3][1] + m.m[1][1] * ahead, m.m[3][2] + m.m[1][2] * ahead);
        s_play.shots += frame == 0;
        const NativeShot shot = {e.gun, {at.x, at.y, at.z}, {m.m[0][0], m.m[0][1], m.m[0][2]}, (float)frame,
                                 (float)((unsigned)s_play.shots * 7919u % 1000u) / 1000.0f};
        NativeShotAdd(&shot);
    } else if (frame == 0) {
        CVector3 at;
        Transform(camera, 0.0f, e.ahead, e.up, at);
        SetOff(e.effects, at, 0);
    }
    if (frozen) {
        CParticleSystem::Advance(1.0f);
    }
    // One time only: till it has burnt out.
    s_play.on = every > 0 || s_play.frame < 60 * 20;
}

// The survey's pictures of one moment, in the order they're drawn.
enum { OURS, DISC, NEITHER, PICTURES };
struct {
    const char* entry;  // in the list; NULL before the first
    char label[64];
    bool save;
    int age, ageAt;     // frames it has gone on, and which of the ages is next
    int picture, frame;
    int width, height;
    unsigned char* rgba[PICTURES];
    bool done;
} s_tour;

int s_ages[32], s_numAges;

float Luma(const unsigned char* p) { return 0.299f * p[0] + 0.587f * p[1] + 0.114f * p[2]; }

// How much `a`'s picture hides of `none`'s, square by square: what's left of the
// detail there. How much of it differs, and by how much it's brighter there.
void Measure(const unsigned char* a, const unsigned char* none, int width, int height, float out[3]) {
    double together = 0.0, own = 0.0, brighter = 0.0;
    long off = 0;
    for (int y = 0; y + kBlock <= height; y += kBlock) {
        for (int x = 0; x + kBlock <= width; x += kBlock) {
            float sumA = 0.0f, sumB = 0.0f, sumAB = 0.0f, sumBB = 0.0f;
            for (int j = 0; j < kBlock; j++) {
                for (int i = 0; i < kBlock; i++) {
                    const size_t at = ((size_t)(y + j) * width + x + i) * 4;
                    const float p = Luma(a + at), q = Luma(none + at);
                    sumA += p, sumB += q, sumAB += p * q, sumBB += q * q;
                    if (abs(a[at] - none[at]) > kOff || abs(a[at + 1] - none[at + 1]) > kOff || abs(a[at + 2] - none[at + 2]) > kOff) {
                        off++;
                        brighter += p - q;
                    }
                }
            }
            const float n = (float)(kBlock * kBlock);
            together += sumAB - sumA * sumB / n;
            own += sumBB - sumB * sumB / n;
        }
    }
    out[0] = own > 0.0 ? (float)(1.0 - together / own) : 0.0f;
    out[1] = (float)off / (float)((long)width * height);
    out[2] = off > 0 ? (float)(brighter / (double)off) : 0.0f;
}

void Save() {
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s_%d.ppm", s_folder, s_tour.label, s_tour.age);
    FILE* f = fopen(path, "wb");
    if (f == NULL) {
        return;
    }
    const int w = s_tour.width / 2, h = s_tour.height / 2;
    fprintf(f, "P6\n%d %d\n255\n", w * 2, h);
    unsigned char* row = (unsigned char*)malloc((size_t)w * 6);
    for (int y = 0; y < h; y++) {
        for (int half = 0; half < 2; half++) {
            const unsigned char* from = s_tour.rgba[half] + (size_t)y * 2 * s_tour.width * 4;
            for (int x = 0; x < w; x++) {
                for (int c = 0; c < 3; c++) {  // (the mean of four, or fine spray would come and go)
                    const unsigned char* p = from + x * 8 + c;
                    row[(half * w + x) * 3 + c] = (unsigned char)((p[0] + p[4] + p[s_tour.width * 4] + p[s_tour.width * 4 + 4]) / 4);
                }
            }
        }
        fwrite(row, 1, (size_t)w * 6, f);
    }
    free(row);
    fclose(f);
}

void Report() {
    float ours[3], disc[3];
    Measure(s_tour.rgba[OURS], s_tour.rgba[NEITHER], s_tour.width, s_tour.height, ours);
    Measure(s_tour.rgba[DISC], s_tour.rgba[NEITHER], s_tour.width, s_tour.height, disc);
    fprintf(stderr, "frontline: effects: %s %d: ours %.4f %.4f %.1f, the disc's %.4f %.4f %.1f\n", s_tour.label, s_tour.age,
            ours[0], ours[1], ours[2], disc[0], disc[1], disc[2]);
    if (s_tour.save) {
        Save();
    }
}

void Forget() {
    for (int i = 0; i < s_numMade; i++) {
        s_made[i]->Terminate();
    }
    s_numMade = 0;
    CParticleSystem::Advance(1.0f);  // (which frees their places)
}

// The next entry of the list, set off. False if there's none.
bool Next(const CCamera* camera) {
    const char* p = s_tour.entry == NULL ? getenv("FRONTLINE_EFFECTS_TOUR_LIST") : strchr(s_tour.entry, ';');
    p = p != NULL && *p == ';' ? p + 1 : p;
    if (p == NULL || *p == 0) {
        return false;
    }
    s_tour.entry = p;
    s_tour.save = *p == '*';
    p += s_tour.save;
    const int length = (int)strcspn(p, "=;");
    snprintf(s_tour.label, sizeof(s_tour.label), "%.*s", length, p);
    p += length + (p[length] == '=');
    float ahead = 10.0f, up = 0.0f;
    sscanf(p + strcspn(p, ",;"), ",%f,%f", &ahead, &up);
    char list[1024];
    snprintf(list, sizeof(list), "%.*s", (int)strcspn(p, ",;"), p);
    CVector3 at;
    Transform(camera, 0.0f, ahead, up, at);
    SetOff(list, at, 1000003);
    s_tour.age = s_tour.ageAt = s_tour.picture = s_tour.frame = 0;
    return true;
}

void Tour(const CCamera* camera) {
    if (s_tour.done) {
        return;
    }
    if (s_numAges == 0) {
        const char* p = getenv("FRONTLINE_EFFECTS_TOUR_AGES");
        for (p = p != NULL ? p : "3,8,16,30,60,100,150"; *p != 0 && s_numAges < 32; p += strcspn(p, ","), p += *p == ',') {
            s_ages[s_numAges++] = atoi(p);
        }
    }
    if (s_tour.frame == kHold) {  // the picture is on the screen
        int width = 0, height = 0;
        if (NativeReadFrame(NULL, &width, &height)) {
            if (width != s_tour.width || height != s_tour.height) {
                for (unsigned char*& rgba : s_tour.rgba) {
                    rgba = (unsigned char*)realloc(rgba, (size_t)width * height * 4);
                }
                s_tour.width = width, s_tour.height = height;
            }
            NativeReadFrame(s_tour.rgba[s_tour.picture], &width, &height);
        }
        s_tour.frame = 0;
        if (++s_tour.picture == PICTURES) {
            s_tour.picture = 0;
            if (s_tour.width > 0) {
                Report();
            }
            s_tour.ageAt++;
        }
    }
    if (s_tour.frame == 0 && s_tour.picture == 0) {
        if (s_tour.entry == NULL || s_tour.ageAt == s_numAges) {
            Forget();
            if (!Next(camera)) {
                fprintf(stderr, "frontline: effects: done\n");
                s_tour.done = true;
                s_hide = false;
                NativeEffectsHide(0);
                return;
            }
        }
        for (; s_tour.age < s_ages[s_tour.ageAt]; s_tour.age++) {
            CParticleSystem::Advance(1.0f);
        }
    }
    if (s_tour.frame == 0) {
        fprintf(stderr, "frontline: effects: %s %d, %s\n", s_tour.label, s_tour.age,
                s_tour.picture == OURS ? "ours" : s_tour.picture == DISC ? "the disc's" : "neither");
    }
    NativeEffectsHide(s_tour.picture == DISC);
    s_hide = s_tour.picture == NEITHER;
    s_tour.frame++;
}

}  // namespace

void Step(const CCamera* camera, bool frozen) {
    if (s_folder != NULL && frozen) {
        Tour(camera);
    } else {
        Play(camera, frozen);
    }
}

bool Hides(const CParticleSystem* system) {
    for (int i = 0; s_hide && i < s_numMade; i++) {
        if (s_made[i] == system) {
            return true;
        }
    }
    return false;
}

void* Placed(const char* name, int length) {
    for (int i = 0; g_pBPDHeader != NULL && i < g_pBPDHeader->m_numTweakers0; i++) {
        const char* one = (const char*)(void*)g_pBPDHeader->m_tweakers0[i * 2];
        if (one != NULL && (int)strlen(one) == length && strncmp(one, name, length) == 0) {
            return (void*)g_pBPDHeader->m_tweakers0[i * 2 + 1];
        }
    }
    return NULL;
}

}  // namespace effectstour
