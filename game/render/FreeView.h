// Drawing the scene from somewhere else than the game's camera, for one frame.
//
// Whichever camera the scene draws with (the player's, or a cutscene's) is moved
// there for the draw and put back exactly afterwards, so the game never sees it
// moved. The level editor's free camera uses it (editor/EditorView.cpp), and the
// player's (ui/FreeCamera.h). Around the single player's g_scene.Draw only.
#ifndef _GAME_FREEVIEW_H_
#define _GAME_FREEVIEW_H_

class CCamera;

namespace freeview {

// Moves `camera` to `position`, looking along `rows` (right, front and up in the
// world), until End. `halfWidth` and `halfHeight` are its lens, as half angles in
// radians at 4:3 (CCamera::SetPerspective); 0 keeps the camera's own.
void Begin(CCamera* camera, const float rows[3][3], const float position[3], float halfWidth = 0.0f,
           float halfHeight = 0.0f);
// Whether a camera is moved now.
bool Active();
// Puts it back. Does nothing if none is moved.
void End();

}  // namespace freeview

#endif
