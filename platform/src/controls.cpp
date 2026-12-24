// The controls screen's rows, between the app and the game (frontline/controls.h).
// The app sets them from its own thread, whenever they change; what the game asks
// waits here until the app takes it (TakeControlRequest), once a refresh.

#include "frontline/controls.h"

#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>

#include "frontline/platform.h"

namespace {

std::mutex g_lock;
NativeControl g_controls[2][NATIVE_MAX_CONTROLS];
int g_counts[2];
bool g_ready;
std::deque<frontline::ControlRequest> g_requests;
bool g_waiting;
char g_note[NATIVE_CONTROL_NOTE];
bool g_mouseInverted;

// UTF-8 to the game's Latin-1; other characters are left out.
void ToGame(char* out, size_t size, const char* utf8) {
    size_t length = 0;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(utf8 != nullptr ? utf8 : "");
         *p != 0 && length + 1 < size;) {
        const unsigned c = *p++;
        if (c < 0x80) {
            out[length++] = (char)c;
        } else if ((c == 0xC2 || c == 0xC3) && (*p & 0xC0) == 0x80) {
            out[length++] = (char)((c & 3) << 6 | (*p++ & 0x3F));
        } else {
            while ((*p & 0xC0) == 0x80) {
                p++;
            }
        }
    }
    out[length] = 0;
}

bool IsDevice(int device) { return device == 0 || device == 1; }

void Ask(frontline::ControlRequest::Kind kind, int device = 0, int row = 0, int slot = 0, bool on = false) {
    std::lock_guard lock(g_lock);
    g_requests.push_back({kind, device, row, slot, on});
    if (kind == frontline::ControlRequest::kAsk) {
        g_waiting = true;
    }
    g_note[0] = 0;
}

}  // namespace

void frontline::SetControls(int device, const ControlText* controls, int count) {
    if (!IsDevice(device)) {
        return;
    }
    std::lock_guard lock(g_lock);
    g_ready = g_ready || count > 0;
    g_counts[device] = count < NATIVE_MAX_CONTROLS ? count : NATIVE_MAX_CONTROLS;
    for (int i = 0; i < g_counts[device]; i++) {
        NativeControl& to = g_controls[device][i];
        ToGame(to.name, sizeof(to.name), controls[i].name);
        for (int slot = 0; slot < NATIVE_CONTROL_SLOTS; slot++) {
            ToGame(to.bound[slot], sizeof(to.bound[slot]), controls[i].bound[slot]);
        }
    }
}

void frontline::SetMouseInverted(bool on) {
    std::lock_guard lock(g_lock);
    g_mouseInverted = on;
}

bool frontline::TakeControlRequest(ControlRequest* request) {
    std::lock_guard lock(g_lock);
    if (g_requests.empty()) {
        return false;
    }
    *request = g_requests.front();
    g_requests.pop_front();
    return true;
}

void frontline::ControlDone(const char* note) {
    std::lock_guard lock(g_lock);
    g_waiting = false;
    ToGame(g_note, sizeof(g_note), note);
}

extern "C" int NativeControlsReady(void) {
    std::lock_guard lock(g_lock);
    return g_ready;
}

extern "C" int NativeControls(int device, NativeControl* rows) {
    if (!IsDevice(device)) {
        return 0;
    }
    std::lock_guard lock(g_lock);
    std::memcpy(rows, g_controls[device], g_counts[device] * sizeof(NativeControl));
    return g_counts[device];
}

extern "C" void NativeControlAsk(int device, int row, int slot) {
    Ask(frontline::ControlRequest::kAsk, device, row, slot);
}

extern "C" int NativeControlWaiting(void) {
    std::lock_guard lock(g_lock);
    return g_waiting;
}

extern "C" void NativeControlCancel(void) { Ask(frontline::ControlRequest::kCancel); }

extern "C" void NativeControlClear(int device, int row, int slot) {
    Ask(frontline::ControlRequest::kClear, device, row, slot);
}

extern "C" void NativeControlReset(int device) { Ask(frontline::ControlRequest::kReset, device); }

extern "C" void NativeControlNote(char out[NATIVE_CONTROL_NOTE]) {
    std::lock_guard lock(g_lock);
    std::memcpy(out, g_note, sizeof(g_note));
}

extern "C" int NativeMouseInverted(void) {
    std::lock_guard lock(g_lock);
    return g_mouseInverted;
}

extern "C" void NativeInvertMouse(int on) {
    frontline::SetMouseInverted(on != 0);
    Ask(frontline::ControlRequest::kInvertMouse, 0, 0, 0, on != 0);
}
