// FRONTLINE_RENDER_TRACE=1: the order the game's render bins link in, and the
// GX state each draws with, for the scene renderer (ROADMAP E2), which has to
// say outright what a bin takes from whatever drew before it.
//   [bins] order: CSkyBoxRenderBin, CCPTMatBin, CMSHMatBin, ...
//   [bins] CPropertyParticleSystem: 1234 draws in 600 frames with fog 0 ...
// Each order is printed when it's first seen, and the states every 600 frames.
#pragma once

namespace frontline::gx {

extern bool g_traceBins;

// A draw is made with the GX state of the moment. (Call when g_traceBins.)
void TraceDraw();

// GXDrawDone.
void TraceFrame();

}  // namespace frontline::gx
