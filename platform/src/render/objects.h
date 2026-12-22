// Props, characters and the weapon in hand drawn by the scene renderer
// (frontline/scene.h NativeObjects*).
//
// Their meshes are made as their files load, into blocks of GPU memory. A
// frame lists what's drawn: each thing once, with its lights and its bones as
// the view sees them, and each piece of it as one draw, whose instance number
// says which thing it's of and with which material. So draws need no state
// between them but the culling and the kind of shader.
#pragma once

namespace frontline::render {

// Rebooting, with the GPU done: every mesh is forgotten.
void ResetObjects();

}  // namespace frontline::render
