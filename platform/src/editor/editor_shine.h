// The Level window's Reflections section (ROADMAP GR1): what glass and metal mirror
// with ray tracing, content/levels/shine.json (shine_file.h), changed as it's drawn.
// On the display thread. FRONTLINE_EDITOR builds only.
#pragma once

#include "editor/editor_internal.h"
#include "frontline/editor.h"

namespace frontline::editor {

void ShineControls(const NativeEditorFrame* frame, const PictureRect& picture);

// Whether clicks in the picture pick a surface now, and do nothing else.
bool PickingShine();

}  // namespace frontline::editor
