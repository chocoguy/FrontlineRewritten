// The Level window's Ammo crates section (ROADMAP GPM9): the stage's crates in
// content/levels/guns.json, moved as one looks at them. On the display thread.
// FRONTLINE_EDITOR builds only.
#pragma once

#include "frontline/editor.h"

namespace frontline::editor {

void CrateControls(const NativeEditorFrame* frame, void (*fly)(const float from[3], const float at[3]));

}  // namespace frontline::editor
