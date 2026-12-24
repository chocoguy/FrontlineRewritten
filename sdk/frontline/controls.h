// The controls and what they're bound to, for the controls screen
// (game/ui/ControlsScreen.cpp). The bindings are the app's (the Mac's Settings
// window has them too): it hands over what's on each row, and does what the screen
// asks. Implemented in platform/src/controls.cpp.
#ifndef _NATIVE_CONTROLS_H_
#define _NATIVE_CONTROLS_H_

#ifdef __cplusplus
extern "C" {
#endif

enum { NATIVE_CONTROL_SLOTS = 2, NATIVE_CONTROL_NAME = 32, NATIVE_CONTROL_NOTE = 96, NATIVE_MAX_CONTROLS = 24 };

// A control, in the game's Latin-1. An unused slot is "".
typedef struct {
    char name[NATIVE_CONTROL_NAME];
    char bound[NATIVE_CONTROL_SLOTS][NATIVE_CONTROL_NAME];
} NativeControl;

// Whether the app has any: without them the disc's controller screens stay, and
// the layouts they pick. The same from the app's start.
int NativeControlsReady(void);
// The rows for a device (NATIVE_DEVICE_*), copied to `rows` (NATIVE_MAX_CONTROLS of
// them). 0: there's no such device now.
int NativeControls(int device, NativeControl* rows);

// The next key or button pressed goes in a slot. It's NativeControlWaiting until
// then, or until it's given up.
void NativeControlAsk(int device, int row, int slot);
int NativeControlWaiting(void);
void NativeControlCancel(void);
void NativeControlClear(int device, int row, int slot);
void NativeControlReset(int device);
// What the last change took from another control ("F moved from Action."), or "".
void NativeControlNote(char out[NATIVE_CONTROL_NOTE]);

// Whether moving the mouse up looks down. (The sticks' is the game's own option.)
int NativeMouseInverted(void);
void NativeInvertMouse(int on);

#ifdef __cplusplus
}
#endif

#endif
