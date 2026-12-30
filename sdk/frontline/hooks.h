// What the platform layer provides to the shared game
// code. Implemented in platform/.
#ifndef _NATIVE_HOOKS_H_
#define _NATIVE_HOOKS_H_

#ifdef __cplusplus
extern "C" {
#endif

// True on a game thread holding the baton (docs/architecture/0002): only those
// may touch the game's heaps.
int NativeOnGameThread(void);

// Frees game-heap memory released from another thread, at the next safe
// point on a game thread.
void NativeFreeLater(void* p);

// SPIN_WAIT() in types.h: sleeps until an interrupt is raised, then delivers
// it. The baton stays with the caller, as the CPU would on the console.
void NativeSpinWait(void);

// Stage warp, for development (platform/src/warp.cpp): true once per boot
// when a stage should start straight away, skipping the intro movies and the
// menus. `mission` and `stage` are the shell's numbers (the disc folder
// DATA/<mission>/<mission>_<stage>); `difficulty` is 1 easy, 2 medium, 3 hard,
// or 0 to keep the shell's.
int NativeWarpStage(int* mission, int* stage, int* difficulty);
// Whether the stage being played was warped to, until the menus start one
// (NativeWarpOver): what's done in it isn't the campaign's.
int NativeWarped(void);
void NativeWarpOver(void);

// Seconds of the level played, told each frame: FRONTLINE_INPUT_CLOCK=level times the
// scripted input by it (platform/src/pad.cpp), as FRONTLINE_PLACE's places are.
void NativeLevelClock(float seconds);

// A saved level loads as it was made: with its mods (1 << NATIVE_MOD_*) and at
// its time of day, instead of the app's, until the next reboot.
void NativeHoldLevel(unsigned int mods, int time);

// Day and night (ROADMAP ME7). A stage is as the disc has it, or relit for the
// other time of day where content/levels has that (platform/src/overlay.h).
enum { NATIVE_TIME_ORIGINAL = 0, NATIVE_TIME_NIGHT = 1, NATIVE_TIME_DAY = 2 };
// The time stages play at. One they're at anyway, or have no version for, is
// the disc's own.
int NativeTimeOfDay(void);
// What the player picked for the stage about to load (NATIVE_TIME_*), until the
// next reboot; -1 for nothing.
void NativeChooseTime(int time);
// The other time the stage can be played at: NATIVE_TIME_NIGHT for one that's by
// day on the disc, NATIVE_TIME_DAY for one by night, or NATIVE_TIME_ORIGINAL if
// it has no other version.
int NativeOtherTime(int mission, int stage);
// The stage's stamp at the time it plays at, or NULL for the disc's.
const char* NativeTimeStamp(int mission, int stage);

// The width of the picture the game renders in a level, in the console's
// pixels: 640 (4:3), or wider for widescreen (a multiple of 16: 720 for
// 16:10, 800 for 16:9), its 448 lines filling the screen's height. Its 2D
// stays a 640 x 448 screen in the middle.
int NativeRenderWidth(void);

// The draw distance: times the level's own, for its far plane and fog alike
// (so the fog looks the same, only farther out).
float NativeDrawDistance(void);

// Corrected lighting: true
// directional lights for characters and props, where the original's light
// them from the camera.
int NativeCorrectedLighting(void);
// Blob shadows: the shadow under characters the game was designed with,
// which the GameCube version leaves out.
int NativeBlobShadows(void);
// Flash lighting: gunfire and explosions light what's around them for a
// moment (native/lighting.h).
int NativeFlashLights(void);
// Ray tracing: those lights cast shadows, so it matters what they're inside of.
int NativeRayTracing(void);

// 1999 mode, from the setup screen: the game as a console of 1999 would have
// shown it (docs/architecture/0024-1999-mode.md). The same all run.
int NativeMode1999(void);

// Unfair AI, from the setup screen: Hard's enemies get the "unfair" profile
// (native/ai.h).
int NativeUnfairAI(void);

// Full Auto Springfield, from the app's Settings: the player's Springfield
// fires for as long as the trigger is held, at an automatic's rate
// (native/weapons.h). It can change at any time (FRONTLINE_FULL_AUTO=0|1).
int NativeFullAutoSpringfield(void);

// Slam fire (GPM7), from the app's Settings or the O key on the Mac: held,
// the player's Winchester 1897 fires each time its pump closes, about twice
// as fast (weapons/RewrittenWeapons.h). It can change at any time
// (FRONTLINE_SLAM_FIRE=0|1).
int NativeSlamFire(void);

// The carrot rifle (GPM8): whether a stage that starts now has it, beside its own
// guns (weapons/NewGuns.h; FRONTLINE_CARROT_RIFLE=0|1).
int NativeCarrotRifle(void);

// Enemy grenades (GP13): every enemy carries grenades and throws them often,
// blasts are wider, and live grenades nearby are marked
// (native/enemy_grenades.h). Parked for now: always 0. The game keeps it out
// of multiplayer too.
int NativeEnemyGrenades(void);

// Single player always has iron sights (native/ironsights.h), regenerating
// health (native/health.h), the squad AI (game/native/ai/squad.cpp) and the
// Rewritten weapons (native/weapons.h); multiplayer keeps the original's.

// A folder for files the game can rebuild (the squad AI's sight caches), made
// if missing: the app's Caches folder, or FRONTLINE_NAV_CACHE when that names
// a folder.
const char* NativeCacheFolder(void);

// The normal (unzoomed) view's half-angle in degrees: half the field of view
// from the app's Settings (the original is 70 degrees across at 4:3), which
// can change at any time (FRONTLINE_FOV=<degrees across>).
float NativeBaseFov(void);

// Keyboard and mouse: what the player does, as game actions rather than
// GameCube buttons, so the bindings don't depend on the controller layout
// picked in the game's options. CInputManager turns them into input events.
enum {
    // Playing (in a level, not paused).
    NATIVE_ACTION_FORWARD = 1 << 0,
    NATIVE_ACTION_BACK = 1 << 1,
    NATIVE_ACTION_LEFT = 1 << 2,
    NATIVE_ACTION_RIGHT = 1 << 3,
    NATIVE_ACTION_WALK = 1 << 4,  // half speed, as a stick pushed halfway
    NATIVE_ACTION_JUMP = 1 << 5,
    NATIVE_ACTION_CROUCH = 1 << 6,
    NATIVE_ACTION_AIM = 1 << 7,
    NATIVE_ACTION_FIRE = 1 << 8,
    NATIVE_ACTION_RELOAD = 1 << 9,
    NATIVE_ACTION_NEXT_WEAPON = 1 << 10,
    NATIVE_ACTION_PREV_WEAPON = 1 << 11,
    NATIVE_ACTION_MELEE = 1 << 12,
    NATIVE_ACTION_USE = 1 << 13,
    NATIVE_ACTION_CENTER_VIEW = 1 << 14,
    NATIVE_ACTION_HINT = 1 << 15,
    NATIVE_ACTION_SCORES = 1 << 16,  // multiplayer frag counts
    NATIVE_ACTION_PAUSE = 1 << 17,
    // Menus (the shell, the pause menu, prompts): the console's buttons.
    NATIVE_ACTION_MENU_UP = 1 << 18,
    NATIVE_ACTION_MENU_DOWN = 1 << 19,
    NATIVE_ACTION_MENU_LEFT = 1 << 20,
    NATIVE_ACTION_MENU_RIGHT = 1 << 21,
    NATIVE_ACTION_MENU_A = 1 << 22,
    NATIVE_ACTION_MENU_B = 1 << 23,
    NATIVE_ACTION_MENU_X = 1 << 24,
    NATIVE_ACTION_MENU_Y = 1 << 25,
    NATIVE_ACTION_MENU_Z = 1 << 26,
    NATIVE_ACTION_MENU_L = 1 << 27,
    NATIVE_ACTION_MENU_R = 1 << 28,
    NATIVE_ACTION_MENU_START = 1 << 29,
    // Playing: held and let go, throws a grenade (weapons/Slots.h). (The last bit there is:
    // pad.cpp's scripts use the top one.)
    NATIVE_ACTION_GRENADE = 1 << 30,
};

typedef struct {
    unsigned int held;     // NATIVE_ACTION_* bits held now
    unsigned int pressed;  // pressed since the last take, even if already let go
    float lookRight;       // mouse movement since the last take, in radians
    float lookUp;
    int wheel;  // scroll wheel notches since the last take, up positive
} NativeInput;

// Takes the keyboard and mouse input for controller `port` since the last
// take (once per frame, from CInputManager::Update). `now` tells the app what it's
// for: the mouse looks around while playing and while a camera of the player's flies
// (ui/FreeCamera.h), so it can capture the pointer.
enum { NATIVE_INPUT_MENUS, NATIVE_INPUT_PLAYING, NATIVE_INPUT_CAMERA, NATIVE_INPUT_LIVE_CAMERA };
void NativeTakeInput(int port, int now, NativeInput* input);

// Whether the player on controller `port` looks through a scope that zooms with the
// D-pad (once a frame while they play): the touch controls show its buttons then.
void NativeScopeUp(int port, int up);

// Whether the player can have such a camera: on the Mac only, for now.
int NativeFreeCameraOffered(void);
// Whether the app asked for the live one, on or off, since the last time (F5).
int NativeTakeFreeCameraAsked(void);

// On-screen controls (prompts and menu button icons) show the keyboard's
// keys or the controller's own text and icons, by which was used last.
enum {
    NATIVE_DEVICE_KEYBOARD,
    NATIVE_DEVICE_CONTROLLER,
};
int NativePromptDevice(void);

// Counts changes of NativePromptDevice, so callers redo work only then.
unsigned int NativePromptDeviceChanges(void);

// What the keyboard and mouse bind to the actions prompts name, as players
// read it: "F", "Right Mouse Button", "Esc".
enum {
    NATIVE_LABEL_USE,
    NATIVE_LABEL_CROUCH,
    NATIVE_LABEL_AIM,
    NATIVE_LABEL_PAUSE,
    NATIVE_LABEL_HINT,
    NATIVE_LABEL_SCOPE_ZOOM,
    NATIVE_LABEL_MENU_A,
    NATIVE_LABEL_MENU_B,
    NATIVE_LABEL_MENU_X,
    NATIVE_LABEL_MENU_Y,
    NATIVE_LABEL_FORWARD,
    NATIVE_LABEL_LEFT,
    NATIVE_LABEL_BACK,
    NATIVE_LABEL_RIGHT,
    NATIVE_LABEL_JUMP,
    NATIVE_LABEL_WALK,
    NATIVE_LABEL_RELOAD,
    NATIVE_LABEL_FIRE,
    NATIVE_NUM_LABELS,
};
const char* NativeKeyLabel(int label);

// Typing a name (the Save screen): while it's on, the app sends the keyboard's
// text here instead of the keys' actions. NativeTakeTyped hands over what was
// typed since (Latin-1; '\r' Return, '\b' Backspace, 0x1B Esc) and returns its
// length. Turning it on forgets what was typed before.
void NativeTextEntry(int on);
int NativeTakeTyped(char* out, int size);

// The keyboard's version of a message that names a controller button
// ("Press ACTION to Open Door" -> "Press F to Open Door"): writes it to `out`
// (at most `size` - 1 characters) and returns 1, or returns 0 if `text`
// names no button.
int NativeKeyboardPrompt(const char* text, char* out, int size);

// Exit Game, back to the app's setup screen: whether the app offers it, and
// the game saying each frame whether its main menu is up, where B asks for it
// (game/native/exit_game.cpp draws the hint).
int NativeExitGameOffered(void);
void NativeAtExitMenu(int yes);

// Menu button icons for the keyboard, in place of the controller's.
enum {
    NATIVE_ICON_KEY,         // a key with a label on it
    NATIVE_ICON_ARROW_KEYS,  // the four arrow keys, dim, in a plus (the D-pad)
    NATIVE_ICON_ARROW_UP,    // one arrow key, lit (laid over the plus)
    NATIVE_ICON_ARROW_DOWN,
    NATIVE_ICON_ARROW_LEFT,
    NATIVE_ICON_ARROW_RIGHT,
};

// Draws `icon` (with `label` for a key) into `rgba`: width x height pixels,
// rows from the top, alpha not premultiplied.
void NativeRenderKeyIcon(int icon, const char* label, int width, int height, unsigned char* rgba);

// Rewritten's text overrides (content/text, platform/src/text.mm), in the
// game's Latin-1. NativeTextReload reads the files again (as a message table
// loads) and returns one past the highest message number strings.json sets,
// or 0: the table grows to it. NativeTextString is message `index`'s
// replacement, or NULL to keep it. NativeTextSubtitle is a subtitle line's
// replacement on stage `mission`_`stage` (the disc folder's numbers), or NULL;
// "" hides it.
int NativeTextReload(void);
const char* NativeTextString(int index);
const char* NativeTextSubtitle(int mission, int stage, const char* text);
// The stage's briefing (content/text/briefings.json): what page `page` (from 0) has
// as its title `part` (from 0), or as its text: NATIVE_BRIEFING_TEXT. In it, '\n'
// starts a paragraph. NULL past the last page, and for a title there isn't.
enum { NATIVE_BRIEFING_TEXT = 3 };
const char* NativeTextBriefing(int mission, int stage, int page, int part);
// FRONTLINE_TEXT_TRACE=1 logs message `index` replaced (`original` NULL for
// a new one).
void NativeTextTraceString(int index, const char* original, const char* text);

#ifdef __cplusplus
}
#endif

#endif
