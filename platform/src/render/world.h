// The level drawn by the scene renderer (frontline/scene.h NativeWorld*), and
// the blob shadows, which are pieces of it again (NativeShadow*).
//
// A compartment is one mesh, made as it loads: its strips one after another,
// each vertex with its chunk's number. A frame lists the visible chunks'
// triangles, in the order the game draws them, as one run of indices. What a
// chunk is drawn with is looked up by its number, so a draw ends only where
// the culling or whether it's lit changes.
#pragma once

namespace frontline::render {

// Rebooting, with the GPU done: every mesh is forgotten.
void ResetWorld();

}  // namespace frontline::render
