// Between the editor's core (editor.mm: ImGui, events, the game's frames)
// and its panels (editor_ui.mm). FRONTLINE_EDITOR builds only.
#pragma once

#include <string>

#include "frontline/editor.h"

namespace frontline::editor {

// Where the game's picture lies in the drawable, in ImGui's points: NDC
// (-1..1) of the game's camera maps onto it. valid: a picture was drawn.
struct PictureRect {
    float x = 0, y = 0, w = 0, h = 0;
    bool valid = false;
};

// The panels and the markers for one ImGui frame, from the game's latest
// frame (null before the first). On the display thread, between NewFrame
// and Render.
void BuildUI(const NativeEditorFrame* frame, const PictureRect& picture);

// Whether the overlay is showing (any thread).
bool OverlayVisible();

// What the panels want of the game (any thread).
bool FreezeWanted();
int SelectedRecord();  // -1 for none

// The level is starting over (a reboot): its overlay is applied now.
void ResetUI();

// Drawn frames the game published since the last reboot (any thread).
int FramesSinceReset();

// Shows `lighting` in the game now (the Level panel's live preview): the
// game thread applies it before its next drawn frame.
void PreviewLighting(const NativeLevelLighting& lighting);

// The Viewmodel panel: a sight entry for the game to use for the gun in
// hand from its next drawn frame, and the panel's NATIVE_EDITOR_SIGHTS_*
// switches (frontline/editor.h).
void PreviewSights(const NativeEditorSights& sights);
void SetSightsFlags(int flags);

// The Speech window: has the game play (or stop) one voice line at the
// listener (NativeEditorTakeAudition).
void Audition(int mission, int stage, int bank, int patch, bool stop);

// The Effects section: has the game set effects off before the camera, or stop
// (NativeEditorTakeEffect).
void PlayEffect(const NativeEditorEffect& effect);

// The Speech window's line details (editor_ui.mm): the soldiers of the open
// stage given line `id` ("" none), and giving it to the soldier selected in
// the game view (false: no soldier selected).
std::string SpeechOwners(const NativeEditorFrame* frame, const std::string& id);
bool GiveSelectedSoldier(const NativeEditorFrame* frame, const std::string& id);

// Restarts stage <mission>_<stage> at `difficulty` (1-3) with a reboot (the
// stage warp), so the game loads it with its overlay.
bool RestartStage(int mission, int stage, int difficulty);

}  // namespace frontline::editor
