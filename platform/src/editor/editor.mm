// The level editor's overlay (docs/port/editor-status.md): Dear ImGui drawn
// over the picture the display presents. Developer only: with FRONTLINE_EDITOR
// (macOS dev builds) it's built in; without it, every call here does nothing.
//
// Threads: ImGui lives on the display thread, which builds and draws each
// frame (Encode, from display.mm's Show). The app's events arrive on its main
// thread; they're queued here and handed to ImGui at the start of the next
// frame. While the overlay shows, the app sends the keyboard and mouse here
// instead of to the game.
//
// The game's frames (frontline/editor.h): while the overlay shows, the game
// thread fills one each drawn frame (NativeEditorBeginFrame, then
// NativeEditorPublish) and the display thread reads the latest. There are
// three, so the game never writes the one being read or the latest.
//
// FRONTLINE_EDITOR_SHOW=1 shows the overlay from the start (for display
// dumps: a headless run with FRONTLINE_DISPLAY_RATE and FRONTLINE_DISPLAY_DUMP).

#include "editor/editor.h"

#include "frontline/editor.h"

#include "frontline/display.h"
// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "frontline/platform.h"
#include "os/os_internal.h"
#include "render/mode.h"
#undef BOOL

#if FRONTLINE_EDITOR

#include <pthread.h>

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "backends/imgui_impl_metal.h"
#include "editor/editor_internal.h"
#include "imgui.h"
#include "imgui_internal.h"
#import <Foundation/Foundation.h>
#include <exception>

namespace {

struct Event {
    enum Kind { MousePos, MouseButton, Wheel, Key, Text, Focus } kind;
    float x = 0, y = 0;
    int code = 0;
    bool down = false;
    std::string text;
};

pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
std::vector<Event> g_events;  // from the app, for the next frame
constexpr size_t kMaxEvents = 4096;

std::atomic<bool> g_visible{[] {
    const char* show = std::getenv("FRONTLINE_EDITOR_SHOW");
    return show != nullptr && std::atoi(show) != 0;
}()};
std::atomic<float> g_scale{1};

// The display thread's.
bool g_ready;
bool g_built;  // a frame was built since the overlay last showed
double g_lastTime;
frontline::editor::PictureRect g_picture;  // in pixels until Encode scales it

// The game's frames: which one the game is filling, which is the latest
// complete one, and which the display thread is reading.
pthread_mutex_t g_frameLock = PTHREAD_MUTEX_INITIALIZER;
NativeEditorFrame* g_frames[3];
int g_writing = -1, g_latest = -1, g_reading = -1;
std::atomic<int> g_framesSinceReset{0};

// The latest complete frame, for this ImGui frame (display thread).
const NativeEditorFrame* TakeLatest() {
    pthread_mutex_lock(&g_frameLock);
    if (g_latest >= 0) {
        g_reading = g_latest;
    }
    const NativeEditorFrame* f = g_reading >= 0 ? g_frames[g_reading] : nullptr;
    pthread_mutex_unlock(&g_frameLock);
    return f;
}

void Push(Event e) {
    pthread_mutex_lock(&g_lock);
    if (g_events.size() < kMaxEvents) {
        g_events.push_back(std::move(e));
    }
    pthread_mutex_unlock(&g_lock);
}

// macOS virtual key codes (Carbon's kVK_*) to ImGui's keys.
ImGuiKey KeyFromMac(int code) {
    static const ImGuiKey letters[] = {
        ImGuiKey_A, ImGuiKey_S, ImGuiKey_D, ImGuiKey_F, ImGuiKey_H, ImGuiKey_G, ImGuiKey_Z, ImGuiKey_X,
        ImGuiKey_C, ImGuiKey_V, ImGuiKey_None, ImGuiKey_B, ImGuiKey_Q, ImGuiKey_W, ImGuiKey_E, ImGuiKey_R,
        ImGuiKey_Y, ImGuiKey_T, ImGuiKey_1, ImGuiKey_2, ImGuiKey_3, ImGuiKey_4, ImGuiKey_6, ImGuiKey_5,
        ImGuiKey_Equal, ImGuiKey_9, ImGuiKey_7, ImGuiKey_Minus, ImGuiKey_8, ImGuiKey_0, ImGuiKey_RightBracket,
        ImGuiKey_O, ImGuiKey_U, ImGuiKey_LeftBracket, ImGuiKey_I, ImGuiKey_P, ImGuiKey_Enter, ImGuiKey_L,
        ImGuiKey_J, ImGuiKey_Apostrophe, ImGuiKey_K, ImGuiKey_Semicolon, ImGuiKey_Backslash, ImGuiKey_Comma,
        ImGuiKey_Slash, ImGuiKey_N, ImGuiKey_M, ImGuiKey_Period, ImGuiKey_Tab, ImGuiKey_Space,
        ImGuiKey_GraveAccent, ImGuiKey_Backspace, ImGuiKey_None, ImGuiKey_Escape,
    };
    if (code >= 0 && code < (int)(sizeof(letters) / sizeof(letters[0]))) {
        return letters[code];
    }
    switch (code) {
    case 0x37: return ImGuiKey_LeftSuper;
    case 0x36: return ImGuiKey_RightSuper;
    case 0x38: return ImGuiKey_LeftShift;
    case 0x3C: return ImGuiKey_RightShift;
    case 0x3A: return ImGuiKey_LeftAlt;
    case 0x3D: return ImGuiKey_RightAlt;
    case 0x3B: return ImGuiKey_LeftCtrl;
    case 0x3E: return ImGuiKey_RightCtrl;
    case 0x39: return ImGuiKey_CapsLock;
    case 0x41: return ImGuiKey_KeypadDecimal;
    case 0x43: return ImGuiKey_KeypadMultiply;
    case 0x45: return ImGuiKey_KeypadAdd;
    case 0x4B: return ImGuiKey_KeypadDivide;
    case 0x4C: return ImGuiKey_KeypadEnter;
    case 0x4E: return ImGuiKey_KeypadSubtract;
    case 0x51: return ImGuiKey_KeypadEqual;
    case 0x52: return ImGuiKey_Keypad0;
    case 0x53: return ImGuiKey_Keypad1;
    case 0x54: return ImGuiKey_Keypad2;
    case 0x55: return ImGuiKey_Keypad3;
    case 0x56: return ImGuiKey_Keypad4;
    case 0x57: return ImGuiKey_Keypad5;
    case 0x58: return ImGuiKey_Keypad6;
    case 0x59: return ImGuiKey_Keypad7;
    case 0x5B: return ImGuiKey_Keypad8;
    case 0x5C: return ImGuiKey_Keypad9;
    case 0x60: return ImGuiKey_F5;
    case 0x61: return ImGuiKey_F6;
    case 0x62: return ImGuiKey_F7;
    case 0x63: return ImGuiKey_F3;
    case 0x64: return ImGuiKey_F8;
    case 0x65: return ImGuiKey_F9;
    case 0x67: return ImGuiKey_F11;
    case 0x6D: return ImGuiKey_F10;
    case 0x6F: return ImGuiKey_F12;
    case 0x72: return ImGuiKey_Insert;
    case 0x73: return ImGuiKey_Home;
    case 0x74: return ImGuiKey_PageUp;
    case 0x75: return ImGuiKey_Delete;
    case 0x76: return ImGuiKey_F4;
    case 0x77: return ImGuiKey_End;
    case 0x78: return ImGuiKey_F2;
    case 0x79: return ImGuiKey_PageDown;
    case 0x7A: return ImGuiKey_F1;
    case 0x7B: return ImGuiKey_LeftArrow;
    case 0x7C: return ImGuiKey_RightArrow;
    case 0x7D: return ImGuiKey_DownArrow;
    case 0x7E: return ImGuiKey_UpArrow;
    default: return ImGuiKey_None;
    }
}

// The modifier a modifier key holds, for ImGui's ImGuiMod_* state.
ImGuiKey ModifierOf(ImGuiKey key) {
    switch (key) {
    case ImGuiKey_LeftSuper:
    case ImGuiKey_RightSuper: return ImGuiMod_Super;
    case ImGuiKey_LeftShift:
    case ImGuiKey_RightShift: return ImGuiMod_Shift;
    case ImGuiKey_LeftAlt:
    case ImGuiKey_RightAlt: return ImGuiMod_Alt;
    case ImGuiKey_LeftCtrl:
    case ImGuiKey_RightCtrl: return ImGuiMod_Ctrl;
    default: return ImGuiKey_None;
    }
}

void Setup() {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;  // no layout file yet (E1 decides where one lives)
    io.BackendPlatformName = "frontline_editor";
    // A panel's mistake (an unbalanced Begin/End, a missing Pop) is repaired
    // and logged (EditorLog) instead of stopping the app.
    io.ConfigErrorRecoveryEnableAssert = false;
    io.ConfigErrorRecoveryEnableDebugLog = true;
    io.ConfigErrorRecoveryEnableTooltip = true;
    ImGui::StyleColorsDark();
    ImGui_ImplMetal_Init(frontline::MetalDevice());
    g_ready = true;
}

// FRONTLINE_EDITOR_SCRIPT=<frame>:m:<x>:<y>|<frame>:d|<frame>:u|<frame>:r|<frame>:R|
// <frame>:k:<code>|<frame>:K:<code>[,...] (tests): at each editor frame (counted from
// the first shown), the mouse moves to x,y (ImGui points), presses or releases its left
// button (d, u) or its right one (r, R), or a key (a Mac key code, decimal) goes down or up.
void ScriptedInput() {
    static int s_frame = 0;
    static std::string s_script = [] {
        const char* env = std::getenv("FRONTLINE_EDITOR_SCRIPT");
        return std::string(env != nullptr ? env : "");
    }();
    s_frame++;
    for (size_t at = 0; at < s_script.size();) {
        size_t end = s_script.find(',', at);
        std::string step = s_script.substr(at, end == std::string::npos ? std::string::npos : end - at);
        at = end == std::string::npos ? s_script.size() : end + 1;
        int frame = 0;
        char what = 0;
        float x = 0, y = 0;
        if (std::sscanf(step.c_str(), "%d:%c:%f:%f", &frame, &what, &x, &y) < 2 || frame != s_frame) {
            continue;
        }
        Event e;
        if (what == 'm') {
            e.kind = Event::MousePos;
            e.x = x;
            e.y = y;
        } else if (what == 'k' || what == 'K') {
            e.kind = Event::Key;
            e.code = (int)x;
            e.down = what == 'k';
        } else {
            e.kind = Event::MouseButton;
            e.code = what == 'r' || what == 'R' ? 1 : 0;
            e.down = what == 'd' || what == 'r';
        }
        pthread_mutex_lock(&g_lock);
        g_events.push_back(e);
        pthread_mutex_unlock(&g_lock);
    }
}

// The editor's error log: stderr and ~/Library/Logs/Frontline Rewritten/editor.log.
void EditorLog(const char* format, ...) {
    char text[1024];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    std::fprintf(stderr, "[editor] %s\n", text);
    static FILE* file = [] {
        NSString* dir = [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Logs/Frontline Rewritten"];
        [NSFileManager.defaultManager createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:nil];
        return std::fopen([dir stringByAppendingPathComponent:@"editor.log"].UTF8String, "a");
    }();
    if (file != nullptr) {
        NSString* when = [NSDateFormatter localizedStringFromDate:NSDate.date
                                                        dateStyle:NSDateFormatterShortStyle
                                                        timeStyle:NSDateFormatterMediumStyle];
        std::fprintf(file, "%s  %s\n", when.UTF8String, text);
        std::fflush(file);
    }
}

// New lines of ImGui's debug log (its recoverable errors) go to EditorLog.
void FlushImGuiLog() {
    ImGuiContext& g = *ImGui::GetCurrentContext();
    static int s_read = 0;
    if (g.DebugLogBuf.size() < s_read) {
        s_read = 0;  // ImGui cleared it
    }
    const char* begin = g.DebugLogBuf.begin() + s_read;
    const char* end = g.DebugLogBuf.end();
    for (const char* line = begin; line < end;) {
        const char* stop = (const char*)std::memchr(line, '\n', end - line);
        if (stop == nullptr) {
            break;
        }
        EditorLog("imgui: %.*s", (int)(stop - line), line);
        line = stop + 1;
        s_read = (int)(line - g.DebugLogBuf.begin());
    }
}

// Builds the panels; a C++ or Objective-C exception from one is logged and the
// frame's ImGui state put back, so the frame still ends (an unended frame
// stops the app at the next NewFrame).
void BuildUISafely(const NativeEditorFrame* frame, const frontline::editor::PictureRect& picture) {
    ImGuiErrorRecoveryState state;
    ImGui::ErrorRecoveryStoreState(&state);
    bool failed = false;
    @try {
        try {
            frontline::editor::BuildUI(frame, picture);
        } catch (const std::exception& e) {
            EditorLog("a panel threw %s", e.what());
            failed = true;
        } catch (...) {
            EditorLog("a panel threw a C++ exception");
            failed = true;
        }
    } @catch (NSException* e) {
        EditorLog("a panel raised %s: %s", e.name.UTF8String, e.reason.UTF8String);
        failed = true;
    }
    if (failed) {
        ImGui::ErrorRecoveryTryToRecoverState(&state);
    }
}

void Drain(ImGuiIO& io) {
    std::vector<Event> events;
    pthread_mutex_lock(&g_lock);
    events.swap(g_events);
    pthread_mutex_unlock(&g_lock);
    for (const Event& e : events) {
        switch (e.kind) {
        case Event::MousePos:
            io.AddMousePosEvent(e.x, e.y);
            break;
        case Event::MouseButton:
            io.AddMouseButtonEvent(e.code, e.down);
            break;
        case Event::Wheel:
            io.AddMouseWheelEvent(e.x, e.y);
            break;
        case Event::Key: {
            ImGuiKey key = KeyFromMac(e.code);
            if (key == ImGuiKey_None) {
                break;
            }
            if (ImGuiKey mod = ModifierOf(key); mod != ImGuiKey_None) {
                io.AddKeyEvent(mod, e.down);
            }
            io.AddKeyEvent(key, e.down);
            break;
        }
        case Event::Text:
            io.AddInputCharactersUTF8(e.text.c_str());
            break;
        case Event::Focus:
            io.AddFocusEvent(e.down);
            break;
        }
    }
}

MTLRenderPassDescriptor* PassOver(id<MTLTexture> target) {
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = target;
    pass.colorAttachments[0].loadAction = MTLLoadActionLoad;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    return pass;
}

}  // namespace

bool frontline::EditorAvailable() { return true; }

bool frontline::EditorVisible() { return g_visible.load(std::memory_order_relaxed); }

void frontline::SetEditorVisible(bool visible) {
    if (visible != g_visible.exchange(visible)) {
        Push({Event::Focus, 0, 0, 0, visible, {}});
    }
}

void frontline::SetEditorScale(float pixelsPerPoint) { g_scale.store(pixelsPerPoint > 0 ? pixelsPerPoint : 1); }

void frontline::EditorMouseMoved(float x, float y) { Push({Event::MousePos, x, y, 0, false, {}}); }

void frontline::EditorMouseButton(int button, bool down) {
    if (button >= 0 && button < 5) {
        Push({Event::MouseButton, 0, 0, button, down, {}});
    }
}

void frontline::EditorScrolled(float dx, float dy) { Push({Event::Wheel, dx, dy, 0, false, {}}); }

void frontline::EditorKey(int macKeyCode, bool down) { Push({Event::Key, 0, 0, macKeyCode, down, {}}); }

void frontline::EditorText(const char* utf8) {
    if (utf8 != nullptr && *utf8 != 0) {
        Push({Event::Text, 0, 0, 0, false, utf8});
    }
}

void frontline::editor::Encode(id<MTLCommandBuffer> commands, id<MTLTexture> target, double time) {
    if (!g_visible.load(std::memory_order_relaxed)) {
        g_built = false;
        g_lastTime = 0;
        return;
    }
    if (!g_ready) {
        Setup();
    }
    ImGuiIO& io = ImGui::GetIO();
    const float scale = g_scale.load(std::memory_order_relaxed);
    io.DisplaySize = ImVec2(target.width / scale, target.height / scale);
    io.DisplayFramebufferScale = ImVec2(scale, scale);
    io.DeltaTime = g_lastTime > 0 && time > g_lastTime ? (float)(time - g_lastTime) : 1.0f / 60;
    g_lastTime = time;
    ScriptedInput();
    Drain(io);

    frontline::editor::PictureRect picture = g_picture;
    picture.x /= scale;
    picture.y /= scale;
    picture.w /= scale;
    picture.h /= scale;
    const NativeEditorFrame* frame = TakeLatest();

    MTLRenderPassDescriptor* pass = PassOver(target);
    ImGui_ImplMetal_NewFrame(pass);
    // A frame left unended (seen in the app after the Speech window's category
    // drop-down and the app losing focus) would stop the app at NewFrame:
    // end it now, which recovers its windows, and say so.
    if (ImGuiContext& g = *ImGui::GetCurrentContext(); g.FrameCount > 0 && g.FrameCountEnded != g.FrameCount) {
        EditorLog("editor frame %d never ended (in frame scope: %d); ending it now", g.FrameCount,
                  g.WithinFrameScope ? 1 : 0);
        ImGui::EndFrame();
        FlushImGuiLog();
    }
    ImGui::NewFrame();
    BuildUISafely(frame, picture);
    ImGui::Render();
    FlushImGuiLog();
    id<MTLRenderCommandEncoder> encoder = [commands renderCommandEncoderWithDescriptor:pass];
    ImGui_ImplMetal_RenderDrawData(ImGui::GetDrawData(), commands, encoder);
    [encoder endEncoding];
    g_built = true;
}

bool frontline::editor::OverlayVisible() { return g_visible.load(std::memory_order_relaxed); }

void frontline::editor::SetPicture(double x, double y, double w, double h) {
    g_picture.x = (float)x;
    g_picture.y = (float)y;
    g_picture.w = (float)w;
    g_picture.h = (float)h;
    g_picture.valid = w > 0 && h > 0;
}

void frontline::os::ResetEditor() {
    pthread_mutex_lock(&g_frameLock);
    g_writing = -1;
    g_latest = -1;
    pthread_mutex_unlock(&g_frameLock);
    g_framesSinceReset.store(0);
    frontline::editor::ResetUI();
}

extern "C" int NativeEditorFrozen(void) {
    return (g_visible.load(std::memory_order_relaxed) && frontline::editor::FreezeWanted()) || frontline::render::Frozen();
}

extern "C" int NativeEditorSelected(void) { return frontline::editor::SelectedRecord(); }

extern "C" NativeEditorFrame* NativeEditorBeginFrame(void) {
    if (!g_visible.load(std::memory_order_relaxed)) {
        return nullptr;
    }
    pthread_mutex_lock(&g_frameLock);
    int i = 0;
    while (i == g_latest || i == g_reading) {
        i++;
    }
    if (g_frames[i] == nullptr) {
        g_frames[i] = static_cast<NativeEditorFrame*>(std::calloc(1, sizeof(NativeEditorFrame)));
    }
    g_writing = g_frames[i] != nullptr ? i : -1;
    NativeEditorFrame* f = g_writing >= 0 ? g_frames[i] : nullptr;
    pthread_mutex_unlock(&g_frameLock);
    return f;
}

extern "C" void NativeEditorPublish(void) {
    pthread_mutex_lock(&g_frameLock);
    if (g_writing >= 0) {
        g_latest = g_writing;
        g_writing = -1;
    }
    pthread_mutex_unlock(&g_frameLock);
    g_framesSinceReset.fetch_add(1, std::memory_order_relaxed);
}

int frontline::editor::FramesSinceReset() { return g_framesSinceReset.load(std::memory_order_relaxed); }

namespace {
pthread_mutex_t g_lightingLock = PTHREAD_MUTEX_INITIALIZER;
bool g_lightingWanted;
NativeLevelLighting g_lighting;
}  // namespace

void frontline::editor::PreviewLighting(const NativeLevelLighting& lighting) {
    pthread_mutex_lock(&g_lightingLock);
    g_lighting = lighting;
    g_lightingWanted = true;
    pthread_mutex_unlock(&g_lightingLock);
}

extern "C" int NativeEditorTakeLighting(NativeLevelLighting* out) {
    pthread_mutex_lock(&g_lightingLock);
    const bool wanted = g_lightingWanted;
    if (wanted) {
        *out = g_lighting;
        g_lightingWanted = false;
    }
    pthread_mutex_unlock(&g_lightingLock);
    return wanted ? 1 : 0;
}

namespace {
pthread_mutex_t g_auditionLock = PTHREAD_MUTEX_INITIALIZER;
bool g_auditionWanted;
NativeEditorAudition g_audition;
}  // namespace

void frontline::editor::Audition(int mission, int stage, int bank, int patch, bool stop) {
    pthread_mutex_lock(&g_auditionLock);
    g_audition = {mission, stage, bank, patch, stop ? 1 : 0};
    g_auditionWanted = true;
    pthread_mutex_unlock(&g_auditionLock);
}

extern "C" int NativeEditorTakeAudition(NativeEditorAudition* out) {
    pthread_mutex_lock(&g_auditionLock);
    const bool wanted = g_auditionWanted;
    if (wanted) {
        *out = g_audition;
        g_auditionWanted = false;
    }
    pthread_mutex_unlock(&g_auditionLock);
    return wanted ? 1 : 0;
}

namespace {
pthread_mutex_t g_effectLock = PTHREAD_MUTEX_INITIALIZER;
bool g_effectWanted;
NativeEditorEffect g_effect;
}  // namespace

void frontline::editor::PlayEffect(const NativeEditorEffect& effect) {
    pthread_mutex_lock(&g_effectLock);
    g_effect = effect;
    g_effectWanted = true;
    pthread_mutex_unlock(&g_effectLock);
}

extern "C" int NativeEditorTakeEffect(NativeEditorEffect* out) {
    pthread_mutex_lock(&g_effectLock);
    const bool wanted = g_effectWanted;
    if (wanted) {
        *out = g_effect;
        g_effectWanted = false;
    }
    pthread_mutex_unlock(&g_effectLock);
    return wanted ? 1 : 0;
}

namespace {
pthread_mutex_t g_sightsLock = PTHREAD_MUTEX_INITIALIZER;
bool g_sightsWanted;
NativeEditorSights g_sights;
std::atomic<int> g_sightsFlags{0};
}  // namespace

void frontline::editor::PreviewSights(const NativeEditorSights& sights) {
    pthread_mutex_lock(&g_sightsLock);
    g_sights = sights;
    g_sightsWanted = true;
    pthread_mutex_unlock(&g_sightsLock);
}

void frontline::editor::SetSightsFlags(int flags) { g_sightsFlags.store(flags, std::memory_order_relaxed); }

extern "C" int NativeEditorTakeSights(NativeEditorSights* out) {
    pthread_mutex_lock(&g_sightsLock);
    const bool wanted = g_sightsWanted;
    if (wanted) {
        *out = g_sights;
        g_sightsWanted = false;
    }
    pthread_mutex_unlock(&g_sightsLock);
    return wanted ? 1 : 0;
}

// Only while the overlay shows: hidden, the game plays as it would.
extern "C" int NativeEditorSightsFlags(void) {
    return frontline::editor::OverlayVisible() ? g_sightsFlags.load(std::memory_order_relaxed) : 0;
}

bool frontline::editor::RestartStage(int mission, int stage, int difficulty) {
    static const char* const kDifficulties[] = {"", ":easy", ":medium", ":hard"};
    char text[32];
    std::snprintf(text, sizeof(text), "%d_%d%s", mission, stage,
                  difficulty >= 1 && difficulty <= 3 ? kDifficulties[difficulty] : "");
    return frontline::WarpToStage(text);
}

void frontline::editor::EncodeAgain(id<MTLCommandBuffer> commands, id<MTLTexture> target) {
    if (!g_built || !g_visible.load(std::memory_order_relaxed)) {
        return;
    }
    id<MTLRenderCommandEncoder> encoder = [commands renderCommandEncoderWithDescriptor:PassOver(target)];
    ImGui_ImplMetal_RenderDrawData(ImGui::GetDrawData(), commands, encoder);
    [encoder endEncoding];
}

#else  // !FRONTLINE_EDITOR

bool frontline::EditorAvailable() { return false; }
bool frontline::EditorVisible() { return false; }
void frontline::SetEditorVisible(bool) {}
void frontline::SetEditorScale(float) {}
void frontline::EditorMouseMoved(float, float) {}
void frontline::EditorMouseButton(int, bool) {}
void frontline::EditorScrolled(float, float) {}
void frontline::EditorKey(int, bool) {}
void frontline::EditorText(const char*) {}
void frontline::editor::Encode(id<MTLCommandBuffer>, id<MTLTexture>, double) {}
void frontline::editor::EncodeAgain(id<MTLCommandBuffer>, id<MTLTexture>) {}
void frontline::editor::SetPicture(double, double, double, double) {}
void frontline::os::ResetEditor() {}
extern "C" int NativeEditorFrozen(void) { return frontline::render::Frozen(); }
extern "C" int NativeEditorCamera(float[3][3], float[3]) { return 0; }
extern "C" int NativeEditorSelected(void) { return -1; }
extern "C" NativeEditorFrame* NativeEditorBeginFrame(void) { return nullptr; }
extern "C" void NativeEditorPublish(void) {}
extern "C" int NativeEditorTakeLighting(NativeLevelLighting*) { return 0; }
extern "C" int NativeEditorTakeSights(NativeEditorSights*) { return 0; }
extern "C" int NativeEditorTakeAudition(NativeEditorAudition*) { return 0; }
extern "C" int NativeEditorTakeEffect(NativeEditorEffect*) { return 0; }
extern "C" int NativeEditorSightsFlags(void) { return 0; }

#endif
