// The Level window's Water section (ROADMAP GR10): the stage's water in
// content/levels/water.json (water_file.h), changed as it's drawn. On the
// display thread. FRONTLINE_EDITOR builds only.
#pragma once

#include "frontline/editor.h"

namespace frontline::editor {

void WaterControls(const NativeEditorFrame* frame);

}  // namespace frontline::editor
