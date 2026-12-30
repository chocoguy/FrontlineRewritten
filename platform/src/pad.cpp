// PAD/SI: controllers. The app hands over input snapshots (frontline::SetPadState)
// from its own thread; PADRead copies the latest. As on the console, the SI
// samples once per retrace and runs the sampling callback then (vi.cpp calls
// PadSample), where EA's pad layer reads. PADClamp is the SDK's dead zone and
// octagon clamp, so sticks behave as on the console.
//
// The keyboard and mouse reach the game as game actions (frontline/hooks.h), not
// as controller buttons: the app sets what's held and how far the mouse moved
// (SetKeyboardMouse), and CInputManager takes it once a frame (NativeTakeInput).
// Controller buttons bound to game actions (SetPadActions) arrive the same way.
// Whichever of them or a controller was used last picks what the on-screen
// controls show (NativePromptDevice), with the keys' names from the app
// (SetKeyLabel).
//
// FRONTLINE_INPUT scripts controller 1 for testing: presses at given seconds
// after start, for a moment each or held for "+seconds", on top of the app's
// input: "5:A,8:START+1,12.5:A". Buttons: A B X Y Z L R START UP DOWN LEFT
// RIGHT, and SUP SDOWN SLEFT SRIGHT push the main stick. Names starting with @
// are keyboard and mouse actions: @FIRE, @JUMP, @MENU_A, ... (NATIVE_ACTION_*),
// @LOOKLEFT @LOOKRIGHT @LOOKUP @LOOKDOWN turn the mouse at a radian a second,
// and @WHEELUP @WHEELDOWN scroll a notch. @LIVE_CAMERA is the Mac app's F5. @TYPE=<text> types it, and
// @TYPE=ENTER, BACKSPACE and ESC those keys. With FRONTLINE_INPUT_TWO=1 there's a
// controller 2 that does the same buttons and sticks, for a multiplayer match. With
// FRONTLINE_INPUT_CLOCK=level the seconds are the level's, as FRONTLINE_PLACE's are,
// so that they don't drift apart on a busy machine or at another speed.

#include <TargetConditionals.h>
#include <pthread.h>

#include <algorithm>
#include <atomic>
#include <cmath>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "dolphin/pad.h"
#include "frontline/platform.h"
#include "frontline/hooks.h"
#include "os/os_internal.h"

namespace {

pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
PADStatus g_state[4] = {
    {0, 0, 0, 0, 0, 0, 0, 0, 0, PAD_ERR_NO_CONTROLLER},
    {0, 0, 0, 0, 0, 0, 0, 0, 0, PAD_ERR_NO_CONTROLLER},
    {0, 0, 0, 0, 0, 0, 0, 0, 0, PAD_ERR_NO_CONTROLLER},
    {0, 0, 0, 0, 0, 0, 0, 0, 0, PAD_ERR_NO_CONTROLLER},
};
u32 g_motor[4];
PADSamplingCallback g_samplingCallback;

// The keyboard and mouse, as the app left them since the game's last take.
NativeInput g_keyboardMouse[4];
// The game actions held on controller buttons (SetPadActions), added to them.
uint32_t g_padActions[4];
std::atomic<bool> g_liveCameraAsked;
int g_inputFor;  // NATIVE_INPUT_*, as the game last said
std::atomic<bool> g_scopeUp;  // controller 1's player's

// Exit Game (SetExitGameOffered): a press of B, on any controller, while
// the main menu offers it asks the app (TakeExitGameRequest). The app
// confirms with StopGame, and the game thread halts at its next input
// update (NativeTakeInput).
constexpr u16 kButtonB = 0x0200;  // PAD_BUTTON_B
std::atomic<bool> g_exitOffered, g_atExitMenu, g_exitRequested, g_exitConfirmed;
bool g_bHeld[4];

// The device the on-screen controls show, and how often it changed.
int g_promptDevice = NATIVE_DEVICE_KEYBOARD;
unsigned g_promptDeviceChanges;

// What the keys are called, as the app binds them (Input.swift) until it says.
char g_keyLabels[NATIVE_NUM_LABELS][32] = {
    "F", "C", "Right Mouse Button", "Esc", "H", "Mouse Wheel", "Return", "Esc", "X", "Y",
    "W", "A", "S", "D", "Space", "Left Shift", "R", "Left Mouse Button",
};

void UsedDevice(int device) {
    if (__atomic_load_n(&g_promptDevice, __ATOMIC_RELAXED) != device) {
        __atomic_store_n(&g_promptDevice, device, __ATOMIC_RELAXED);
        __atomic_fetch_add(&g_promptDeviceChanges, 1, __ATOMIC_RELEASE);
    }
}

// Typing (NativeTextEntry): what the game hasn't taken yet.
std::atomic<bool> g_textEntry;
char g_typed[64];
int g_numTyped;

// Pressed or pushed well past the dead zone (a resting stick doesn't count).
bool PadInUse(const PADStatus& s) {
    auto far = [](int v, int limit) { return v > limit || v < -limit; };
    return s.err == PAD_ERR_NONE &&
           (s.button != 0 || far(s.stickX, 30) || far(s.stickY, 30) || far(s.substickX, 30) ||
            far(s.substickY, 30) || s.triggerLeft > 76 || s.triggerRight > 76);
}

void ClampStick(s8* px, s8* py, s8 max, s8 xy, s8 min) {
    int x = *px;
    int y = *py;
    int signX = x < 0 ? -1 : 1;
    int signY = y < 0 ? -1 : 1;
    x *= signX;
    y *= signY;
    x = x <= min ? 0 : x - min;
    y = y <= min ? 0 : y - min;
    if (x == 0 && y == 0) {
        *px = *py = 0;
        return;
    }
    int d = xy * y <= xy * x ? xy * x + (max - xy) * y : xy * y + (max - xy) * x;
    if (xy * max < d) {
        x = (s8)(xy * max * x / d);
        y = (s8)(xy * max * y / d);
    }
    *px = (s8)(signX * x);
    *py = (s8)(signY * y);
}

// FRONTLINE_INPUT. Buttons in the low 16 bits; stick directions above them.
// Keyboard and mouse items have `native` set, with action bits or a kScript*.
struct Press {
    float time;
    float duration;
    u32 bits;
    bool native;
};
Press g_script[256];
int g_scriptLength = -1;
struct Typing {
    float time;
    const char* text;
};
Typing g_scriptTyping[32];
int g_numScriptTyping;
std::atomic<float> g_scriptLastTake{-1};  // when the game last took the script's mouse

// Above every NATIVE_ACTION_* bit, so none is taken for a movement key.
enum : u32 {
    kScriptLookLeft = 0x80000001,
    kScriptLookRight,
    kScriptLookUp,
    kScriptLookDown,
    kScriptWheelUp,
    kScriptWheelDown,
    kScriptLiveCamera,
};

u32 ScriptNativeBit(const char* name) {
    static const struct {
        const char* name;
        u32 bit;
    } kNames[] = {
        {"FORWARD", NATIVE_ACTION_FORWARD},
        {"BACK", NATIVE_ACTION_BACK},
        {"LEFT", NATIVE_ACTION_LEFT},
        {"RIGHT", NATIVE_ACTION_RIGHT},
        {"WALK", NATIVE_ACTION_WALK},
        {"JUMP", NATIVE_ACTION_JUMP},
        {"CROUCH", NATIVE_ACTION_CROUCH},
        {"AIM", NATIVE_ACTION_AIM},
        {"FIRE", NATIVE_ACTION_FIRE},
        {"RELOAD", NATIVE_ACTION_RELOAD},
        {"NEXT_WEAPON", NATIVE_ACTION_NEXT_WEAPON},
        {"PREV_WEAPON", NATIVE_ACTION_PREV_WEAPON},
        {"MELEE", NATIVE_ACTION_MELEE},
        {"GRENADE", NATIVE_ACTION_GRENADE},
        {"USE", NATIVE_ACTION_USE},
        {"CENTER_VIEW", NATIVE_ACTION_CENTER_VIEW},
        {"HINT", NATIVE_ACTION_HINT},
        {"SCORES", NATIVE_ACTION_SCORES},
        {"PAUSE", NATIVE_ACTION_PAUSE},
        {"MENU_UP", NATIVE_ACTION_MENU_UP},
        {"MENU_DOWN", NATIVE_ACTION_MENU_DOWN},
        {"MENU_LEFT", NATIVE_ACTION_MENU_LEFT},
        {"MENU_RIGHT", NATIVE_ACTION_MENU_RIGHT},
        {"MENU_A", NATIVE_ACTION_MENU_A},
        {"MENU_B", NATIVE_ACTION_MENU_B},
        {"MENU_X", NATIVE_ACTION_MENU_X},
        {"MENU_Y", NATIVE_ACTION_MENU_Y},
        {"MENU_Z", NATIVE_ACTION_MENU_Z},
        {"MENU_L", NATIVE_ACTION_MENU_L},
        {"MENU_R", NATIVE_ACTION_MENU_R},
        {"MENU_START", NATIVE_ACTION_MENU_START},
        {"LOOKLEFT", kScriptLookLeft},
        {"LOOKRIGHT", kScriptLookRight},
        {"LOOKUP", kScriptLookUp},
        {"LOOKDOWN", kScriptLookDown},
        {"WHEELUP", kScriptWheelUp},
        {"WHEELDOWN", kScriptWheelDown},
        {"LIVE_CAMERA", kScriptLiveCamera},
    };
    for (auto& n : kNames) {
        if (std::strcmp(name, n.name) == 0) {
            return n.bit;
        }
    }
    std::fprintf(stderr, "frontline: FRONTLINE_INPUT: no action @%s\n", name);
    return 0;
}

bool IsScriptMouse(u32 bits) { return bits >= kScriptLookLeft && bits <= kScriptLiveCamera; }

u32 ScriptBit(const char* name) {
    static const struct {
        const char* name;
        u32 bit;
    } kNames[] = {{"LEFT", 0x0001},   {"RIGHT", 0x0002}, {"DOWN", 0x0004},    {"UP", 0x0008},     {"Z", 0x0010},
                  {"R", 0x0020},      {"L", 0x0040},     {"A", 0x0100},       {"B", 0x0200},      {"X", 0x0400},
                  {"Y", 0x0800},      {"START", 0x1000}, {"SUP", 0x10000},    {"SDOWN", 0x20000}, {"SLEFT", 0x40000},
                  {"SRIGHT", 0x80000}};
    for (auto& n : kNames) {
        if (std::strcmp(name, n.name) == 0) {
            return n.bit;
        }
    }
    std::fprintf(stderr, "frontline: FRONTLINE_INPUT: no button %s\n", name);
    return 0;
}

void LoadScript() {
    g_scriptLength = 0;
    const char* env = std::getenv("FRONTLINE_INPUT");
    if (env == nullptr) {
        return;
    }
    static char script[8192];
    std::snprintf(script, sizeof(script), "%s", env);
    char* save;
    for (char* item = strtok_r(script, ",", &save); item != nullptr && g_scriptLength < 256;
         item = strtok_r(nullptr, ",", &save)) {
        char* colon = std::strchr(item, ':');
        if (colon == nullptr) {
            continue;
        }
        *colon = 0;
        float duration = 0.2f;
        if (char* plus = std::strchr(colon + 1, '+')) {
            *plus = 0;
            duration = (float)std::atof(plus + 1);
        }
        const char* name = colon + 1;
        if (std::strncmp(name, "@TYPE=", 6) == 0) {
            if (g_numScriptTyping < 32) {
                g_scriptTyping[g_numScriptTyping++] = {(float)std::atof(item), name + 6};
            }
            continue;
        }
        bool native = name[0] == '@';
        g_script[g_scriptLength++] = {(float)std::atof(item), duration,
                                      native ? ScriptNativeBit(name + 1) : ScriptBit(name), native};
    }
}

std::atomic<float> g_levelClock{-1};

// The time the script runs by.
float ScriptClock() {
    static const char* const s_clock = std::getenv("FRONTLINE_INPUT_CLOCK");
    static const bool s_level = s_clock != nullptr && std::strcmp(s_clock, "level") == 0;
    return s_level ? g_levelClock.load() : (float)frontline::os::RunTime() / OS_TIMER_CLOCK;
}

// Controller 1 with the script's presses at this moment.
void ApplyScript(PADStatus* status) {
    if (g_scriptLength < 0) {
        LoadScript();
    }
    if (g_scriptLength == 0) {
        return;
    }
    float t = ScriptClock();
    u32 held = 0;
    for (int i = 0; i < g_scriptLength; i++) {
        if (!g_script[i].native && t >= g_script[i].time && t < g_script[i].time + g_script[i].duration) {
            held |= g_script[i].bits;
        }
    }
    status->err = PAD_ERR_NONE;
    status->button |= (u16)held;
    if (held != 0) {
        UsedDevice(NATIVE_DEVICE_CONTROLLER);
    }
    if (held & 0x30000) {
        status->stickY = (held & 0x10000) ? 100 : -100;
    }
    if (held & 0xC0000) {
        status->stickX = (held & 0x80000) ? 100 : -100;
    }
}

// The script's mouse look from `last` to `t` (seconds), added to `input`.
void ScriptLook(float last, float t, NativeInput* input) {
    for (int i = 0; i < g_scriptLength; i++) {
        const Press& p = g_script[i];
        if (!p.native || !IsScriptMouse(p.bits) || p.bits >= kScriptWheelUp) {
            continue;
        }
        float from = last > p.time ? last : p.time;
        float to = t < p.time + p.duration ? t : p.time + p.duration;
        float turn = to > from ? to - from : 0;
        switch (p.bits) {
        case kScriptLookLeft: input->lookRight -= turn; break;
        case kScriptLookRight: input->lookRight += turn; break;
        case kScriptLookUp: input->lookUp += turn; break;
        case kScriptLookDown: input->lookUp -= turn; break;
        }
    }
}

// The script's keyboard and mouse at this moment, added to `input`.
void ApplyNativeScript(NativeInput* input) {
    if (g_scriptLength < 0) {
        LoadScript();
    }
    float t = ScriptClock();
    float last = g_scriptLastTake < 0 ? t : g_scriptLastTake.load();
    g_scriptLastTake = t;
    for (int i = 0; i < g_scriptLength; i++) {
        const Press& p = g_script[i];
        if (!p.native) {
            continue;
        }
        if (!IsScriptMouse(p.bits)) {
            if (t >= p.time && t < p.time + p.duration) {
                input->held |= p.bits;
            }
            continue;
        }
        if (p.bits == kScriptLiveCamera && p.time > last && p.time <= t) {
            frontline::ToggleLiveCamera();
        }
        if (p.bits == kScriptWheelUp || p.bits == kScriptWheelDown) {
            if (p.time > last && p.time <= t) {
                input->wheel += p.bits == kScriptWheelUp ? 1 : -1;
            }
        }
    }
    for (int i = 0; i < g_numScriptTyping; i++) {
        if (g_scriptTyping[i].time > last && g_scriptTyping[i].time <= t) {
            const char* text = g_scriptTyping[i].text;
            frontline::TypeText(std::strcmp(text, "ENTER") == 0       ? "\r"
                                : std::strcmp(text, "BACKSPACE") == 0 ? "\b"
                                : std::strcmp(text, "ESC") == 0       ? "\x1b"
                                                                      : text);
        }
    }
    // Radians a second over the part of each hold since the last take.
    ScriptLook(last, t, input);
}

void ClampTrigger(u8* trigger, u8 min, u8 max) {
    if (*trigger <= min) {
        *trigger = 0;
        return;
    }
    if (*trigger > max) {
        *trigger = max;
    }
    *trigger -= min;
}

}  // namespace

extern "C" void NativeLevelClock(float seconds) { g_levelClock = seconds; }

void PadSample() {
    if (g_samplingCallback != nullptr) {
        g_samplingCallback();
    }
}

void frontline::SetPadState(int port, const PADStatus& status) {
    pthread_mutex_lock(&g_lock);
    g_state[port] = status;
    pthread_mutex_unlock(&g_lock);
    if (PadInUse(status)) {
        UsedDevice(NATIVE_DEVICE_CONTROLLER);
    }
}

uint32_t frontline::GetPadMotor(int port) { return g_motor[port]; }

void frontline::SetKeyboardMouse(int port, uint32_t held, float lookRight, float lookUp, int wheel) {
    pthread_mutex_lock(&g_lock);
    NativeInput& in = g_keyboardMouse[port];
    in.pressed |= held & ~in.held;
    in.held = held;
    in.lookRight += lookRight;
    in.lookUp += lookUp;
    in.wheel += wheel;
    pthread_mutex_unlock(&g_lock);
    if (held != 0 || lookRight != 0 || lookUp != 0 || wheel != 0) {
        UsedDevice(NATIVE_DEVICE_KEYBOARD);
    }
}

void frontline::PressAction(int port, uint32_t action) {
    pthread_mutex_lock(&g_lock);
    g_keyboardMouse[port].pressed |= action;
    pthread_mutex_unlock(&g_lock);
}

void frontline::SetPadActions(int port, uint32_t held) {
    pthread_mutex_lock(&g_lock);
    g_keyboardMouse[port].pressed |= held & ~g_padActions[port];
    g_padActions[port] = held;
    pthread_mutex_unlock(&g_lock);
    if (held != 0) {
        UsedDevice(NATIVE_DEVICE_CONTROLLER);
    }
}

void frontline::AddMouseLook(int port, float lookRight, float lookUp) {
    pthread_mutex_lock(&g_lock);
    g_keyboardMouse[port].lookRight += lookRight;
    g_keyboardMouse[port].lookUp += lookUp;
    pthread_mutex_unlock(&g_lock);
    if (lookRight != 0 || lookUp != 0) {
        UsedDevice(NATIVE_DEVICE_KEYBOARD);
    }
}

void frontline::AddTouchLook(int port, float lookRight, float lookUp) {
    pthread_mutex_lock(&g_lock);
    g_keyboardMouse[port].lookRight += lookRight;
    g_keyboardMouse[port].lookUp += lookUp;
    pthread_mutex_unlock(&g_lock);
    if (lookRight != 0 || lookUp != 0) {
        UsedDevice(NATIVE_DEVICE_CONTROLLER);
    }
}

void frontline::SetKeyLabel(int label, const char* text) {
    if (label >= 0 && label < NATIVE_NUM_LABELS) {
        pthread_mutex_lock(&g_lock);
        std::snprintf(g_keyLabels[label], sizeof(g_keyLabels[label]), "%s", text);
        pthread_mutex_unlock(&g_lock);
    }
}

bool frontline::TextEntryActive() { return g_textEntry; }

void frontline::TypeText(const char* utf8) {
    UsedDevice(NATIVE_DEVICE_KEYBOARD);
    pthread_mutex_lock(&g_lock);
    for (const unsigned char* p = (const unsigned char*)utf8; *p != 0;) {
        // Latin-1 is UTF-8's one-byte characters and the two-byte ones from C2 and C3.
        unsigned c = *p++;
        if (c >= 0x80) {
            const bool latin1 = (c == 0xC2 || c == 0xC3) && (*p & 0xC0) == 0x80;
            c = latin1 ? (c & 3) << 6 | (*p & 0x3F) : 0;
            while ((*p & 0xC0) == 0x80) {
                p++;
            }
        }
        const bool key = c == '\r' || c == '\b' || c == 0x1B;
        const bool letter = (c >= 0x20 && c < 0x7F) || c >= 0xA0;
        if ((key || letter) && g_textEntry && g_numTyped < (int)sizeof(g_typed)) {
            g_typed[g_numTyped++] = (char)c;
        }
    }
    pthread_mutex_unlock(&g_lock);
}

extern "C" void NativeTextEntry(int on) {
    pthread_mutex_lock(&g_lock);
    g_numTyped = 0;
    g_textEntry = on != 0;
    pthread_mutex_unlock(&g_lock);
}

extern "C" int NativeTakeTyped(char* out, int size) {
    pthread_mutex_lock(&g_lock);
    int n = g_numTyped < size - 1 ? g_numTyped : size - 1;
    std::memcpy(out, g_typed, n);
    out[n] = 0;
    g_numTyped -= n;
    std::memmove(g_typed, g_typed + n, g_numTyped);
    pthread_mutex_unlock(&g_lock);
    return n;
}

extern "C" int NativePromptDevice(void) { return __atomic_load_n(&g_promptDevice, __ATOMIC_RELAXED); }

extern "C" unsigned int NativePromptDeviceChanges(void) {
    return __atomic_load_n(&g_promptDeviceChanges, __ATOMIC_ACQUIRE);
}

// The app sets labels at startup and again when keys are rebound, so the
// game reads a copy of its own (prompts and icons are made as screens load).
extern "C" const char* NativeKeyLabel(int label) {
    if (label < 0 || label >= NATIVE_NUM_LABELS) {
        return "";
    }
    static thread_local char copies[NATIVE_NUM_LABELS][sizeof(g_keyLabels[0])];
    pthread_mutex_lock(&g_lock);
    std::memcpy(copies[label], g_keyLabels[label], sizeof(copies[label]));
    pthread_mutex_unlock(&g_lock);
    return copies[label];
}

bool frontline::IsPlaying() { return __atomic_load_n(&g_inputFor, __ATOMIC_RELAXED) == NATIVE_INPUT_PLAYING; }

bool frontline::IsScopeUp() { return IsPlaying() && g_scopeUp.load(std::memory_order_relaxed); }

extern "C" void NativeScopeUp(int port, int up) {
    if (port == 0) {
        g_scopeUp.store(up != 0, std::memory_order_relaxed);
    }
}

bool frontline::IsFlyingCamera() { return __atomic_load_n(&g_inputFor, __ATOMIC_RELAXED) >= NATIVE_INPUT_CAMERA; }

bool frontline::IsLiveCamera() { return __atomic_load_n(&g_inputFor, __ATOMIC_RELAXED) == NATIVE_INPUT_LIVE_CAMERA; }

void frontline::ToggleLiveCamera() { g_liveCameraAsked.store(true); }

extern "C" int NativeTakeFreeCameraAsked(void) { return g_liveCameraAsked.exchange(false); }

extern "C" int NativeFreeCameraOffered(void) { return TARGET_OS_OSX; }

extern "C" void NativeTakeInput(int port, int now, NativeInput* input) {
    // Exit Game, confirmed: the game's input update, once a frame on its main
    // loop, is where it halts (PADRead runs in the retrace interrupt).
    if (port == 0 && g_exitConfirmed.load(std::memory_order_acquire) && frontline::os::CanLeaveHere()) {
        g_exitConfirmed.store(false);
        std::fprintf(stderr, "frontline: exiting the game\n");
        frontline::os::Halt();
    }
    if (port == 0) {
        frontline::os::WarpRebootIfAsked();
    }
    pthread_mutex_lock(&g_lock);
    *input = g_keyboardMouse[port];
    input->held |= g_padActions[port];
    g_keyboardMouse[port].pressed = 0;
    g_keyboardMouse[port].lookRight = 0;
    g_keyboardMouse[port].lookUp = 0;
    g_keyboardMouse[port].wheel = 0;
    pthread_mutex_unlock(&g_lock);
    if (port == 0) {
        __atomic_store_n(&g_inputFor, now, __ATOMIC_RELAXED);
        NativeInput script = {};
        ApplyNativeScript(&script);
        if (script.held != 0 || script.lookRight != 0 || script.lookUp != 0 || script.wheel != 0) {
            UsedDevice(NATIVE_DEVICE_KEYBOARD);
        }
        input->held |= script.held;
        input->lookRight += script.lookRight;
        input->lookUp += script.lookUp;
        input->wheel += script.wheel;
    }
}

namespace {

// Exit Game: B pressed on the main menu (from PADRead).
void NoteExitPresses(const PADStatus* status, const uint32_t* actions) {
    for (int port = 0; port < 4; port++) {
        const bool held = status[port].err == PAD_ERR_NONE &&
                          ((status[port].button & kButtonB) != 0 || (actions[port] & NATIVE_ACTION_MENU_B) != 0);
        if (held && !g_bHeld[port] && g_exitOffered.load(std::memory_order_relaxed) &&
            g_atExitMenu.load(std::memory_order_relaxed)) {
            g_exitRequested.store(true, std::memory_order_release);
        }
        g_bHeld[port] = held;
    }
}

}  // namespace

void frontline::SetExitGameOffered(bool offered) { g_exitOffered.store(offered, std::memory_order_relaxed); }

bool frontline::TakeExitGameRequest() { return g_exitRequested.exchange(false, std::memory_order_acq_rel); }

bool frontline::StopGame() {
    if (os::Halted()) {
        return true;
    }
    g_exitConfirmed.store(true, std::memory_order_release);
    if (os::WaitForHalt(5)) {
        return true;
    }
    g_exitConfirmed.store(false);  // the game didn't reach a read: it keeps running
    return false;
}

extern "C" {

u32 PADRead(PADStatus* status) {
    frontline::os::SafePoint();
    pthread_mutex_lock(&g_lock);
    std::memcpy(status, g_state, sizeof(g_state));
    uint32_t actions[4];
    std::memcpy(actions, g_padActions, sizeof(actions));
    pthread_mutex_unlock(&g_lock);
    ApplyScript(&status[0]);
    static const bool s_two = std::getenv("FRONTLINE_INPUT_TWO") != nullptr;
    if (s_two) {
        status[1] = status[0];
    }
    NoteExitPresses(status, actions);
    return 0;
}

// Exit Game: the game says when the main menu shows it (NativeAtExitMenu), and
// B there asks the app.
int NativeExitGameOffered(void) { return g_exitOffered.load(std::memory_order_relaxed) ? 1 : 0; }

void NativeAtExitMenu(int yes) { g_atExitMenu.store(yes != 0, std::memory_order_relaxed); }

void PADClamp(PADStatus* status) {
    for (int i = 0; i < 4; i++, status++) {
        if (status->err != PAD_ERR_NONE) {
            continue;
        }
        ClampStick(&status->stickX, &status->stickY, 72, 40, 15);
        ClampStick(&status->substickX, &status->substickY, 59, 31, 15);
        ClampTrigger(&status->triggerLeft, 30, 180);
        ClampTrigger(&status->triggerRight, 30, 180);
    }
}

BOOL PADReset(u32) { return TRUE; }
BOOL PADRecalibrate(u32) { return TRUE; }

void PADControlMotor(s32 chan, u32 command) {
    if (chan >= 0 && chan < 4) {
        g_motor[chan] = command;
    }
}

PADSamplingCallback PADSetSamplingCallback(PADSamplingCallback callback) {
    PADSamplingCallback prev = g_samplingCallback;
    g_samplingCallback = callback;
    return prev;
}

BOOL __PADDisableRecalibration(BOOL) { return FALSE; }

u32 SIProbe(s32 chan) {
    pthread_mutex_lock(&g_lock);
    bool connected = g_state[chan].err == PAD_ERR_NONE;
    pthread_mutex_unlock(&g_lock);
    return connected ? 0x09000000 : 0x00000008;  // SI_GC_CONTROLLER : SI_ERROR_NO_RESPONSE
}

void SISetSamplingRate(u32) {}

}  // extern "C"

void frontline::os::StopRumble() {
    for (u32& motor : g_motor) {
        motor = PAD_MOTOR_STOP;
    }
}

// Rebooting (os/reboot.cpp): the game's callback and rumble go; the app's
// input stays.
void frontline::os::ResetPad() {
    g_samplingCallback = nullptr;
    for (u32& motor : g_motor) {
        motor = PAD_MOTOR_STOP;
    }
    __atomic_store_n(&g_inputFor, NATIVE_INPUT_MENUS, __ATOMIC_RELAXED);
    g_scopeUp.store(false);
    g_liveCameraAsked.store(false);
    g_atExitMenu.store(false);
    NativeTextEntry(0);
    g_exitRequested.store(false);
}
