// The level editor's overlay, for the display (render/display.mm). Developer only:
// built with FRONTLINE_EDITOR (macOS dev builds); otherwise these do nothing.
// The app's side is in frontline/platform.h (SetEditorVisible and the input).
#pragma once

#import <Metal/Metal.h>

namespace frontline::editor {

// Builds the overlay's frame for `time` (seconds, the display's clock) and
// draws it over `target`, when the overlay is showing. On the display thread.
void Encode(id<MTLCommandBuffer> commands, id<MTLTexture> target, double time);

// Where the game's picture went in the drawable, in pixels (display.mm's
// Encode; all zero for none): the editor's markers map onto it.
void SetPicture(double x, double y, double w, double h);

// Draws the last frame Encode built again, over another target of the same
// pixel format and size (the display dump's). On the display thread.
void EncodeAgain(id<MTLCommandBuffer> commands, id<MTLTexture> target);

}  // namespace frontline::editor
