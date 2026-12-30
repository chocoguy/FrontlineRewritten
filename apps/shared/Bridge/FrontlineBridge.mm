// The Swift apps' calls into the game and the platform layer.

#include "FrontlineBridge.h"

#include <sys/stat.h>

#include <cstdio>
#include <string>
#include <vector>

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "frontline/display.h"
#include "frontline/platform.h"
#include "frontline/hooks.h"
#undef BOOL
#include "upscale/job.h"
#include "upscale/pack.h"

namespace {

bool IsFolder(const char* folder, const char* sub) {
    char path[4096];
    std::snprintf(path, sizeof(path), "%s/%s", folder, sub);
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

}  // namespace

bool FrontlineIsDisc(const char* folder) { return IsFolder(folder, "sys") && IsFolder(folder, "files"); }

void FrontlineSetRenderLines(int lines) { frontline::SetRenderLines(lines); }
void FrontlineSetWidescreen(float aspect) { frontline::SetWidescreen(aspect); }
void FrontlineSetMsaa(int samples) { frontline::SetMsaa(samples); }
void FrontlineSetDrawDistance(float times) { frontline::SetDrawDistance(times); }
void FrontlineSetCorrectedLighting(bool on) { frontline::SetCorrectedLighting(on); }
void FrontlineSetBlobShadows(bool on) { frontline::SetBlobShadows(on); }
void FrontlineSetFastSmoke(bool on) { frontline::SetFastSmoke(on); }
void FrontlineSetBicubicTextures(bool on) { frontline::SetBicubicTextures(on); }
void FrontlineSetAmbientOcclusion(bool on) { frontline::SetAmbientOcclusion(on); }
void FrontlineSetFlashLights(bool on) { frontline::SetFlashLights(on); }
bool FrontlineRayTracingSupported(void) { return frontline::RayTracingSupported(); }
void FrontlineSetRayTracing(bool on) { frontline::SetRayTracing(on); }
void FrontlineSetHdr(bool on) { frontline::SetHdr(on); }
bool FrontlineHdr(void) { return frontline::Hdr(); }
void FrontlineSetHeadroom(float times) { frontline::SetHeadroom(times); }
void FrontlineSetRealisticSky(bool on) { frontline::SetRealisticSky(on); }
void FrontlineSetRealisticWater(bool on) { frontline::SetRealisticWater(on); }
void FrontlineSetRealisticEffects(bool on) { frontline::SetRealisticEffects(on); }
void FrontlineSetUnfairAI(bool on) { frontline::SetUnfairAI(on); }
void FrontlineSetMode1999(bool on) { frontline::SetMode1999(on); }
void FrontlineSetFieldOfView(float degrees) { frontline::SetFieldOfView(degrees); }
void FrontlineSetFullAutoSpringfield(bool on) { frontline::SetFullAutoSpringfield(on); }
void FrontlineSetSlamFire(bool on) { frontline::SetSlamFire(on); }
void FrontlineSetCarrotRifle(bool on) { frontline::SetCarrotRifle(on); }
int FrontlineModCount(void) { return frontline::ModCount(); }
const char* FrontlineModKey(int mod) { return frontline::ModKey(mod); }
const char* FrontlineModTitle(int mod) { return frontline::ModTitle(mod); }
const char* FrontlineModSummary(int mod) { return frontline::ModSummary(mod); }
void FrontlineSetModOn(int mod, bool on) { frontline::SetModOn(mod, on); }

bool FrontlineStart(const char* folder) {
    static frontline::GameMain s_gameMain;
    if (frontline::GameStopped()) {
        frontline::StartGame(s_gameMain);  // again, after Exit Game
        return true;
    }
    frontline::SetDiscRoot(folder);
    // The game image in the app's Frameworks folder, else where the build made it.
    NSString* bundled = [NSBundle.mainBundle.privateFrameworksPath stringByAppendingPathComponent:@"FrontlineGame.so"];
    const char* image = [NSFileManager.defaultManager fileExistsAtPath:bundled] ? bundled.fileSystemRepresentation
                                                                               : FRONTLINE_GAME_IMAGE;
    frontline::GameMain gameMain = frontline::LoadGame(image);
    if (gameMain == nullptr) {
        return false;
    }
    s_gameMain = gameMain;
    frontline::StartGame(gameMain);
    return true;
}

void FrontlineSetInBackground(bool away) { frontline::SetInBackground(away); }

bool FrontlineTextEntryActive(void) { return frontline::TextEntryActive(); }

void FrontlineTypeText(const char* utf8) { frontline::TypeText(utf8); }

namespace {
struct ControlStrings {
    std::string name, first, second;
};
std::vector<ControlStrings> g_controlRows;  // (the main thread's)
}  // namespace

void FrontlineBeginControls(void) { g_controlRows.clear(); }

void FrontlineAddControl(const char* name, const char* first, const char* second) {
    g_controlRows.push_back({name, first, second});
}

void FrontlineEndControls(int device) {
    std::vector<frontline::ControlText> rows;
    for (const ControlStrings& row : g_controlRows) {
        rows.push_back({row.name.c_str(), {row.first.c_str(), row.second.c_str()}});
    }
    frontline::SetControls(device, rows.data(), (int)rows.size());
}

void FrontlineSetMouseInverted(bool on) { frontline::SetMouseInverted(on); }

FrontlineControlRequest FrontlineTakeControlRequest(void) {
    frontline::ControlRequest request;
    if (!frontline::TakeControlRequest(&request)) {
        return {FrontlineControlNothing, 0, 0, 0, false};
    }
    // (The kinds are in the platform's order.)
    return {FrontlineControlAsk + (int)request.kind, request.device, request.row, request.slot, request.on};
}

void FrontlineControlDone(const char* note) { frontline::ControlDone(note); }

void FrontlineSetSaveFolder(const char* folder) { frontline::SetSaveFolder(folder); }

void FrontlineSetPhotoFolder(const char* folder) { frontline::SetPhotoFolder(folder); }

void FrontlineSetHdTexturesFolder(const char* folder) { frontline::SetHdTexturesFolder(folder); }

void FrontlineHdStart(const char* disc, const char* folder) { frontline::upscale::StartUpscaling(disc, folder); }

void FrontlineHdStop(void) { frontline::upscale::StopUpscaling(); }

FrontlineHdStatus FrontlineHdGetStatus(void) {
    const frontline::upscale::Status s = frontline::upscale::UpscalingStatus();
    // (The stages and the problems are in the platform's order.)
    return {(FrontlineHdStage)s.stage, (FrontlineHdProblem)s.problem, (long)s.done, (long)s.total, s.secondsLeft,
            (int64_t)s.bytesNeeded};
}

FrontlineHdInfo FrontlineHdGetInfo(const char* folder) {
    const frontline::upscale::PackInfo info = frontline::upscale::InfoOf(folder, frontline::upscale::kRecipe);
    return {(long)info.textures, (long)info.total, (int64_t)info.bytes};
}

void FrontlineHdDelete(const char* folder) { frontline::upscale::DeletePack(folder); }

void FrontlineSetExitGameOffered(bool offered) { frontline::SetExitGameOffered(offered); }

bool FrontlineTakeExitGameRequest(void) { return frontline::TakeExitGameRequest(); }

bool FrontlineStopGame(void) { return frontline::StopGame(); }

void FrontlineSetSaveChangeCallback(void (*callback)(const char* path, bool removed)) {
    frontline::SetSaveChangeCallback(callback);
}

id<MTLDevice> FrontlineDevice(void) { return frontline::MetalDevice(); }

void FrontlinePresent(id<CAMetalDrawable> drawable, double time) { frontline::Present(drawable, time); }

void FrontlineSetPictureSize(float share) { frontline::SetPictureSize(share); }

void FrontlineSetPad(int port, FrontlinePad pad) {
    PADStatus status = {};
    status.button = pad.buttons;
    status.stickX = pad.stickX;
    status.stickY = pad.stickY;
    status.substickX = pad.substickX;
    status.substickY = pad.substickY;
    status.triggerLeft = pad.triggerLeft;
    status.triggerRight = pad.triggerRight;
    // 4-bit analog A and B, as the game reads them (CGCDevice scales by 0x11).
    status.analogA = (pad.buttons & FrontlineButtonA) != 0 ? 0x0F : 0;
    status.analogB = (pad.buttons & FrontlineButtonB) != 0 ? 0x0F : 0;
    status.err = pad.connected ? PAD_ERR_NONE : PAD_ERR_NO_CONTROLLER;
    frontline::SetPadState(port, status);
}

bool FrontlineRumble(int port) { return frontline::GetPadMotor(port) == PAD_MOTOR_RUMBLE; }

// The action bits are the game's.
constexpr uint32_t kActionBits[][2] = {
    {FrontlineActionForward, NATIVE_ACTION_FORWARD},
    {FrontlineActionBack, NATIVE_ACTION_BACK},
    {FrontlineActionLeft, NATIVE_ACTION_LEFT},
    {FrontlineActionRight, NATIVE_ACTION_RIGHT},
    {FrontlineActionWalk, NATIVE_ACTION_WALK},
    {FrontlineActionJump, NATIVE_ACTION_JUMP},
    {FrontlineActionCrouch, NATIVE_ACTION_CROUCH},
    {FrontlineActionAim, NATIVE_ACTION_AIM},
    {FrontlineActionFire, NATIVE_ACTION_FIRE},
    {FrontlineActionReload, NATIVE_ACTION_RELOAD},
    {FrontlineActionNextWeapon, NATIVE_ACTION_NEXT_WEAPON},
    {FrontlineActionPrevWeapon, NATIVE_ACTION_PREV_WEAPON},
    {FrontlineActionMelee, NATIVE_ACTION_MELEE},
    {FrontlineActionUse, NATIVE_ACTION_USE},
    {FrontlineActionCenterView, NATIVE_ACTION_CENTER_VIEW},
    {FrontlineActionHint, NATIVE_ACTION_HINT},
    {FrontlineActionScores, NATIVE_ACTION_SCORES},
    {FrontlineActionPause, NATIVE_ACTION_PAUSE},
    {FrontlineActionMenuUp, NATIVE_ACTION_MENU_UP},
    {FrontlineActionMenuDown, NATIVE_ACTION_MENU_DOWN},
    {FrontlineActionMenuLeft, NATIVE_ACTION_MENU_LEFT},
    {FrontlineActionMenuRight, NATIVE_ACTION_MENU_RIGHT},
    {FrontlineActionMenuA, NATIVE_ACTION_MENU_A},
    {FrontlineActionMenuB, NATIVE_ACTION_MENU_B},
    {FrontlineActionMenuX, NATIVE_ACTION_MENU_X},
    {FrontlineActionMenuY, NATIVE_ACTION_MENU_Y},
    {FrontlineActionMenuZ, NATIVE_ACTION_MENU_Z},
    {FrontlineActionMenuL, NATIVE_ACTION_MENU_L},
    {FrontlineActionMenuR, NATIVE_ACTION_MENU_R},
    {FrontlineActionMenuStart, NATIVE_ACTION_MENU_START},
};
constexpr bool SameActionBits() {
    for (const auto& bits : kActionBits) {
        if (bits[0] != bits[1]) {
            return false;
        }
    }
    return true;
}
static_assert(SameActionBits());
static_assert(FrontlineLabelUse == NATIVE_LABEL_USE && FrontlineLabelMenuY == NATIVE_LABEL_MENU_Y &&
              FrontlineLabelFire + 1 == NATIVE_NUM_LABELS);

void FrontlineSetKeyboardMouse(int port, uint32_t actions, float lookRight, float lookUp, int wheel) {
    frontline::SetKeyboardMouse(port, actions, lookRight, lookUp, wheel);
}

void FrontlineAddMouseLook(int port, float lookRight, float lookUp) { frontline::AddMouseLook(port, lookRight, lookUp); }

void FrontlineAddTouchLook(int port, float lookRight, float lookUp) { frontline::AddTouchLook(port, lookRight, lookUp); }

void FrontlinePressAction(int port, uint32_t actions) { frontline::PressAction(port, actions); }

void FrontlineSetPadActions(int port, uint32_t actions) { frontline::SetPadActions(port, actions); }

bool FrontlineIsPlaying(void) { return frontline::IsPlaying(); }
bool FrontlineIsScopeUp(void) { return frontline::IsScopeUp(); }
bool FrontlineIsFlyingCamera(void) { return frontline::IsFlyingCamera(); }
bool FrontlineIsLiveCamera(void) { return frontline::IsLiveCamera(); }
void FrontlineToggleLiveCamera(void) { frontline::ToggleLiveCamera(); }

void FrontlineSetKeyLabel(int label, const char* text) { frontline::SetKeyLabel(label, text); }

bool FrontlineEditorAvailable(void) { return frontline::EditorAvailable(); }
bool FrontlineEditorVisible(void) { return frontline::EditorVisible(); }
void FrontlineSetEditorVisible(bool visible) { frontline::SetEditorVisible(visible); }
void FrontlineSetEditorScale(float scale) { frontline::SetEditorScale(scale); }
void FrontlineEditorMouseMoved(float x, float y) { frontline::EditorMouseMoved(x, y); }
void FrontlineEditorMouseButton(int button, bool down) { frontline::EditorMouseButton(button, down); }
void FrontlineEditorScrolled(float dx, float dy) { frontline::EditorScrolled(dx, dy); }
void FrontlineEditorKey(int keyCode, bool down) { frontline::EditorKey(keyCode, down); }
void FrontlineEditorText(const char* utf8) { frontline::EditorText(utf8); }

#if TARGET_OS_OSX
void FrontlineQuickSave(void) { frontline::QuickSave(); }
void FrontlineQuickLoad(void) { frontline::QuickLoad(); }
#endif
bool FrontlineTextureReplacementsAvailable(void) { return frontline::TextureReplacementsAvailable(); }
bool FrontlineTextureReplacementsOn(void) { return frontline::TextureReplacementsOn(); }
void FrontlineSetTextureReplacementsOn(bool on) { frontline::SetTextureReplacementsOn(on); }
