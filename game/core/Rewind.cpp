#include "core/Rewind.h"

#include <stdio.h>
#include <string.h>

#include "ai/enhanced/EnhancedAI.h"
#include "core/GameLoop.h"
#include "core/Main.h"
#include "ui/FreeCamera.h"
#include "ui/ControllerConfig.h"
#include "player/InputManager.h"
#include "player/PlayerObject.h"
#include "player/RegenHealth.h"
#include "render/FadeIn.h"
#include "render/Fader.h"
#include "script/BuiltIns.h"
#include "script/ScriptEvents.h"
#include "script/ScriptGameObject.h"
#include "script/ScriptObject.h"
#include "script/ScriptTypes.h"
#include "ui/Pause.h"
#include "ui/ShellMenu.h"
#include "world/Scene.h"
#include "frontline/editor.h"
#include "frontline/rewind.h"
#include <dolphin/vi.h>

namespace rewinding {
namespace {

// The options are the player's, not the moment's: ones changed since the save
// stay changed. Kept on the stack, which isn't put back.
struct Options {
    u8 effects;
    s8 music, output;
    u8 invertLook, crosshair, rumble, cookGrenades, flags, layout;
    char buttons[sizeof(g_Shell.m_customButtons)];
};
const u8 kOptionFlags = SHELL_SUBTITLES;

void Read(Options& o) {
    memset(&o, 0, sizeof(o));
    o.effects = g_Shell.field_0x28;
    o.music = g_Shell.m_musicVolume;
    o.output = g_Shell.m_soundMode;
    o.invertLook = g_Shell.m_invertLook;
    o.crosshair = g_Shell.m_crosshair;
    o.rumble = g_Shell.m_rumble;
    o.cookGrenades = g_Shell.m_cookGrenades;
    o.flags = g_Shell.field_0x218 & kOptionFlags;
    o.layout = g_Shell.m_controllerSetting;
    memcpy(o.buttons, g_Shell.m_customButtons, sizeof(o.buttons));
}

void Keep(const Options& o) {
    Options then;
    Read(then);
    if (memcmp(&then, &o, sizeof(o)) == 0) {
        return;
    }
    g_Shell.field_0x28 = o.effects;
    g_Shell.m_musicVolume = o.music;
    g_Shell.m_soundMode = o.output;
    g_Shell.m_invertLook = o.invertLook;
    g_Shell.m_crosshair = o.crosshair;
    g_Shell.m_rumble = o.rumble;
    g_Shell.m_cookGrenades = o.cookGrenades;
    g_Shell.field_0x218 = (g_Shell.field_0x218 & ~kOptionFlags) | o.flags;
    g_Shell.m_controllerSetting = o.layout;
    memcpy(g_Shell.m_customButtons, o.buttons, sizeof(o.buttons));
    if (then.effects != o.effects || then.music != o.music || then.output != o.output) {
        g_Shell.ResetAudio();
    }
    g_Shell.InitControllerFromOptions();
    g_ControllerConfig.SetupButtonsForGame();
}

bool GoBack(int slot) {
    Options options;
    NativeDeathTauntsSaid taunts;
    Read(options);
    NativeDeathTauntsKeep(taunts);
    if (!NativeRewindLoad(slot)) {
        return false;
    }
    Keep(options);
    NativeDeathTauntsPutBack(taunts, g_Shell.Get_currentMission());
    return true;
}

bool CanSave() {
    CPlayerObject* player = g_scene.GetPlayer(0);
    return player != NULL && !player->m_dead && player->m_deathTime <= 0.0f &&
           !(g_uiGameState & GAMESTATE_LEVEL_DONE) && !g_Pause.bIsGamePaused() && !NativeEditorFrozen() &&
           !freecamera::On();
}

// What's been asked for and couldn't be done yet: a frame may have to pass.
int s_asked;

// Checkpoints. In 60ths of a second, as the game's frames are.
const float kSettle = 2.0f * 60.0f;    // after the last one asked for: some come together, and the last ends the stage
const float kCalm = 3.0f * 60.0f;      // since he was hurt
const float kPatience = 20.0f * 60.0f;  // how long to wait for calm
const float kOpening = 5.0f * 60.0f;   // of a stage: its scripts set themselves up, and there's nothing to lose
bool s_wanted;
float s_sinceAsked, s_waited;
float s_played, s_sinceHurt;
int s_health;

int Health(CPlayerObject* player) {
    BSObject* script = player->m_pScriptObject;
    int* data = script != NULL && script->m_gameObject != NULL ? (int*)script->m_gameObject->GetScriptData() : NULL;
    return data != NULL ? data[0] : 0;
}

// Somewhere he may not live to land, or about to be blown up.
bool InTheAir(CPlayerObject* player) {
    return !player->m_onGround && !player->m_climbing && !player->m_attached && !player->m_onPath && !player->m_onMG &&
           !player->m_mounting;
}
bool HoldsGrenade(CPlayerObject* player) { return player->m_cookTime >= 0.0f || player->m_grenadeHoldTime >= 0.0f; }

void Checkpoints(float dt) {
    CPlayerObject* player = g_scene.GetPlayer(0);
    // (While he's being filmed it waits: he may be anywhere in the fight.)
    if (g_Pause.bIsGamePaused() || NativeEditorFrozen() || freecamera::On() || player == NULL) {
        return;
    }
    const int health = Health(player);
    s_played += dt;
    s_sinceHurt = health < s_health ? 0.0f : s_sinceHurt + dt;
    s_health = health;
    if (!s_wanted) {
        return;
    }
    if (!CanSave() || health <= 0) {
        s_wanted = false;  // too late: he's dying, or the stage is over
        return;
    }
    s_sinceAsked += dt;
    s_waited += dt;
    if (s_sinceAsked < kSettle || InTheAir(player) || HoldsGrenade(player)) {
        return;
    }
    // Not in the middle of a scene, if it isn't a long one: he'd see it again each time.
    if (s_waited < kPatience && (s_sinceHurt < kCalm || player->m_ui.m_letterbox)) {
        return;
    }
    s_wanted = false;  // (nor in the copy)
    if (NativeRewindSave(NATIVE_REWIND_CHECKPOINT)) {
        DisplayHintText("Checkpoint reached");
    } else {
        s_wanted = true;
    }
}

// FRONTLINE_REWIND's. His script has to do the dying, or the level doesn't end.
void Kill(CPlayerObject* player) {
    BS_STRUCT_HitByBulletInfo_struct* hit =
        (BS_STRUCT_HitByBulletInfo_struct*)BSEventGetEventMemoryBlock(sizeof(BS_STRUCT_HitByBulletInfo_struct));
    memset(hit, 0, sizeof(*hit));
    hit->m_damage = 1000;
    hit->m_bulletType = 5;
    BSObjectTriggerEvent(player->m_pScriptObject, 0x2B, hit, NULL, false);
}

void CompleteObjective() {
    for (int i = 0; i < 100; i++) {
        if (theObjectiveList.m_entries[i].m_text != NULL && !theObjectiveList.m_entries[i].m_done) {
            SetObjectiveStatus(i + 1, true);
            return;
        }
    }
    fprintf(stderr, "[rewind] no objective is open; only the checkpoint is asked for\n");
    checkpoint::Ask();
}

}  // namespace

void Point(float dt) {
    NativeRewindPoint();
    const int asked = NativeRewindTakeAsked();
    if (g_bInMultiplayerMode) {
        return;
    }
    if ((asked & NATIVE_REWIND_ASKED_DEATH) && CanSave()) {
        Kill(g_scene.GetPlayer(0));
    }
    if (asked & NATIVE_REWIND_ASKED_OBJECTIVE) {
        CompleteObjective();
    }
    s_asked |= asked & (NATIVE_REWIND_ASKED_SAVE | NATIVE_REWIND_ASKED_LOAD);
    if (s_asked & NATIVE_REWIND_ASKED_SAVE) {
        // (If both came at once, only this. In the copy nothing waits to be done.)
        s_asked = 0;
        if (CanSave()) {
            if (NativeRewindSave(NATIVE_REWIND_QUICK)) {
                DisplayHintText("Quick saved");
            } else {
                s_asked = NATIVE_REWIND_ASKED_SAVE;
            }
        } else {
            freecamera::Say("No quick save while filming");
        }
    } else if (s_asked & NATIVE_REWIND_ASKED_LOAD) {
        if (!NativeRewindHas(NATIVE_REWIND_QUICK)) {
            s_asked = 0;
            DisplayHintText("No quick save");
        } else if (GoBack(NATIVE_REWIND_QUICK)) {
            DisplayHintText("Quick loaded");
            return;  // (this frame's checkpoint would be another moment's)
        }
    }
    Checkpoints(dt);
}

bool ToCheckpoint() {
    if (g_bInMultiplayerMode || !NativeRewindHas(NATIVE_REWIND_CHECKPOINT)) {
        s_wanted = false;
        s_played = 0.0f;  // the stage starts over
        return false;
    }
    // (A disc read may be under way.)
    for (int tries = 0; !GoBack(NATIVE_REWIND_CHECKPOINT); tries++) {
        if (tries == 60) {
            return false;
        }
        VIWaitForRetrace();
    }
    NativeHealthAtCheckpoint(g_scene.GetPlayer(0));
    CFader::SetControl(&g_FadeIn);
    return true;
}

}  // namespace rewinding

void checkpoint::Ask() {
    using namespace rewinding;
    if (g_bInMultiplayerMode || s_played < kOpening) {
        return;
    }
    if (!s_wanted) {
        s_waited = 0.0f;
    }
    s_wanted = true;
    s_sinceAsked = 0.0f;
}
