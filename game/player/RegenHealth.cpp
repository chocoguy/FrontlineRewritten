// Rewritten's regenerating health (player/RegenHealth.h; the design is in
// docs/port/regen-health-plan.md).
//
// The player's health is its script data word 0, and its maximum the player
// trigger's word 0x70 (100 in every single-player stage). The level's Player
// script subtracts each hit (events 0x2B and 0xE8 call its damage function),
// so a hit is seen here as the health having dropped since the last frame.
// Once the difficulty's delay has passed without one, the health climbs back
// to the maximum at the difficulty's rate. Health raised by anything else (a
// stage start, a script) is simply taken as the new value.
//
// The pickups (from the stage's latch, g_nativeNoHealthPickups): a placed pack
// is a powerup whose parent script (StartPowerup and its variants) makes it
// with CreateChild; NativeSkipHealthChild makes nothing and tells the parent
// the pack was taken. Health drops (enemies, crates) go through
// CreateDumpObject, where NativeSkipDumpObject turns away the four health
// pack IDs. tools/health_survey.py lists each stage's packs and drops.
//
// The damage vignette (NativeDamageVignette, from UserInterface::Draw while
// the HUD shows): a red falloff toward the screen's edges, one texture made
// here, drawn as one quad over the world and under the HUD. Its strength
// follows the health missing, plus a short flash on each hit, and below 25 a
// slow pulse with the meter's.
//
// Switches: FRONTLINE_REGEN_DELAY=<s> and FRONTLINE_REGEN_RATE=<health/s> (every
// difficulty's), FRONTLINE_REGEN_TRACE=1 (logs `[regen]` lines: the stage's
// latch, the player, each hit, each refill), and for testing
// FRONTLINE_REGEN_HURT=<s>:<amount>,... (takes `amount` off the health `s`
// seconds after the player appears, as a hit would; never below 1) and
// FRONTLINE_REGEN_DROP=<s> (drops a 10-health pack at the player `s` seconds
// after it appears, as an enemy would) and FRONTLINE_HEALTH_PACKS=<s> (at that time makes
// every placed pack appear, which otherwise come group by group as the player gets on).

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "script/ScriptGameObject.h"
#include "script/ScriptMessages.h"
#include "script/ScriptObject.h"
#include "script/ObjectCreation.h"
#include "math/Quaternion.h"
#include "math/Vector.h"
#include "ui/Pause.h"
#include "render/Screen.h"
#include "core/Memory.h"
#include "render/Sprite.h"
#include "ui/ShellMenu.h"
#include "script/ScriptTypes.h"
#include "player/PlayerObject.h"
#include "player/RegenHealth.h"
#include "frontline/hooks.h"
#include "render/MakeShapeFile.h"

bool g_nativeNoHealthPickups;

namespace {

// Seconds without damage before health returns, and health per second while
// it does, for Easy, Medium and Hard (kept as first set after the user's
// playtest, 2026-12-13), and for Hard with Unfair AI (2026-12-24).
struct Regen {
    float delay;
    float rate;
};
const Regen kRegen[4] = {
    {3.5f, 50.0f},  // easy
    {5.0f, 35.0f},  // medium
    {6.5f, 25.0f},  // hard
    {10.0f, 12.5f},  // unfair
};

// One frame (the game's dt counts these).
const float kFrameSeconds = 0.016683351f;

int s_difficulty = 1;
int s_row;  // kRegen's, for this stage

// The player being followed, the health it had after the last update, the
// seconds since it was last hit, the fraction of a point of health owed, and
// whether it is refilling.
CPlayerObject* s_player;
int s_last;
float s_sinceHit;
float s_owed;
bool s_refilling;
float s_refillStart;
float s_alive;  // seconds since the player appeared, unpaused

// The vignette: its sprite (made at first use; a level's reboot drops it),
// the hit flash (1 at a hit, falling to 0) and the pulse's phase.
const int kVignetteSize = 128;
const ERenderPriority kVignettePriority = (ERenderPriority)0x6D;  // over the scope overlays (0xA), under the HUD (0x6F)
const float kFlashSeconds = 0.4f;
CSprite* s_vignette;
float s_flash;
float s_pulse;

// The stage's skipped packs and drops, for the trace.
int s_packsSkipped;
int s_dropsSkipped;

// FRONTLINE_REGEN_DROP: when (0 for never), and whether it's done.
float s_dropAt;
bool s_dropped;

// A placed pack's child scripts (Health25 and Health10Bread derive from
// Health10; every one adds its health with SetObjInfo(2) when touched).
const char* const kPackScripts[] = {"Health10", "Health25", "Health50", "Health10Bread"};

// The health packs' IDs (CPlayerObject::OnCollision): 10, 10, 25 and 50.
const unsigned int kHealthDrops[] = {0x598E4105, 0x72441AA1, 0x10EFEBA2, 0xF7BADDB9};

// A placed object's child script (record word 0x4C, as objcreate.cpp's
// ChildScript reads it).
const char* ChildScript(TriggerObjectData_struct* data) {
    return *(PTR32(const char)*)((u8*)data + 0x4C);
}

// FRONTLINE_REGEN_HURT: when and how much, the next one to apply.
const int kMaxHurts = 16;
float s_hurtAt[kMaxHurts];
int s_hurtAmount[kMaxHurts];
int s_numHurts;
int s_nextHurt;

bool TraceOn() {
    static const bool on = [] {
        const char* env = getenv("FRONTLINE_REGEN_TRACE");
        return env != NULL && strcmp(env, "0") != 0;
    }();
    return on;
}

void Trace(const char* format, ...) {
    if (!TraceOn()) {
        return;
    }
    va_list args;
    va_start(args, format);
    fprintf(stderr, "[regen] ");
    vfprintf(stderr, format, args);
    fprintf(stderr, "\n");
    va_end(args);
}

// A positive number from the environment, or `fallback`.
float EnvSeconds(const char* name, float fallback) {
    const char* text = getenv(name);
    if (text == NULL) {
        return fallback;
    }
    float value = (float)atof(text);
    return value > 0.0f ? value : fallback;
}

Regen Current() {
    Regen r = kRegen[s_row];
    static const float delay = EnvSeconds("FRONTLINE_REGEN_DELAY", 0.0f);
    static const float rate = EnvSeconds("FRONTLINE_REGEN_RATE", 0.0f);
    if (delay > 0.0f) {
        r.delay = delay;
    }
    if (rate > 0.0f) {
        r.rate = rate;
    }
    return r;
}

bool RegenOn() { return !g_bInMultiplayerMode && !NativeMode1999(); }

void ParseHurts() {
    static bool parsed;
    if (parsed) {
        return;
    }
    parsed = true;
    s_dropAt = EnvSeconds("FRONTLINE_REGEN_DROP", 0.0f);
    const char* text = getenv("FRONTLINE_REGEN_HURT");
    while (text != NULL && *text != 0 && s_numHurts < kMaxHurts) {
        float at;
        int amount;
        if (sscanf(text, "%f:%d", &at, &amount) != 2) {
            break;
        }
        s_hurtAt[s_numHurts] = at;
        s_hurtAmount[s_numHurts] = amount;
        s_numHurts++;
        text = strchr(text, ',');
        if (text != NULL) {
            text++;
        }
    }
}

// FRONTLINE_REGEN_HURT's hits that are due.
void ApplyHurts(int* health) {
    while (s_nextHurt < s_numHurts && s_alive >= s_hurtAt[s_nextHurt]) {
        int value = *health - s_hurtAmount[s_nextHurt];
        *health = value < 1 ? 1 : value;
        Trace("test hurt at %.1f s: %d off", s_alive, s_hurtAmount[s_nextHurt]);
        s_nextHurt++;
    }
}

// FRONTLINE_REGEN_DROP's pack, once due: 1 m in front of the player.
void ApplyDrop(CPlayerObject* player) {
    if (s_dropAt <= 0.0f || s_dropped || s_alive < s_dropAt) {
        return;
    }
    s_dropped = true;
    CVector3 pos(player->m_tm.m[3][0] + player->m_tm.m[1][0], player->m_tm.m[3][1] + player->m_tm.m[1][1],
                 player->m_tm.m[3][2]);
    CQuaternion q;
    q.w = 1.0f;
    q.x = 0.0f;
    q.y = 0.0f;
    q.z = 0.0f;
    void* made = CreateDumpObject(pos, q, (int)kHealthDrops[0], 10);
    Trace("test drop at %.1f s: a 10-health pack %s", s_alive, made != NULL ? "made" : "not made");
}

// FRONTLINE_HEALTH_PACKS, once due. A pack's parent waits for message 4 from its group.
void ShowPacks() {
    static const float at = EnvSeconds("FRONTLINE_HEALTH_PACKS", 0.0f);
    static bool done;
    if (at <= 0.0f || done || s_alive < at) {
        return;
    }
    done = true;
    static BSObject* waiting[512];
    const int count = BSMessageListeners(4, waiting, 512);
    for (int i = 0; i < count; i++) {
        if (NativeIsHealthPack(waiting[i])) {
            BSSendMessage(4, waiting[i], waiting[i]->m_trigger, waiting[i], NULL);
        }
    }
}

void Forget() {
    s_flash = 0.0f;
    s_alive = 0.0f;
    s_dropped = false;
    s_nextHurt = 0;
    s_player = NULL;
    s_last = 0;
    s_sinceHit = 0.0f;
    s_owed = 0.0f;
    s_refilling = false;
}

}  // namespace

void NativeHealthLevelStart(int difficulty, bool multiplayer) {
    s_difficulty = difficulty >= 1 && difficulty <= 3 ? difficulty : 1;
    // Unfair AI replaces Hard, as the AI's profile does.
    s_row = s_difficulty == 3 && NativeUnfairAI() ? 3 : s_difficulty - 1;
    const bool regen = !multiplayer && !NativeMode1999();
    g_nativeNoHealthPickups = regen;
    s_packsSkipped = 0;
    s_dropsSkipped = 0;
    Forget();
    Regen r = Current();
    Trace("stage start: difficulty %d, %s, regen %s (%.1f s, %.1f/s), health pickups %s", s_difficulty,
          multiplayer ? "multiplayer" : "single player", regen ? "on" : "off", r.delay, r.rate,
          g_nativeNoHealthPickups ? "removed" : "kept");
}

void NativeHealthUpdate(CPlayerObject* player, float dt) {
    BSObject* script = player != NULL ? player->m_pScriptObject : NULL;
    if (script == NULL || script->m_gameObject == NULL || script->m_trigger == NULL ||
        script->m_trigger->m_data == NULL) {
        return;
    }
    int* health = (int*)script->m_gameObject->GetScriptData();
    if (health == NULL) {
        return;
    }
    int max = script->m_trigger->m_data->field_0x70;
    if (player != s_player) {
        // A new player object: the stage (re)started.
        Forget();
        ParseHurts();
        s_player = player;
        s_last = *health;
        Trace("player in play: health %d of %d", *health, max);
    }
    bool paused = g_Pause.bIsGamePaused();
    float seconds = kFrameSeconds * dt;
    if (!paused) {
        s_alive += seconds;
    }
    ApplyHurts(health);
    ApplyDrop(player);
    ShowPacks();
    int now = *health;
    if (!paused) {
        s_flash = s_flash > seconds / kFlashSeconds ? s_flash - seconds / kFlashSeconds : 0.0f;
        s_pulse = fmodf(s_pulse + seconds * 6.2831855f, 6.2831855f);
    }
    if (now < s_last) {
        s_flash = 1.0f;
        Trace("%.1f s: hit %d -> %d (%d), %.1f s after the last%s", s_alive, s_last, now, s_last - now, s_sinceHit,
              s_refilling ? ", refill cut short" : "");
        s_sinceHit = 0.0f;
        s_owed = 0.0f;
        s_refilling = false;
    } else {
        if (now > s_last) {
            Trace("%.1f s: health up %d -> %d (not the regen: a pickup or a script)", s_alive, s_last, now);
        }
        if (!paused) {
            s_sinceHit += seconds;
        }
    }
    s_last = now;
    if (!RegenOn() || player->m_dead || now < 1 || now >= max || paused) {
        s_refilling = false;
        return;
    }
    Regen r = Current();
    if (s_sinceHit < r.delay) {
        return;
    }
    if (!s_refilling) {
        s_refilling = true;
        s_refillStart = s_sinceHit;
        Trace("%.1f s: refill starts at %d, %.1f s after the last hit", s_alive, now, s_sinceHit);
    }
    s_owed += r.rate * seconds;
    int add = (int)s_owed;
    if (add <= 0) {
        return;
    }
    s_owed -= (float)add;
    int value = now + add > max ? max : now + add;
    *health = value;
    s_last = value;
    if (value >= max) {
        s_refilling = false;
        s_owed = 0.0f;
        Trace("%.1f s: refilled to %d in %.2f s", s_alive, value, s_sinceHit - s_refillStart);
    }
}

int NativeStartHealth(int health, int maxHealth) {
    if (!RegenOn() || health >= maxHealth) {
        return health;
    }
    Trace("stage starts at full health (%d), not the %d carried over", maxHealth, health);
    return maxHealth;
}

int NativeFinishHealth(int health, int maxHealth) { return RegenOn() && health < maxHealth ? maxHealth : health; }

void NativeHealthAtCheckpoint(CPlayerObject* player) {
    BSObject* script = player != NULL ? player->m_pScriptObject : NULL;
    if (g_bInMultiplayerMode || RegenOn() || script == NULL || script->m_gameObject == NULL || script->m_trigger == NULL ||
        script->m_trigger->m_data == NULL) {
        return;
    }
    int* health = (int*)script->m_gameObject->GetScriptData();
    const int max = script->m_trigger->m_data->field_0x70;
    const int least = s_difficulty == 1 ? max : s_difficulty == 2 ? max / 2 : 0;
    if (health == NULL || *health >= least) {
        return;
    }
    Trace("back at a checkpoint: %d, not the %d it was reached with", least, *health);
    *health = s_last = least;
}

bool NativeIsHealthPack(const BSObject* parent) {
    if (parent == NULL || parent->m_trigger == NULL || parent->m_trigger->m_data == NULL ||
        parent->m_trigger->m_data->m_type != 4) {  // powerups only
        return false;
    }
    const char* child = ChildScript(parent->m_trigger->m_data);
    for (size_t i = 0; child != NULL && i < sizeof(kPackScripts) / sizeof(kPackScripts[0]); i++) {
        if (strcasecmp(child, kPackScripts[i]) == 0) {
            return true;
        }
    }
    return false;
}

bool NativeSkipHealthChild(BSObject* parent) {
    const bool pack = NativeIsHealthPack(parent);
    if (!pack || !g_nativeNoHealthPickups) {
        if (TraceOn() && parent != NULL && parent->m_trigger != NULL && parent->m_trigger->m_data != NULL &&
            parent->m_trigger->m_data->m_type == 4 && ChildScript(parent->m_trigger->m_data) != NULL) {
            Trace("powerup made: %s (by %s)", ChildScript(parent->m_trigger->m_data),
                  parent->m_class != NULL ? parent->m_class->m_name : "?");
        }
        return false;
    }
    // As the pack does when taken (SendEventParent 0x73): the parent goes idle.
    BSObjectTriggerEvent(parent, 0x73, NULL, NULL, false);
    s_packsSkipped++;
    Trace("placed pack %d skipped: %s (by %s)", s_packsSkipped, ChildScript(parent->m_trigger->m_data),
          parent->m_class != NULL ? parent->m_class->m_name : "?");
    return true;
}

bool NativeSkipDumpObject(int crc) {
    bool health = false;
    for (size_t i = 0; i < sizeof(kHealthDrops) / sizeof(kHealthDrops[0]); i++) {
        if ((unsigned int)crc == kHealthDrops[i]) {
            health = true;
            break;
        }
    }
    if (!health) {
        Trace("drop made: %08X", (unsigned int)crc);
        return false;
    }
    if (!g_nativeNoHealthPickups) {
        Trace("health drop made: %08X", (unsigned int)crc);
        return false;
    }
    s_dropsSkipped++;
    Trace("health drop %d skipped: %08X", s_dropsSkipped, (unsigned int)crc);
    return true;
}

namespace {

float Smoothstep(float edge0, float edge1, float x) {
    float t = (x - edge0) / (edge1 - edge0);
    t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
    return t * t * (3.0f - 2.0f * t);
}

// The vignette's texture: dark red, clear in the middle and rising to opaque
// toward the edges, on an ellipse the screen's shape once stretched over it.
CSprite* MakeVignette() {
    const int n = kVignetteSize;
    u8* rgba = (u8*)DWI_alloc("Native damage vignette pixels", n * n * 4, 0x400);
    if (rgba == NULL) {
        return NULL;
    }
    for (int y = 0; y < n; y++) {
        for (int x = 0; x < n; x++) {
            float dx = (x + 0.5f) / n * 2.0f - 1.0f;
            float dy = (y + 0.5f) / n * 2.0f - 1.0f;
            float d = sqrtf(dx * dx + dy * dy);  // 1 at the edges' middles, 1.41 in the corners
            float a = Smoothstep(0.62f, 1.38f, d);
            u8* p = rgba + (y * n + x) * 4;
            p[0] = 110;
            p[1] = 4;
            p[2] = 4;
            p[3] = (u8)(a * 255.0f + 0.5f);
        }
    }
    ShapeFile* file = NativeMakeShapeFile(rgba, n, n, "Native damage vignette");
    MEM_free(rgba);
    return new CSprite(file, kVignettePriority);
}

}  // namespace

void NativeDamageVignette(CPlayerObject* player) {
    if (!RegenOn() || player == NULL || player != s_player) {
        return;
    }
    BSObject* script = player->m_pScriptObject;
    int* health = script != NULL && script->m_gameObject != NULL ? (int*)script->m_gameObject->GetScriptData() : NULL;
    if (health == NULL || script->m_trigger == NULL || script->m_trigger->m_data == NULL) {
        return;
    }
    int max = script->m_trigger->m_data->field_0x70;
    float missing = max > 0 ? 1.0f - (float)*health / (float)max : 0.0f;
    // Faint for scratches; strong by a quarter left, strongest near death.
    float strength = 0.8f * Smoothstep(0.2f, 1.0f, missing);
    if (*health < 25 && *health > 0) {
        strength *= 0.88f + 0.12f * sinf(s_pulse);
    }
    strength += 0.35f * s_flash * s_flash;
    if (strength > 1.0f) {
        strength = 1.0f;
    }
    if (strength <= 0.01f) {
        return;
    }
    if (s_vignette == NULL) {
        s_vignette = MakeVignette();
        if (s_vignette == NULL) {
            return;
        }
    }
    // The whole screen: 640 x 448, widened by the margins (CSprite::Link's
    // projection), as the letterbox bars are drawn.
    float x0 = -g_nativeWideMargin * g_screen.m_widthScale;
    float x1 = (640.0f + g_nativeWideMargin) * g_screen.m_widthScale;
    float y0 = 0.0f;
    float y1 = 448.0f * g_screen.m_heightScale;
    u8 alpha = (u8)(strength * 0x80 + 0.5f);
    static _spritepolyvert verts[4];
    const float corners[4][4] = {{x0, y0, 0, 0}, {x1, y0, 1, 0}, {x1, y1, 1, 1}, {x0, y1, 0, 1}};
    for (int i = 0; i < 4; i++) {
        verts[i].x = corners[i][0];
        verts[i].y = corners[i][1];
        verts[i].u = corners[i][2];
        verts[i].v = corners[i][3];
        verts[i].z = 0.0f;
        verts[i].color[0] = 0x80;
        verts[i].color[1] = 0x80;
        verts[i].color[2] = 0x80;
        verts[i].color[3] = alpha;
    }
    s_vignette->DrawPoly(verts, 4, CSprite::POLY_TRIANGLE_FAN);
}
