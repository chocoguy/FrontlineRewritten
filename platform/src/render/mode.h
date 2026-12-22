// FRONTLINE_FREEZE_AT=<seconds> stops the game from then on, though it's still
// drawn: for looking at one moment, and for comparing two ways of drawing it
// (with FRONTLINE_DISPLAY_DUMP and a switch that alternates).
#pragma once

namespace frontline::render {

// Whether it has stopped the game.
bool Frozen();

}  // namespace frontline::render
