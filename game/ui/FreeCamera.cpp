// The player's free camera (ui/FreeCamera.h).
#include "ui/FreeCamera.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio/Sound.h"
#include "core/GameLoop.h"
#include "core/Main.h"
#include "core/SaveGame.h"
#include "frontline/hooks.h"
#include "frontline/photo.h"
#include "math/MathFun.h"
#include "math/Vector.h"
#include "player/InputManager.h"
#include "player/PlayerObject.h"
#include "render/Camera.h"
#include "render/Font.h"
#include "render/FreeView.h"
#include "render/Screen.h"
#include "script/ScriptGameObject.h"
#include "script/ScriptTypes.h"
#include "ui/Pause.h"
#include "ui/ShellMenu.h"
#include "weapons/PlayerWeaponObject.h"
#include "weapons/Weapon.h"
#include "world/LevelFile.h"
#include "world/Scene.h"
#include "world/WorldObject.h"

namespace freecamera {
namespace {

const float kPi = 3.14159265f;
const float kRadians = kPi / 180.0f;

const float kSpeed = 6.0f;       // meters a second: a run
const float kFast = 5.0f;        // times it
const float kTurn = 2.0f;        // radians a second, a stick pushed all the way
const float kTilt = 0.6f;        // radians a second
const float kZoom = 0.9f;        // how much of itself the zoom changes in a second
const float kNotch = 0.08f;      // and with a notch of the wheel
const float kMaxPitch = 89.0f * kRadians;
const float kMaxTilt = 90.0f * kRadians;
// The view's width at 4:3, as a half angle.
const float kNarrow = 5.0f * kRadians, kWide = 55.0f * kRadians;
// Its height, by its width: the same shape as the game's at the original's 70
// degrees across, at any zoom. (The game's own flattens as it widens.)
const float kShape = 0.70426f;  // tan(26.25 degrees) / tan(35)
// How far outside the level it can go, and over it.
const float kMargin = 15.0f, kOver = 40.0f;
// How long moving, and turning and zooming, take to settle: two thirds of the way
// there in so many 60ths of a second.
const float kMoveEase = 9.0f, kTurnEase = 3.0f;

struct View {
    CVector3 at;
    float yaw, pitch, tilt;  // radians: 0 along x, up, clockwise
    float half;              // the lens
};

Mode s_mode;
View s_start;            // where it began
View s_now;
View s_to;               // where it's going, but for the place
CVector3 s_velocity;     // meters a second
CVector3 s_low, s_high;  // how far it can go
bool s_hidden;           // the controls on the screen
float s_showLeft;        // live: seconds until they go by themselves, or 0
bool s_hideHeld;
bool s_backHeld;
bool s_letGo;            // the button that left it is still held
bool s_takeHeld;
int s_taking;            // frames until the picture's read, the controls out of it
char s_message[96];      // what became of it, or another thing to say
float s_messageLeft;     // seconds
CFont* s_font;

// What's held and moved this frame.
struct Controls {
    float forward, right, up;  // -1 to 1
    float turn, look;          // radians, right and up
    float tilt, zoom;          // -1 to 1: clockwise, in
    float notches;             // the wheel's, in
    bool fast, reset, hide, take, back;
};

// A stick's axis, -1 to 1, without its dead zone.
float Axis(u8 raw) {
    const float dead = 0.2f;
    const float v = ((float)raw - 128.0f) / 128.0f;
    const float size = MathFunClamp<float>((fabsf(v) - dead) / (1.0f - dead), 0.0f, 1.0f);
    return v < 0.0f ? -size : size;
}

float Trigger(u8 raw) { return MathFunClamp<float>(((float)raw - 32.0f) / 200.0f, 0.0f, 1.0f); }

float Pair(u32 held, u32 plus, u32 minus) {
    return ((held & plus) != 0 ? 1.0f : 0.0f) - ((held & minus) != 0 ? 1.0f : 0.0f);
}

float Limit(float v) { return MathFunClamp<float>(v, -1.0f, 1.0f); }

Controls Read(int port, float seconds) {
    enum {
        PAD_LEFT = 0x1,
        PAD_RIGHT = 0x2,
        PAD_DOWN = 0x4,
        PAD_UP = 0x8,
        PAD_Z = 0x10,
        PAD_A = 0x100,
        PAD_B = 0x200,
        PAD_X = 0x400,
        PAD_Y = 0x800,
    };
    Controls c;
    memset(&c, 0, sizeof(c));
    const NativeInput& in = NativeCameraInput(port);
    c.forward = Pair(in.held, NATIVE_ACTION_FORWARD, NATIVE_ACTION_BACK);
    c.right = Pair(in.held, NATIVE_ACTION_RIGHT, NATIVE_ACTION_LEFT);
    c.up = Pair(in.held, NATIVE_ACTION_JUMP, NATIVE_ACTION_CROUCH);
    c.tilt = Pair(in.held, NATIVE_ACTION_MENU_RIGHT, NATIVE_ACTION_MENU_LEFT);
    c.zoom = Pair(in.held, NATIVE_ACTION_MENU_UP, NATIVE_ACTION_MENU_DOWN);
    c.notches = (float)in.wheel;
    c.fast = (in.held & NATIVE_ACTION_WALK) != 0;
    c.reset = (in.held & NATIVE_ACTION_RELOAD) != 0;
    c.hide = (in.held & NATIVE_ACTION_HINT) != 0;
    c.take = (in.held & (NATIVE_ACTION_FIRE | NATIVE_ACTION_MENU_A)) != 0;
    // The mouse moves the picture as far at any zoom.
    const float slower = tanf(s_now.half) / tanf(s_start.half);
    c.turn = in.lookRight * slower;
    c.look = in.lookUp * slower;
    if (const CDeviceState* pad = g_inputMgr.GetDeviceState(port)) {
        c.forward = Limit(c.forward - Axis(pad->analog[ANALOG_STICK_Y]));
        c.right = Limit(c.right + Axis(pad->analog[ANALOG_STICK_X]));
        c.up = Limit(c.up + Trigger(pad->analog[ANALOG_TRIGGER_R]) - Trigger(pad->analog[ANALOG_TRIGGER_L]));
        c.tilt = Limit(c.tilt + Pair(pad->buttons, PAD_RIGHT, PAD_LEFT));
        c.zoom = Limit(c.zoom + Pair(pad->buttons, PAD_UP, PAD_DOWN));
        c.fast = c.fast || (pad->buttons & PAD_Z) != 0;
        c.reset = c.reset || (pad->buttons & PAD_X) != 0;
        c.hide = c.hide || (pad->buttons & PAD_Y) != 0;
        c.take = c.take || (pad->buttons & PAD_A) != 0;
        c.back = (pad->buttons & PAD_B) != 0;
        // (Finer near the middle.)
        const float x = Axis(pad->analog[ANALOG_SUBSTICK_X]), y = Axis(pad->analog[ANALOG_SUBSTICK_Y]);
        const float rate = kTurn * seconds * slower;
        c.turn += x * fabsf(x) * rate;
        c.look -= y * fabsf(y) * rate * (g_inputMgr.field_0x244A ? -1.0f : 1.0f);
    }
    return c;
}

// The way it looks: right, front and up.
void Rows(const View& v, float rows[3][3]) {
    const float c = cosf(v.yaw), s = sinf(v.yaw), cu = cosf(v.pitch), su = sinf(v.pitch);
    const float right[3] = {s, -c, 0.0f}, up[3] = {-c * su, -s * su, cu};
    const float ct = cosf(v.tilt), st = sinf(v.tilt);
    rows[1][0] = c * cu, rows[1][1] = s * cu, rows[1][2] = su;
    for (int i = 0; i < 3; i++) {
        rows[0][i] = right[i] * ct - up[i] * st;
        rows[2][i] = up[i] * ct + right[i] * st;
    }
}

// How far it can go: the level's edges and some more, and always where it began.
void FindEdges() {
    g_pWorld->GetWorldBoundingVolume((ISceneNode::EVolumeType)0)->GetExtents(s_low, s_high);
    s_low = CVector3(fminf(s_low.x - kMargin, s_start.at.x), fminf(s_low.y - kMargin, s_start.at.y),
                     fminf(s_low.z - kMargin, s_start.at.z));
    s_high = CVector3(fmaxf(s_high.x + kMargin, s_start.at.x), fmaxf(s_high.y + kMargin, s_start.at.y),
                      fmaxf(s_high.z + kOver, s_start.at.z));
}

// One axis of a step, stopping at the edges.
void Step(float& at, float& velocity, float seconds, float low, float high) {
    at += velocity * seconds;
    if (at < low || at > high) {
        at = MathFunClamp<float>(at, low, high);
        velocity = 0.0f;
    }
}

// The controls on the screen: a key or button, and what it does.
struct Control {
    char key[80];
    const char* does;
};
const int kRows = 2, kMostInRow = 6;
const float kText = 12.0f, kLowest = 437.0f, kPitch = 16.0f;
// Between two, and between a key and what it does (1999 mode's letters are wider).
float Gap() { return NativeMode1999() ? 22.0f : 14.0f; }
float Space() { return NativeMode1999() ? 10.0f : 4.0f; }
const float kRoom = 620.0f;

float WidthOf(const char* text) {
    float x, y, width, height;
    s_font->Measure(text, &x, &y, &width, &height);
    return width;
}

void DrawRow(const Control* row, int count, float baseline) {
    float width = Gap() * (count - 1);
    for (int i = 0; i < count; i++) {
        width += WidthOf(row[i].key) + Space() + WidthOf(row[i].does);
    }
    // (Long key names: all of it smaller.)
    const float scale = width > kRoom ? kRoom / width : 1.0f;
    float x = 320.0f - 0.5f * width * scale;
    s_font->SetScale(scale, scale);
    for (int i = 0; i < count; i++) {
        s_font->SetColor(CColor(0x40, 0x40, 0x40, 0x80));
        s_font->DrawOn(x, baseline, row[i].key);
        x += WidthOf(row[i].key) + Space() * scale;
        s_font->SetColor(CColor(0x2C, 0x2C, 0x2C, 0x80));  // (0x40 is white)
        s_font->DrawOn(x, baseline, row[i].does);
        x += WidthOf(row[i].does) + Gap() * scale;
    }
    s_font->SetScale(1.0f, 1.0f);
}

// 1999 mode's font has one size, and small it can't be read: all of them one after the
// other, over as many rows as they take.
void FlowRows(const Control* all, int count) {
    const float kPitchOld = 18.0f;
    int starts[kRows * kMostInRow + 1], rows = 0;
    float width = 0.0f;
    for (int i = 0; i < count; i++) {
        const float own = WidthOf(all[i].key) + Space() + WidthOf(all[i].does);
        if (i == 0 || width + Gap() + own > kRoom) {
            starts[rows++] = i;
            width = own;
        } else {
            width += Gap() + own;
        }
    }
    starts[rows] = count;
    for (int row = 0; row < rows; row++) {
        DrawRow(all + starts[row], starts[row + 1] - starts[row], kLowest - kPitchOld * (rows - 1 - row));
    }
}

// A frame that's drawn reaches the screen a few later.
const int kTaking = 6;
const float kMessage = 2.5f, kMessageFade = 0.5f;  // seconds
const float kShow = 3.0f;                          // the controls, when it goes live

// Photo mode's picture: true while it's being taken, and the camera has to hold still.
bool TakePicture(bool pressed) {
    char reason[64];
    if (const int result = NativePhotoResult(reason, sizeof(reason))) {
        char text[sizeof(s_message)];
        snprintf(text, sizeof(text), result > 0 ? "Saved to Pictures" : "Not saved: %s", reason);
        Say(text);
        if (result > 0) {
            float sfx, music;
            SoundGetVolumes(sfx, music);
            int sound[10] = {7, 3, 0, 0x1000, 0, 0, 0x9C4, 0, 0, (int)(32767.0f * sfx)};  // (the pause menu's)
            AEMS_SendEvent(sound);
        }
    }
    if (s_taking > 0) {
        if (--s_taking > 0) {
            return true;
        }
        NativePhotoTake(savegame::StageTitle(g_Shell.Get_currentMission(), g_Shell.Get_currentStage()));
        return false;
    }
    if (pressed) {
        s_taking = kTaking;
        s_messageLeft = 0.0f;
    }
    return pressed;
}

bool Tracing() {
    static const bool s_on = getenv("FRONTLINE_FREE_CAMERA_TRACE") != NULL;
    return s_on;
}

int PlayerHealth() {
    BSObject* script = g_scene.GetPlayer(0)->m_pScriptObject;
    const int* data =
        script != NULL && script->m_gameObject != NULL ? (const int*)script->m_gameObject->GetScriptData() : NULL;
    return data != NULL ? data[0] : -1;
}

void Trace(float dt) {
    static float s_since;
    s_since += dt;
    if (s_since >= 60.0f) {
        s_since = 0.0f;
        CPlayerObject* player = g_scene.GetPlayer(0);
        const CPlayerWeaponObject* gun = player->GetCurrentPlayerWeapon();
        if (s_mode != OFF) {
            fprintf(stderr, "frontline: free camera: %.2f,%.2f,%.2f yaw %.1f pitch %.1f tilt %.1f half %.1f\n", s_now.at.x,
                    s_now.at.y, s_now.at.z, s_now.yaw / kRadians, s_now.pitch / kRadians, s_now.tilt / kRadians,
                    s_now.half / kRadians);
        }
        fprintf(stderr, "frontline: free camera: the player at %.2f,%.2f,%.2f, health %d, %d in the gun\n",
                player->m_tm.m[3][0], player->m_tm.m[3][1], player->m_tm.m[3][2], PlayerHealth(),
                gun != NULL && gun->m_pWeapon != NULL ? (int)gun->m_pWeapon->m_clipAmmo : -1);
    }
}

// Whether there's a game going on to film: not paused, past the opening screens, and the
// player neither dying nor done.
bool CanFilm() {
    const int state = g_Pause.field_0x88;
    const CPlayerObject* player = g_scene.GetPlayer(0);
    return !g_Pause.bIsGamePaused() && !(state >= 1 && state < 6) && !(g_uiGameState & GAMESTATE_LEVEL_DONE) &&
           player != NULL && !player->m_dead && player->m_deathTime <= 0.0f;
}

// FRONTLINE_FREE_CAMERA.
void Ask(float dt) {
    static const char* s_next = getenv("FRONTLINE_FREE_CAMERA");
    static float s_seconds;
    s_seconds += dt / 60.0f;
    float at;
    char what[8];
    while (s_next != NULL && sscanf(s_next, "%f:%7[a-z]", &at, what) == 2 && s_seconds >= at) {
        Set(strcmp(what, "photo") == 0 ? PHOTO : strcmp(what, "live") == 0 ? LIVE : OFF);
        s_next = strchr(s_next, ',');
        if (s_next != NULL) {
            s_next++;
        }
    }
}

}  // namespace

Mode Now() { return s_mode; }

bool HoldsPlayer() { return s_mode == LIVE || s_letGo; }

void TakeAsked() {
    if (!NativeTakeFreeCameraAsked() || g_bInMultiplayerMode || !NativeFreeCameraOffered()) {
        return;
    }
    if (s_mode == LIVE) {
        Set(OFF);
    } else if (s_mode == OFF && CanFilm()) {
        Set(LIVE);
    }
}

bool Sees(float x, float y) {
    if (s_mode != LIVE) {
        return false;
    }
    const float dx = x - s_now.at.x, dy = y - s_now.at.y, dz = g_scene.GetPlayer(0)->m_tm.m[3][2] - s_now.at.z;
    const float cp = cosf(s_now.pitch);
    const float ahead = dx * cosf(s_now.yaw) * cp + dy * sinf(s_now.yaw) * cp + dz * sinf(s_now.pitch);
    // (To the picture's corner, and some more.)
    const float edge = atanf(tanf(s_now.half) * g_nativeWideScale * 1.25f) + 0.15f;
    const float distance = sqrtf(dx * dx + dy * dy + dz * dz);
    return distance < 4.0f || ahead > cosf(edge) * distance;
}

void Say(const char* text) {
    if (s_mode != OFF) {
        snprintf(s_message, sizeof(s_message), "%s", text);
        s_messageLeft = kMessage;
    }
}

void Set(Mode mode) {
    const CCamera* camera = g_scene.m_camera;
    if (g_bInMultiplayerMode || g_pWorld == NULL || camera == NULL) {
        mode = OFF;
    }
    if (mode == s_mode) {
        return;
    }
    if (s_mode == OFF) {
        const CMatrix& from = camera->m_localToWorld;
        s_start.at = *(const CVector3*)from.m[3];
        s_start.yaw = atan2f(from.m[1][1], from.m[1][0]);
        const float rise = MathFunClamp<float>(from.m[1][2], -1.0f, 1.0f);
        s_start.pitch = MathFunClamp<float>(asinf(rise), -kMaxPitch, kMaxPitch);
        s_start.tilt = 0.0f;
        s_start.half = NativeBaseFov() * kRadians;
        s_now = s_to = s_start;
        s_velocity = CVector3(0.0f, 0.0f, 0.0f);
        FindEdges();
        s_hidden = false;
        s_showLeft = mode == LIVE ? kShow : 0.0f;
        s_hideHeld = s_takeHeld = s_backHeld = true;
        s_letGo = false;
        s_taking = 0;
        s_messageLeft = 0.0f;
        NativePhotoResult(s_message, sizeof(s_message));  // (one from the last visit)
    }
    s_mode = mode;
    if (Tracing()) {
        static const char* const kNames[] = {"off", "photo", "live"};
        fprintf(stderr, "frontline: free camera: %s; from %.1f,%.1f,%.1f to %.1f,%.1f,%.1f; the player's health %d\n",
                kNames[mode], s_low.x, s_low.y, s_low.z, s_high.x, s_high.y, s_high.z, PlayerHealth());
    }
}

void Update(float dt) {
    if (g_bInMultiplayerMode) {
        return;
    }
    Ask(dt);
    if (Tracing()) {
        Trace(dt);
    }
    CPlayerObject* player = g_scene.GetPlayer(0);
    if (s_mode == OFF) {
        const CDeviceState* pad = g_inputMgr.GetDeviceState(player->m_controllerPort);
        s_letGo = s_letGo && pad != NULL && pad->buttons != 0;
        return;
    }
    if (s_mode == LIVE && !CanFilm()) {
        Set(OFF);
        return;
    }
    const float seconds = dt / 60.0f;
    const Controls c = Read(player->m_controllerPort, seconds);
    if (s_mode == LIVE && c.back && !s_backHeld) {
        Set(OFF);
        s_letGo = true;  // (it's the player's button too)
        return;
    }
    s_backHeld = c.back;
    s_messageLeft -= seconds;
    if (c.hide && !s_hideHeld) {
        s_hidden = !s_hidden;
        s_showLeft = 0.0f;
    } else if (s_showLeft > 0.0f && (s_showLeft -= seconds) <= 0.0f) {
        s_hidden = true;
    }
    s_hideHeld = c.hide;
    const bool take = c.take && !s_takeHeld;
    s_takeHeld = c.take;
    if (s_mode == PHOTO && TakePicture(take)) {
        return;
    }
    if (c.reset) {
        s_now = s_to = s_start;
        s_velocity = CVector3(0.0f, 0.0f, 0.0f);
        return;
    }

    // Where it looks.
    s_to.yaw -= c.turn;
    s_to.pitch = MathFunClamp<float>(s_to.pitch + c.look, -kMaxPitch, kMaxPitch);
    s_to.tilt = MathFunClamp<float>(s_to.tilt + c.tilt * kTilt * seconds, -kMaxTilt, kMaxTilt);
    s_to.half = MathFunClamp<float>(s_to.half * expf(-(c.zoom * kZoom * seconds + c.notches * kNotch)), kNarrow, kWide);
    const float turned = 1.0f - expf(-dt / kTurnEase);
    s_now.yaw += (s_to.yaw - s_now.yaw) * turned;
    s_now.pitch += (s_to.pitch - s_now.pitch) * turned;
    s_now.tilt += (s_to.tilt - s_now.tilt) * turned;
    s_now.half += (s_to.half - s_now.half) * turned;

    // Where it goes: ahead is where it looks, up is always up.
    const float cy = cosf(s_now.yaw), sy = sinf(s_now.yaw), cp = cosf(s_now.pitch), sp = sinf(s_now.pitch);
    CVector3 want(c.forward * cy * cp + c.right * sy, c.forward * sy * cp - c.right * cy, c.forward * sp + c.up);
    const float length = want.Length();
    const float speed = kSpeed * (c.fast ? kFast : 1.0f) / fmaxf(length, 1.0f);
    const float moved = 1.0f - expf(-dt / kMoveEase);
    s_velocity.x += (want.x * speed - s_velocity.x) * moved;
    s_velocity.y += (want.y * speed - s_velocity.y) * moved;
    s_velocity.z += (want.z * speed - s_velocity.z) * moved;
    Step(s_now.at.x, s_velocity.x, seconds, s_low.x, s_high.x);
    Step(s_now.at.y, s_velocity.y, seconds, s_low.y, s_high.y);
    Step(s_now.at.z, s_velocity.z, seconds, s_low.z, s_high.z);
}

void Init() {
    if (g_bInMultiplayerMode) {
        return;
    }
    // (The subtitles' font.)
    LevelFileContentsStruct_* level = TLT_FindNextResourceByType((TLTResourceID)0xB, NULL);
    s_font = new CFont((const char*)TLT_LoadFileFromLevelBigFile(ADDR_TO_PTR(char, level->fields[2].value), NULL),
                       (ERenderPriority)0x70);
    s_font->SetScale(1.0f, 1.0f);
    s_font->SetSize(kText);
    s_font->SetDepth(g_screen.GetDepthBufferMax());
}

void Shutdown() {
    s_mode = OFF;
    delete s_font;
    s_font = NULL;
}

void DrawControls() {
    if (s_mode == OFF || s_taking > 0 || s_font == NULL) {
        return;
    }
    const float message = NativeMode1999() ? kLowest - 96.0f : kLowest - kPitch * kRows - 6.0f;
    if (s_messageLeft > 0.0f) {
        const float alpha = s_messageLeft < kMessageFade ? s_messageLeft / kMessageFade : 1.0f;
        s_font->SetColor(CColor(0x40, 0x40, 0x40, (int)(128.0f * alpha)));
        s_font->DrawOn(320.0f - 0.5f * WidthOf(s_message), message, s_message);
    }
    if (s_hidden) {
        return;
    }
    Control rows[kRows][kMostInRow] = {};
    int counts[kRows] = {};
    const auto Add = [&](int row, const char* does, const char* format, const char* a = "", const char* b = "",
                         const char* c = "", const char* d = "") {
        Control& control = rows[row][counts[row]++];
        snprintf(control.key, sizeof(control.key), format, a, b, c, d);
        control.does = does;
    };
    if (NativePromptDevice() == NATIVE_DEVICE_KEYBOARD) {
        Add(0, "Move", "%s %s %s %s", NativeKeyLabel(NATIVE_LABEL_FORWARD), NativeKeyLabel(NATIVE_LABEL_LEFT),
            NativeKeyLabel(NATIVE_LABEL_BACK), NativeKeyLabel(NATIVE_LABEL_RIGHT));
        Add(0, "Look", "Mouse");
        Add(0, "Up, Down", "%s / %s", NativeKeyLabel(NATIVE_LABEL_JUMP), NativeKeyLabel(NATIVE_LABEL_CROUCH));
        Add(0, "Faster", "%s", NativeKeyLabel(NATIVE_LABEL_WALK));
        if (s_mode == PHOTO) {
            Add(1, "Take Picture", "%s", NativeKeyLabel(NATIVE_LABEL_FIRE));
        }
        Add(1, "Zoom", "Mouse Wheel");
        Add(1, "Tilt", "Left / Right Arrow");
        Add(1, "Start Over", "%s", NativeKeyLabel(NATIVE_LABEL_RELOAD));
        Add(1, "Hide This", "%s", NativeKeyLabel(NATIVE_LABEL_HINT));
        Add(1, "Back", "%s", s_mode == LIVE ? "F5" : NativeKeyLabel(NATIVE_LABEL_PAUSE));
    } else {
        Add(0, "Move", "Left Stick");
        Add(0, "Look", "Right Stick");
        Add(0, "Up, Down", "Right / Left Trigger");
        Add(0, "Faster", "Shoulder Button");
        if (s_mode == PHOTO) {
            Add(1, "Take Picture", "A");
        }
        Add(1, "Zoom", "D-pad Up / Down");
        Add(1, "Tilt", "D-pad Left / Right");
        Add(1, "Start Over", "X");
        Add(1, "Hide This", "Y");
        Add(1, "Back", "B");
    }
    if (NativeMode1999()) {
        Control all[kRows * kMostInRow];
        int count = 0;
        for (int row = 0; row < kRows; row++) {
            for (int i = 0; i < counts[row]; i++) {
                all[count++] = rows[row][i];
            }
        }
        FlowRows(all, count);
        return;
    }
    for (int row = 0; row < kRows; row++) {
        DrawRow(rows[row], counts[row], kLowest - kPitch * (kRows - 1 - row));
    }
}

void BeginDraw() {
    if (s_mode == OFF || freeview::Active() || g_scene.m_camera == NULL) {
        return;
    }
    float rows[3][3];
    Rows(s_now, rows);
    const float position[3] = {s_now.at.x, s_now.at.y, s_now.at.z};
    freeview::Begin(g_scene.m_camera, rows, position, s_now.half, atanf(tanf(s_now.half) * kShape));
}

}  // namespace freecamera
