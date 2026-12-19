// Native build only: Rewritten's corrected lighting on the game's side,
// implemented in FrontlineRewritten's game/native/render/scene_lights.cpp.
// Does nothing unless NativeCorrectedLighting().
#ifndef _NATIVE_LIGHTING_H_
#define _NATIVE_LIGHTING_H_

#ifdef FRONTLINE_NATIVE

class CMatrix;
struct CLightDrawList;

// CScene::Draw, once its lights are gathered: hands them to the renderer in
// the camera's eye space (native/render.h NativeSceneLights).
void NativeGatherSceneLights(const CLightDrawList* lights, const CMatrix& worldToCamera);

// Rewritten's flash lighting (NativeFlashLights), implemented in
// FrontlineRewritten's game/native/render/flash_lights.cpp: a short-lived
// point light where a gun fires (CWeapon::FireBullet: the muzzle and the
// shot's direction) and where something explodes (CExplosion). They are the
// game's own animated lights (CLight::CreateFlash), so the world, props and
// characters take them as they take a level's.
class CVector3;
void NativeMuzzleFlashLight(const CVector3& muzzle, const CVector3& dir, bool player);
void NativeExplosionLight(const CVector3& center, float radius);

#endif  // FRONTLINE_NATIVE
#endif  // _NATIVE_LIGHTING_H_
