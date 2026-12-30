// The native platform layer: what replaces the GameCube system libraries.
#pragma once

#include <cstdint>

#include "dolphin/pad.h"
#include "frontline/address.h"

namespace frontline {

// Default arena size: about 10x the GameCube's 24 MB of main RAM, since
// native structs are bigger (docs/architecture/0001-pointers-and-memory.md).
constexpr uint32_t kDefaultArenaSize = 256u << 20;

// Reserves the arena (once) and returns its usable start. Every game heap
// lives in it; OSGetArenaLo/Hi report its bounds.
void* ArenaInit(uint32_t size = kDefaultArenaSize);
void* ArenaLo();
void* ArenaHi();

// Loads the game image (game/FrontlineGame.so) at `path`. Its static
// initializers run here, on the calling thread, which is the console's default
// thread until StartGame. Returns the game's main(), or null (with the reason
// printed).
using GameMain = int (*)();
GameMain LoadGame(const char* path);

// Runs the game's main() on the console's default thread (a game thread at
// priority 16) and returns; the calling thread (the app's main thread) never
// runs game code (docs/architecture/0002-threads-interrupts-and-time.md).
// After StopGame, it starts the stopped game again instead (`gameMain` is
// the same), as a cold boot.
void StartGame(int (*gameMain)());

// The extracted disc: the folder holding sys/ and files/. Without it, DVDInit
// falls back to the FRONTLINE_DISC environment variable.
void SetDiscRoot(const char* folder);

// The frame buffer the video output shows now (updated at each retrace), and
// the one flushed to show at the next. Times are when retraces were due, in
// seconds on CACurrentMediaTime's clock.
struct DisplayedFrame {
    uint32_t xfb;  // 32-bit address of the frame buffer (0: none yet)
    bool black;    // VISetBlack
    uint32_t retrace;  // the latest retrace
    uint16_t width, height;  // frame buffer size (VIConfigure)
    // The retrace that latched the frame shown: the game missed the ones
    // since, if any.
    uint32_t latchRetrace;
    double latchTime;
    // Flushed since (VIFlush), to show at the next retrace (0: none).
    uint32_t nextXfb;
    bool nextBlack;
    double nextLatchTime;
};

// A retrace's length: NTSC's 1001/60000 s.
constexpr double kRetraceSeconds = 1001.0 / 60000.0;
DisplayedFrame GetDisplayedFrame();

// The displayed frame as rendered (RGBA8, width x height), for tools; false if
// there's none yet. Pass null `rgba` for the size.
bool ReadDisplayedFrame(uint8_t* rgba, uint32_t* width, uint32_t* height);

// For runs without a window (headless): shows the game, from now on, as a
// screen refreshing `rate` times a second would, into a picture nobody sees.
// FRONTLINE_PERF and FRONTLINE_DISPLAY_DUMP report on it as on a window's.
void StartOffscreenDisplay(double rate);

// The app went to the background, or came back (iOS and tvOS, which refuse the GPU's
// work from there): the game waits before it gives any (render/commit.h). Returns once the GPU has
// what it was given before, so the app may be suspended then. Any thread.
void SetInBackground(bool away);

// Saves (frontline/save.h): the folder they're kept in (made if missing); null
// or empty keeps none. Set before the game starts. FRONTLINE_SAVES overrides it.
void SetSaveFolder(const char* folder);

// The folder photo mode's pictures go in (platform/src/photo.mm); null or empty: none
// are saved. Set before the game starts. FRONTLINE_PHOTOS overrides it.
void SetPhotoFolder(const char* folder);

// Called after each change to a save: the file at `path` was written in full,
// or `removed`. On the game's thread, so it must return at once (the tvOS app
// backs the saves up in its user defaults).
using SaveChangeCallback = void (*)(const char* path, bool removed);
void SetSaveChangeCallback(SaveChangeCallback callback);

// The picture, for the whole run (set before the game starts;
// FRONTLINE_RESOLUTION=<lines>, FRONTLINE_WIDESCREEN=<w>:<h>,
// FRONTLINE_MSAA=<samples> and FRONTLINE_DRAW_DISTANCE=<times> override them).
//   lines: the render's height on a 480-line screen: 480 (the original), 720,
//     1080, 1440, 2160
//   aspect: the screen's width / height for widescreen, 0 for 4:3
//   MSAA: samples a pixel, 1 (off) or 4
//   draw distance: times the level's own (its far plane and fog), 1 to 4
//   corrected lighting: true directional lights instead of the original's
//     (which light characters from the camera)
//   blob shadows: the shadow under characters the game was designed with,
//     which the GameCube version leaves out
//   fast smoke: heavy smoke and spray are drawn into a buffer about the
//     console's size and laid over the picture (render/effects.mm),
//     instead of at the render's resolution; on unless set.
//     FRONTLINE_FAST_SMOKE=0|1 overrides it.
//   bicubic textures: textures drawn larger than they are get a sharper,
//     smoother filter than the original's bilinear (scene_shader.cpp
//     SampleBicubic); on unless set. FRONTLINE_TEXTURE_FILTER=
//     bilinear|bicubic overrides it.
//   ambient occlusion: creases and the ground under things are darkened,
//     from the picture's depth (render/effects.mm); off unless set.
//     FRONTLINE_AO=0|1 overrides it.
//   flash lights: gunfire and explosions light what's around them for a
//     moment (game/render/FlashLights.cpp); off unless set.
//     FRONTLINE_FLASH_LIGHTS=0|1 overrides it.
//   ray tracing: the scene is kept for the GPU to trace rays through
//     (platform/src/render/rays.h), on chips that do it in hardware; off unless
//     set. It has corrected lighting and flash lights on. FRONTLINE_RAYS=0|1
//     overrides it.
//   HDR: gunfire, fire, the sun and the moon are brighter than white, on a
//     screen that can show it (platform/src/render/hdr.h); off unless set, which
//     the Mac app does for such a screen. FRONTLINE_HDR=0|1 overrides it.
//   realistic sky: the stage's sky is drawn by the GPU as it loads
//     (platform/src/render/sky.h), for the stages content/levels/sky.json has;
//     on unless turned off. FRONTLINE_SKY=original|realistic overrides it.
//   realistic water: the stage's sea or river is drawn by the GPU
//     (platform/src/render/water.h), for the stages content/levels/water.json
//     has; on unless turned off. FRONTLINE_WATER=original|realistic overrides it.
//   realistic effects: muzzle flashes and explosions are drawn by the GPU, not
//     from the disc's pictures, those content/levels/effects.json has
//     (platform/src/render/effect_looks.h); on unless turned off.
//     FRONTLINE_EFFECTS=original|realistic overrides it.
//   Unfair AI: Hard's enemies aim perfectly, sense everything, press the
//     attack, hit twice as hard, don't flinch and take a third of the damage
//     (game/ai/enhanced/), and health comes back more slowly
//   time of day: by day or by night, where a stage has that version (its
//     content/levels/<m>_<s>.night.json or .day.json). The player picks it in
//     the menus (game/ui/TimeScreen.h); this one is for stages started without
//     them, and the level editor changes it while the game runs.
//     FRONTLINE_TIME_OF_DAY=original|day|night sets it.
//   1999 mode: the game as a console of 1999 would have shown it
//     (docs/architecture/0024-1999-mode.md): 320 x 224 at 4:3 in 15-bit color,
//     corners on whole pixels, textures that are small, unfiltered and bend. The
//     picture's other settings, replacement textures and the grade are off with it. The
//     sound is that console's too (src/sound/crunch.h), and always stereo.
//     FRONTLINE_1999=0|1 sets it.
// The picture is always color graded (content/levels/grade.json; D-Day keeps
// the original's gray; FRONTLINE_GRADE=split grades only the right half,
// =alternate only every other second of FRONTLINE_PERF's).
void SetRenderLines(int lines);
void SetWidescreen(float aspect);
void SetMsaa(int samples);
void SetDrawDistance(float times);
void SetCorrectedLighting(bool on);
void SetBlobShadows(bool on);
void SetFastSmoke(bool on);
void SetBicubicTextures(bool on);
void SetAmbientOcclusion(bool on);
void SetFlashLights(bool on);
void SetRayTracing(bool on);
void SetHdr(bool on);
void SetRealisticSky(bool on);
void SetRealisticWater(bool on);
void SetRealisticEffects(bool on);
void SetUnfairAI(bool on);
void SetMode1999(bool on);
enum { kTimeOfDayOriginal = 0, kTimeOfDayNight = 1, kTimeOfDayDay = 2 };  // as NATIVE_TIME_*
void SetTimeOfDay(int time);
int TimeOfDay();

// The field of view, in degrees across at 4:3 (the original is 70), from
// kMinFieldOfView to kMaxFieldOfView. Unlike the settings above it can
// change while the game runs (FRONTLINE_FOV=<degrees> overrides it).
constexpr float kMinFieldOfView = 70.0f;
constexpr float kMaxFieldOfView = 110.0f;
void SetFieldOfView(float degrees);

// Full Auto Springfield: the player's Springfield fires for as long as the
// trigger is held. It can change while the game runs (FRONTLINE_FULL_AUTO=0|1
// overrides it).
void SetFullAutoSpringfield(bool on);

// Slam fire (GPM7): the player's Winchester 1897 fires each time its pump
// closes while the trigger is held. It can change while the game runs
// (FRONTLINE_SLAM_FIRE=0|1 overrides it).
void SetSlamFire(bool on);

// The carrot rifle (GPM8): an extra gun in every stage. It counts from the next
// stage's start (FRONTLINE_CARROT_RIFLE=0|1 overrides it).
void SetCarrotRifle(bool on);

// Mods (frontline/mods.h, platform/src/mods.cpp): the catalog, by NATIVE_MOD_*
// (a key the app keeps the choice under, a title and a sentence), and which
// are on. The choice can change at any time; the game takes it as each level
// starts (FRONTLINE_MODS=<key>,<key> overrides it).
int ModCount();
const char* ModKey(int mod);
const char* ModTitle(int mod);
const char* ModSummary(int mod);
void SetModOn(int mod, bool on);

// Whether this run is in 1999 mode. What it goes without is off by the functions
// below, whatever was chosen.
bool Mode1999();

// Whether heavy smoke goes to the particle buffer.
bool FastSmoke();

// Whether magnified textures are filtered bicubically.
bool BicubicTextures();

// Whether ambient occlusion is on for this run.
bool AmbientOcclusion();

// Whether this GPU traces rays in hardware (M3 and later), and whether that's on
// for this run.
bool RayTracingSupported();
bool RayTracing();

// Whether the picture may be brighter than white.
bool Hdr();

// Whether stages get the sky the GPU draws.
bool RealisticSky();

// Whether stages get the water the GPU draws.
bool RealisticWater();

// Whether flashes and explosions are the GPU's.
bool RealisticEffects();

// Samples a pixel the renderer draws with.
int MsaaSamples();

// How many times the original resolution the renderer draws at.
float RenderScale();

// Sound: whether the DSP's mix plays on the default output device. On unless
// turned off before the game starts (headless turns it off).
void SetAudioOutput(bool enabled);

// Controllers: the app's latest input for a port (err PAD_ERR_NO_CONTROLLER
// when nothing is connected), and the rumble the game asks for.
void SetPadState(int port, const PADStatus& status);
uint32_t GetPadMotor(int port);

// The keyboard and mouse driving a port, as game actions (NATIVE_ACTION_* in
// frontline/hooks.h): what's held now, and the mouse movement (radians, right
// and up positive) and wheel notches (up positive) since the last call.
void SetKeyboardMouse(int port, uint32_t held, float lookRight, float lookUp, int wheel);
// More mouse movement since the last take, as it comes.
void AddMouseLook(int port, float lookRight, float lookUp);
// Look by touch (iOS), the same as AddMouseLook's, but the prompts stay the
// controller's: the touch controls' buttons stand in for its buttons.
void AddTouchLook(int port, float lookRight, float lookUp);
// One press of `action` at the game's next take, as if a key bound to it was
// tapped (the app pauses the game this way when it goes to the background).
void PressAction(int port, uint32_t action);
// Game actions a controller's buttons are bound to (the app's controller
// bindings), held now. They add to the keyboard's, but count as the
// controller being used, so the on-screen controls stay the controller's.
void SetPadActions(int port, uint32_t held);

// Typing a name: whether the game wants text now, when the app sends what the
// keyboard types here (UTF-8; "\r" Return, "\b" Backspace, "\x1b" Esc) and
// none of its keys' actions.
bool TextEntryActive();
void TypeText(const char* utf8);

// The controls screen (frontline/controls.h): the app hands over each device's
// controls (NATIVE_DEVICE_*) whenever they change, UTF-8, and none for a device that
// isn't there. It takes what the screen asks once a refresh, and says when what it
// was asked to wait for (kAsk) came or was given up, with a note for the player or "".
struct ControlText {
    const char* name;
    const char* bound[2];
};
struct ControlRequest {
    enum Kind { kAsk, kCancel, kClear, kReset, kInvertMouse } kind;
    int device, row, slot;
    bool on;
};
void SetControls(int device, const ControlText* controls, int count);
void SetMouseInverted(bool on);
bool TakeControlRequest(ControlRequest* request);
void ControlDone(const char* note);

// What the keys bound to an action are called (NATIVE_LABEL_* in
// frontline/hooks.h), for the on-screen controls. Set before the game starts.
void SetKeyLabel(int label, const char* text);

// Whether controller 1's player is playing now (in a level, not paused, past
// the intro screens), when the mouse looks around rather than the menus
// being up.
bool IsPlaying();
// Whether they look through a scope, which the D-pad's up and down zoom in and out.
bool IsScopeUp();
// Whether they're flying a camera of their own (photo mode, or the live one): the mouse
// looks around then too, and a controller's buttons are the menus'.
bool IsFlyingCamera();
// Whether it's the live one: the game goes on meanwhile.
bool IsLiveCamera();
// Turns the live one on or off, at the game's next frame (the Mac app's F5). It does
// nothing in menus, paused, or while the player's dying. Any thread.
void ToggleLiveCamera();

// Exit Game, back to the app's setup screen. With it offered, the main menu
// shows "B EXIT GAME", and B there makes TakeExitGameRequest true once. The
// app asks the player, and StopGame stops the game in place: it waits for the
// game to halt (true), or gives up after a few seconds with the game still
// running (false). StartGame then starts it again, from a cold boot, with
// the settings set since.
void SetExitGameOffered(bool offered);

// Stage warp, for development (platform/src/warp.cpp): reboots the game in
// place, from wherever it is, straight into a stage, skipping the intro
// movies and the menus. `stage` is "<mission>_<stage>[:easy|medium|hard]",
// named by its disc folder (DATA/6/6_1 is D-Day's first stage). The reboot
// happens at the game's next input update; false if `stage` doesn't parse.
// FRONTLINE_WARP=<same> warps the run's first boot.
bool WarpToStage(const char* stage);

// The level editor's overlay, for development (platform/src/editor/): Dear
// ImGui over the picture. EditorAvailable is false unless the build has
// FRONTLINE_EDITOR (macOS dev builds), and then the rest do nothing. While the
// overlay shows, the app sends the keyboard and mouse here instead of to the
// game. Any thread; events are queued for the display thread's next frame.
//   scale: the view's pixels per point (its backing scale factor)
//   mouse: in points from the view's top left; buttons 0 left, 1 right, 2 middle
//   keys: macOS virtual key codes (NSEvent.keyCode); text: what a key typed
// FRONTLINE_EDITOR_SHOW=1 shows the overlay from the start.
bool EditorAvailable();
bool EditorVisible();
void SetEditorVisible(bool visible);
void SetEditorScale(float pixelsPerPoint);
void EditorMouseMoved(float x, float y);
void EditorMouseButton(int button, bool down);
void EditorScrolled(float dx, float dy);
void EditorKey(int macKeyCode, bool down);
void EditorText(const char* utf8);
// The quick save (the Mac app's F3 and F4): asks the level being played to keep
// this moment, or to go back to the one kept. The game does it at its next
// frame, if it can. Nothing in the menus. Any thread.
void QuickSave();
void QuickLoad();

// Rewritten's texture replacements (platform/src/render/replace.mm): the HD
// textures the launcher made (platform/src/upscale/job.h), and PNGs in the
// texture dump's layout, that stand in for the disc's textures, matched by
// content. Available when any were found (in SetHdTexturesFolder's folder,
// FRONTLINE_TEXTURES, the source tree's build/textures_made and textures_up in
// editor builds, or the app's textures/ resources); on by default, and turned off and on live (the Mac app's F2) to
// compare with the originals. Any thread.
bool TextureReplacementsAvailable();
bool TextureReplacementsOn();
void SetTextureReplacementsOn(bool on);
// The folder the HD textures are kept in; null or empty: none are used. Set
// before the game starts. FRONTLINE_HD_TEXTURES overrides it.
void SetHdTexturesFolder(const char* folder);
bool TakeExitGameRequest();
bool StopGame();
// Whether StopGame stopped the game, and it hasn't been started again.
bool GameStopped();

}  // namespace frontline
