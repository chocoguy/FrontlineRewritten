// Props, characters and the weapon in hand drawn by the scene renderer
// (frontline/scene.h NativeObjects*).
//
// Their meshes are made as their files load, into blocks of GPU memory. A
// frame lists what's drawn: each thing once, with its lights and its bones as
// the view sees them, and each piece of it as one draw, whose instance number
// says which thing it's of and with which material. So draws need no state
// between them but the culling and the kind of shader.
#pragma once

#include "outputs.h"

namespace frontline::render {

// The motion (outputs.h) of what this frame drew solid, once it's all there:
// draws each thing that moved, by where it and its bones were in the last frame.
void DrawMotion(const MotionPass& pass);
// The frame is over: it's the last one now.
void ThingsAreLast();
// There was no last frame.
void ForgetThings();

// The stickers' meshes and pictures go (frontline/stickers.h): the next level
// makes its own.
void ForgetStickers();

// Going back in time (os/rewind.cpp): from now on a mesh that's replaced stays,
// with its number, until the reboot, since the game may come to know it again.
void KeepReplacedMeshes();

// Rebooting, with the GPU done: every mesh is forgotten.
void ResetObjects();

}  // namespace frontline::render
