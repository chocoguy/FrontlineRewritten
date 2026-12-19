// Native build only: Rewritten's iron sights, implemented in
// FrontlineRewritten's game/native/ironsights.cpp (plan and status in its
// docs/port/iron-sights-plan.md).
//
// Originally aiming (the zoom button) narrows the view to the gun's zoom
// (resource field 25) and leaves the gun drawn at the hip, the crosshair
// showing; scoped rifles and the Bazooka hide the gun behind an overlay.
// With iron sights (NativeIronSights in native/hooks.h) aiming raises the
// gun to the eye instead: a correction between the gun's resource placement
// and the eye turns it so the line from its rear sight to its front sight
// runs down the middle of the view. Standing still and leaning while aiming
// are kept as they were. Single player only.
//
// The view zooms as the gun rises, by the original zoom's magnification of
// the player's own field of view, and the crosshair gives way to the
// sights. The scoped rifles rise to the eye the same way (to the scope's
// eyepiece), and their overlay shows once they're up. A gun the table
// doesn't list, or marks as the original zoom (the Bazooka), aims as
// before.
#ifndef _NATIVE_IRONSIGHTS_H_
#define _NATIVE_IRONSIGHTS_H_

#ifdef FRONTLINE_NATIVE

class CMatrix;
class CPlayerObject;
class CPlayerWeaponObject;
struct NativeEditorSights;

// CPlayerWeaponObject::BeginUpdate, once a frame while the gun is active:
// raises or lowers it (`dt` in the game's frames).
void NativeSightUpdate(CPlayerWeaponObject* weapon, float dt);

// UpdateWeaponTransforms: `local` (the resource's offset and turn, from
// the gun to the eye) gets the sighting correction, as far as the gun is
// raised. Harmless to call more than once a frame.
void NativeSightLocal(CPlayerWeaponObject* weapon, CMatrix* local);

// How far `weapon` is raised to its sights: 0 at the hip (or when iron
// sights don't act for it), 1 on the sights.
float NativeSightRaised(const CPlayerWeaponObject* weapon);

// The muzzle flash's size (the 2D sprite and the particles), times this:
// smaller while raised, where it would hide what's aimed at.
float NativeSightFlashScale(const CPlayerWeaponObject* weapon);

// CPlayerObject::BeginUpdate, after the original picks its view's FOV:
// while the gun is raised, the view follows the raise instead, to the
// original zoom's magnification of the normal view.
void NativeAimView(CPlayerObject* player);

// CPlayerObject::Draw and CPlayerWeaponObject::Draw: whether `weapon` is
// aimed as far as its overlay (a scope) and the
// original's hiding of the gun go. `zoomed` is the original's answer;
// while a gun with an overlay is still rising, it isn't yet.
int NativeSightOverlay(const CPlayerWeaponObject* weapon, int zoomed);

// CPlayerObject::Draw: whether the crosshair shows. `zoomed` and `setting`
// are what the original shows it for (aiming, or the crosshair setting).
int NativeSightCrosshair(CPlayerObject* player, int zoomed, int setting);

// CPlayerWeaponObject::Draw: the gun's own field of view (radians), which
// otherwise narrows with the zoom; raised, it stays as at the hip.
float NativeSightWeaponFov(const CPlayerWeaponObject* weapon, float fov);

// CPlayerWeaponObject::Draw: the gun's near clipping distance. Raised, some
// guns clip more, so arm parts that reach back past the eye aren't drawn
// (the P38's sleeve).
float NativeSightWeaponNear(const CPlayerWeaponObject* weapon, float nearDist);

// CPlayerWeaponObject::Draw, after the bones are posed: with
// FRONTLINE_SIGHT_CHECK=1, logs where the drawn sights land on screen while
// fully raised. `tanX` and `tanY`: the gun projection's half-width and
// half-height tangents.
void NativeSightDrawCheck(const CPlayerWeaponObject* weapon, float tanX, float tanY);

// The level editor's Viewmodel panel (native/editor.h; developer builds):
// the sights of the gun in the player's hand, and an entry to use for that
// gun from now on (until the stage restarts; the panel sends it again).
void NativeSightsFillEditor(NativeEditorSights* out);
void NativeSightsTakeEditor(const NativeEditorSights* in);

#endif

#endif
