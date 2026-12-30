// The game as the Swift apps (macOS and tvOS) see it: their bridging header.
// Plain C and Objective-C, so Swift can import it.
#pragma once

#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#include <TargetConditionals.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Whether `folder` holds an extracted disc (sys/ and files/).
bool FrontlineIsDisc(const char* folder);

// The picture, for the whole run; call before FrontlineStart.
//   lines: the render's height (480 original, 720, 1080, 1440, 2160)
//   aspect: the screen's width / height for widescreen, 0 for 4:3
void FrontlineSetRenderLines(int lines);
void FrontlineSetWidescreen(float aspect);
// Anti-aliasing: samples a pixel, 1 (off) or 4 (4x MSAA).
void FrontlineSetMsaa(int samples);
// Draw distance: times the level's own far plane and fog.
void FrontlineSetDrawDistance(float times);
// Corrected lighting, and the blob shadows under
// characters.
void FrontlineSetCorrectedLighting(bool on);
void FrontlineSetBlobShadows(bool on);
// Fast smoke: heavy smoke and spray drawn at about the original resolution
// and laid over the picture, instead of at the render's.
void FrontlineSetFastSmoke(bool on);
// Texture filtering: textures drawn larger than they are read bicubically
// (sharper and smoother) instead of bilinearly, as the original.
void FrontlineSetBicubicTextures(bool on);
// Ambient occlusion: creases and the ground under things are darkened, from
// the picture's depth.
void FrontlineSetAmbientOcclusion(bool on);
// Flash lighting: gunfire and explosions light what's around them for a
// moment.
void FrontlineSetFlashLights(bool on);
// Ray tracing, on chips that do it in hardware: gunfire and explosions cast
// shadows, and water, glass and metal mirror what's around them. It has corrected
// lighting and flash lighting on.
bool FrontlineRayTracingSupported(void);
void FrontlineSetRayTracing(bool on);
// HDR: gunfire, fire, the sun and the moon are brighter than white, on a screen that
// can show it. The layer must then take RGBA16Float in extended sRGB. The headroom:
// how many times as bright as white the screen can get now, which changes while
// the game runs.
void FrontlineSetHdr(bool on);
bool FrontlineHdr(void);
void FrontlineSetHeadroom(float times);
// Realistic sky: the GPU draws each stage's sky as it loads, instead of the
// disc's painted one. On unless turned off.
void FrontlineSetRealisticSky(bool on);
// Realistic water: the GPU draws the sea and rivers, with waves, instead of
// the disc's still, tiled ones. On unless turned off.
void FrontlineSetRealisticWater(bool on);
// Realistic effects: the GPU draws muzzle flashes and explosions, instead of
// the disc's small pictures. On unless turned off.
void FrontlineSetRealisticEffects(bool on);
// Unfair AI: on Hard, enemies with perfect aim, full awareness, extreme
// aggression, rapid punches up close, twice the bullet damage, no flinching and
// three times the health; the player's comes back more slowly.
void FrontlineSetUnfairAI(bool on);
// 1999 mode: the game as on a console of 1999: its picture (320 x 224 at 4:3),
// HUD, health packs and sound. The picture's other settings don't count with it.
void FrontlineSetMode1999(bool on);
// The field of view, degrees across at 4:3 (70, the original, to 110). It
// can change while the game runs.
void FrontlineSetFieldOfView(float degrees);
// Full Auto Springfield: the Springfield fires for as long as the trigger is
// held. It can change while the game runs.
void FrontlineSetFullAutoSpringfield(bool on);
// Slam fire: the Winchester 1897 fires each time its pump closes while the
// trigger is held. It can change while the game runs.
void FrontlineSetSlamFire(bool on);
// The carrot rifle: an extra gun in every stage started from now on.
void FrontlineSetCarrotRifle(bool on);
// Mods: the catalog, by index (a key to keep the choice under, a
// title and a sentence), and which are on. The choice can change at any
// time; the game takes it as each level starts.
int FrontlineModCount(void);
const char* FrontlineModKey(int mod);
const char* FrontlineModTitle(int mod);
const char* FrontlineModSummary(int mod);
void FrontlineSetModOn(int mod, bool on);

// Starts the game, reading the extracted disc in `folder`. Call on the main
// thread; the game runs on threads of its own. False if the game image
// couldn't be loaded. After FrontlineStopGame, it starts the game again from
// a cold boot, with the settings set since (`folder` stays).
bool FrontlineStart(const char* folder);

// The app went to the background, or is active again (iOS and tvOS, which refuse the
// GPU's work from there): the game waits meanwhile. Call before the system suspends the app;
// it returns once the GPU has what it was given.
void FrontlineSetInBackground(bool away);

// Typing a name: while the game wants text, send what the keyboard types here
// (UTF-8; "\r" Return, "\b" Backspace, "\x1b" Esc) and none of the keys' actions.
bool FrontlineTextEntryActive(void);
void FrontlineTypeText(const char* utf8);

// The controls screen: each device's controls and what they're bound to, handed
// over a row at a time (Begin, then Add for each, then End) whenever they change;
// no rows for a device that isn't there. UTF-8; an unused slot is "".
enum { FrontlineDeviceKeyboard, FrontlineDeviceController };
void FrontlineBeginControls(void);
void FrontlineAddControl(const char* name, const char* first, const char* second);
void FrontlineEndControls(int device);
// Whether moving the mouse up looks down, as that screen shows it.
void FrontlineSetMouseInverted(bool on);
// What the screen asks for: take one once a refresh. After Ask, the next key or
// button goes in the slot, and FrontlineControlDone says when it did or was given
// up, with a note for the player or "".
enum {
    FrontlineControlNothing,
    FrontlineControlAsk,
    FrontlineControlCancel,
    FrontlineControlClear,
    FrontlineControlReset,
    FrontlineControlInvertMouse,
};
typedef struct {
    int kind;
    int device, row, slot;
    bool on;
} FrontlineControlRequest;
FrontlineControlRequest FrontlineTakeControlRequest(void);
void FrontlineControlDone(const char* note);

// The folder saves are kept in (made if missing). Set before FrontlineStart;
// without it, nothing is saved.
void FrontlineSetSaveFolder(const char* folder);
// The folder photo mode's pictures go in, made when there's one to save. Call before
// FrontlineStart; without it none are saved.
void FrontlineSetPhotoFolder(const char* folder);
// The folder the HD textures are kept in, used if there are any. Call before
// FrontlineStart.
void FrontlineSetHdTexturesFolder(const char* folder);

// Making the HD textures (platform/src/upscale/job.h): upscales the disc's level textures into
// `folder` on a thread of its own, going on from where it stopped before.
typedef NS_ENUM(int, FrontlineHdStage) {
    FrontlineHdStageIdle,
    FrontlineHdStageReading,  // finding what's left to do
    FrontlineHdStageWorking,
    FrontlineHdStagePaused,
    FrontlineHdStageDone,
    FrontlineHdStageFailed,
};
typedef NS_ENUM(int, FrontlineHdProblem) {
    FrontlineHdProblemNone,
    FrontlineHdProblemNoTextures,  // on the disc
    FrontlineHdProblemNoModel,
    FrontlineHdProblemNoSpace,
    FrontlineHdProblemCantWrite,
};
typedef struct {
    FrontlineHdStage stage;
    FrontlineHdProblem problem;
    long done, total;     // textures
    double secondsLeft;   // -1 until it can tell
    int64_t bytesNeeded;  // on the disk, for what's left
} FrontlineHdStatus;
void FrontlineHdStart(const char* disc, const char* folder);
// Stops, and waits for that (a fraction of a second). What's made is kept.
void FrontlineHdStop(void);
FrontlineHdStatus FrontlineHdGetStatus(void);
// What's in the folder: textures made, how many it will be (0 if not known), and its size.
typedef struct {
    long textures, total;
    int64_t bytes;
} FrontlineHdInfo;
FrontlineHdInfo FrontlineHdGetInfo(const char* folder);
// Deletes them. Stop first.
void FrontlineHdDelete(const char* folder);

// Exit Game: with it offered, the game's main menu shows "B EXIT GAME", and B
// there makes FrontlineTakeExitGameRequest true once (poll it each refresh).
// FrontlineStopGame stops the game in place for the setup screen: true once
// it has stopped, false if it didn't within a few seconds (it keeps running).
void FrontlineSetExitGameOffered(bool offered);
bool FrontlineTakeExitGameRequest(void);
bool FrontlineStopGame(void);

// Called after each change to a save: the file at `path` was written in full,
// or `removed`. It runs on a game thread and must return at once. Set before
// FrontlineStart.
void FrontlineSetSaveChangeCallback(void (*callback)(const char* path, bool removed));

// The device the game renders with; the view has to use it.
id<MTLDevice> FrontlineDevice(void);

// Draws the frame the game shows now into `drawable` and presents it. `time`
// is when it will be on screen (a display link's target presentation time,
// in CACurrentMediaTime's seconds). Call from one thread, once a refresh.
void FrontlinePresent(id<CAMetalDrawable> drawable, double time);

// How much of the drawable the picture fits in, centered: 1 (all of it) down
// to 0.5, for TVs that crop the edges (overscan). It can change at any time.
void FrontlineSetPictureSize(float share);

// A GameCube controller's state (the SDK's PADStatus): buttons, sticks in
// about -100..100 (up and right positive), and analog triggers in 0..255.
typedef struct {
    bool connected;
    uint16_t buttons;
    int8_t stickX, stickY;
    int8_t substickX, substickY;
    uint8_t triggerLeft, triggerRight;
} FrontlinePad;

// The buttons' bits (PAD_BUTTON_* and PAD_TRIGGER_*).
enum {
    FrontlineButtonLeft = 0x0001,
    FrontlineButtonRight = 0x0002,
    FrontlineButtonDown = 0x0004,
    FrontlineButtonUp = 0x0008,
    FrontlineButtonZ = 0x0010,
    FrontlineButtonR = 0x0020,
    FrontlineButtonL = 0x0040,
    FrontlineButtonA = 0x0100,
    FrontlineButtonB = 0x0200,
    FrontlineButtonX = 0x0400,
    FrontlineButtonY = 0x0800,
    FrontlineButtonStart = 0x1000,
};

// Hands the game controller `port`'s latest state (0-3).
void FrontlineSetPad(int port, FrontlinePad pad);

// Whether the game runs controller `port`'s rumble motor now.
bool FrontlineRumble(int port);

// Keyboard and mouse actions: what the player does, rather than controller
// buttons (NATIVE_ACTION_* in the game's frontline/hooks.h). The game picks the
// playing or the menu actions by what's on screen.
enum {
    FrontlineActionForward = 1u << 0,
    FrontlineActionBack = 1u << 1,
    FrontlineActionLeft = 1u << 2,
    FrontlineActionRight = 1u << 3,
    FrontlineActionWalk = 1u << 4,
    FrontlineActionJump = 1u << 5,
    FrontlineActionCrouch = 1u << 6,
    FrontlineActionAim = 1u << 7,
    FrontlineActionFire = 1u << 8,
    FrontlineActionReload = 1u << 9,
    FrontlineActionNextWeapon = 1u << 10,
    FrontlineActionPrevWeapon = 1u << 11,
    FrontlineActionMelee = 1u << 12,
    FrontlineActionUse = 1u << 13,
    FrontlineActionCenterView = 1u << 14,
    FrontlineActionHint = 1u << 15,
    FrontlineActionScores = 1u << 16,
    FrontlineActionPause = 1u << 17,
    FrontlineActionMenuUp = 1u << 18,
    FrontlineActionMenuDown = 1u << 19,
    FrontlineActionMenuLeft = 1u << 20,
    FrontlineActionMenuRight = 1u << 21,
    FrontlineActionMenuA = 1u << 22,
    FrontlineActionMenuB = 1u << 23,
    FrontlineActionMenuX = 1u << 24,
    FrontlineActionMenuY = 1u << 25,
    FrontlineActionMenuZ = 1u << 26,
    FrontlineActionMenuL = 1u << 27,
    FrontlineActionMenuR = 1u << 28,
    FrontlineActionMenuStart = 1u << 29,
    FrontlineActionGrenade = 1u << 30,  // while playing
};

// Hands the game the keyboard and mouse driving controller `port`: the
// actions held now, and the mouse movement (radians, right and up positive)
// and wheel notches (up positive) since the last call.
void FrontlineSetKeyboardMouse(int port, uint32_t actions, float lookRight, float lookUp, int wheel);
// Mouse movement as it comes (radians, right and up positive), on top of
// FrontlineSetKeyboardMouse's: the high frame rate turns the view by it at
// once.
void FrontlineAddMouseLook(int port, float lookRight, float lookUp);
// Look by touch (iOS's touch controls), as FrontlineAddMouseLook, except the
// prompts stay the controller's.
void FrontlineAddTouchLook(int port, float lookRight, float lookUp);
// One press of `actions` at the game's next look, as if keys bound to them were
// tapped. Pause does nothing unless the player is playing.
void FrontlinePressAction(int port, uint32_t actions);
// The actions controller `port`'s buttons are bound to (the controller
// bindings), held now. Prompts stay the controller's.
void FrontlineSetPadActions(int port, uint32_t actions);

// Whether controller 1's player is playing (in a level, not paused, no menu
// up): the mouse looks around then.
bool FrontlineIsPlaying(void);
// Whether they look through a scope, which the D-pad's up and down zoom in and out.
bool FrontlineIsScopeUp(void);
// Whether they're flying a camera of their own (photo mode, or the live one): the mouse
// looks around then too, and a controller's buttons are the menus'.
bool FrontlineIsFlyingCamera(void);
// Whether it's the live one: the game goes on meanwhile.
bool FrontlineIsLiveCamera(void);
// Turns the live one on or off (the Mac app's F5). It does nothing in menus, paused, or
// while the player's dying. Any thread.
void FrontlineToggleLiveCamera(void);

// The keys prompts and menu icons name (NATIVE_LABEL_* in frontline/hooks.h).
enum {
    FrontlineLabelUse,
    FrontlineLabelCrouch,
    FrontlineLabelAim,
    FrontlineLabelPause,
    FrontlineLabelHint,
    FrontlineLabelScopeZoom,
    FrontlineLabelMenuA,
    FrontlineLabelMenuB,
    FrontlineLabelMenuX,
    FrontlineLabelMenuY,
    FrontlineLabelForward,
    FrontlineLabelLeft,
    FrontlineLabelBack,
    FrontlineLabelRight,
    FrontlineLabelJump,
    FrontlineLabelWalk,
    FrontlineLabelReload,
    FrontlineLabelFire,
};

// Tells the game what the key for `label` is called ("F", "Right Mouse
// Button"). Call before FrontlineStart.
void FrontlineSetKeyLabel(int label, const char* text);

// The level editor's overlay (development builds only: FRONTLINE_EDITOR, on
// the Mac). FrontlineEditorAvailable is false in other builds, and the rest
// then do nothing. While the overlay shows, the keyboard and mouse go to it
// instead of the game. Any thread.
//   scale: the view's backing scale factor (pixels per point)
//   mouse: points from the view's top left; buttons 0 left, 1 right, 2 middle;
//          scroll in lines (up and left positive)
//   keys: NSEvent.keyCode; text: the characters a key press typed
bool FrontlineEditorAvailable(void);
bool FrontlineEditorVisible(void);
void FrontlineSetEditorVisible(bool visible);
void FrontlineSetEditorScale(float scale);
void FrontlineEditorMouseMoved(float x, float y);
void FrontlineEditorMouseButton(int button, bool down);
void FrontlineEditorScrolled(float dx, float dy);
void FrontlineEditorKey(int keyCode, bool down);
void FrontlineEditorText(const char* utf8);

#if TARGET_OS_OSX
// The quick save: keeps this moment of the level being played, or goes back to
// the one kept (the Mac app's F3 and F4). Any thread.
void FrontlineQuickSave(void);
void FrontlineQuickLoad(void);
#endif

// Rewritten's texture replacements: whether a folder of them was found, and
// turning them off and on live to compare with the originals (the Mac app's
// F2). Any thread.
bool FrontlineTextureReplacementsAvailable(void);
bool FrontlineTextureReplacementsOn(void);
void FrontlineSetTextureReplacementsOn(bool on);

#ifdef __cplusplus
}
#endif
