// Dark marks where shells burst on the ground (docs/port/dday-plan.md, D4),
// implemented in game/render/ScorchMarks.cpp.
//
// A mark is drawn as a blob shadow is (render/BlobShadows.h): the pieces of the
// level under it once more, darkened, so it follows the ground exactly and
// changes nothing but the picture. It stays until the level ends or its place
// is needed. The marks are in the game's memory, so quick saves bring them back.
#ifndef _GAME_SCORCHMARKS_H_
#define _GAME_SCORCHMARKS_H_

class CDrawContext;
class CVector3;

namespace scorch {

// The level restarts or ends: there are none.
void Reset();
// A blast at `center`: marks the ground right under it, if there is any.
void Add(const CVector3& center, float radius);
// CWorldObject::DrawShadows: queues the marks in view.
void Draw(CDrawContext& ctx);
// NativeBlobShadowLink, between NativeShadowsBegin and End: draws mark `i`.
void Link(int i);

}  // namespace scorch

#endif
