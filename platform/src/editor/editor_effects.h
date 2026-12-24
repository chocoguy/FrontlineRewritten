// The Level window's Effects section (ROADMAP GR11): the muzzle flashes and
// explosions in content/levels/effects.json (effects_file.h), changed as they're
// drawn, and set off before the camera. On the display thread. FRONTLINE_EDITOR
// builds only.
#pragma once

#include "frontline/editor.h"

namespace frontline::editor {

void EffectsControls(const NativeEditorFrame* frame);

}  // namespace frontline::editor
