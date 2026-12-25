// The scene for rays to be traced through (RayView.cpp).
#ifndef _GAME_RAYVIEW_H_
#define _GAME_RAYVIEW_H_

class CFog;
class CRenderList;
class CScene;
class CScreen;

// Hands it to the renderer, if it's wanted. Before the frame's own view is drawn,
// whose lists it must find empty.
void NativeDrawRayView(CScene& scene, CScreen& screen, CRenderList& list, CFog& fog);

#endif
