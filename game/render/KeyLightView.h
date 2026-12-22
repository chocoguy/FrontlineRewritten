// The scene as the level's key light sees it (KeyLightView.cpp).
#ifndef _GAME_KEYLIGHTVIEW_H_
#define _GAME_KEYLIGHTVIEW_H_

class CFog;
class CRenderList;
class CScene;
class CScreen;

// Draws it, if the renderer wants it. Before the frame's own view is drawn,
// whose lists it must find empty.
void NativeDrawKeyLightView(CScene& scene, CScreen& screen, CRenderList& list, CFog& fog);

#endif
