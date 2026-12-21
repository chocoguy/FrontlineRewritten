// Rewritten's hit markers, implemented in
// game/ui/HitMarkers.cpp. The design is in
// docs/port/regen-health-plan.md ("Hit markers").
//
// With the compass hidden (NativeShowCompass() off), its hit markers go with
// it, so these take their place: a red arc on a ring around the crosshair,
// pointing where each hit came from. The point is kept in the world, so the
// arc turns as the player turns. Hits from about the same direction share
// one arc. Single player only.
//
// Every hook does nothing unless the markers are on (Rewritten, single
// player, compass hidden).
#ifndef _NATIVE_HIT_MARKERS_H_
#define _NATIVE_HIT_MARKERS_H_

class CPlayerObject;
class CVector3;
class ISceneNode;

// CPlayerObject::HandleBulletCollision: a bullet or thrown object travelling
// along `travel` hit the player. From `shooter` where it is, else from back
// along `travel`.
void NativeHitFromTravel(CPlayerObject* player, ISceneNode* shooter, const CVector3& travel);

// CExplosion::Visit and CImpact::DamageClosestObject: a hit from `source`
// where it is, else from `point` (the blast's or the blow's centre).
void NativeHitFromPoint(CPlayerObject* player, ISceneNode* source, const CVector3& point);

// BIFunc_PlayerAddHitDirection: a script's hit from a side of the player,
// as UserInterface::AddHitDirection takes it (1 front, 2 right, 3 back,
// 4 left).
void NativeHitFromSide(CPlayerObject* player, int side);

// UserInterface::Draw, single player, while the HUD shows: draws the arcs.
void NativeHitMarkers(CPlayerObject* player);

// Once a frame while the HUD shows: ages them (UserInterface::Update).
void NativeHitMarkersUpdate(CPlayerObject* player);

#endif
