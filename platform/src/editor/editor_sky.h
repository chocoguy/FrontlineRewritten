// The Level window's Sky section (ROADMAP GR9): the stage's sky in
// content/levels/sky.json (sky_file.h), drawn anew by the GPU as it's changed.
// On the display thread. FRONTLINE_EDITOR builds only.
#pragma once

#include "frontline/editor.h"

namespace frontline::editor {

void SkyControls(const NativeEditorFrame* frame);

}  // namespace frontline::editor
