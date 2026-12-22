// Which renderer draws what, while the scene renderer (ROADMAP E2,
// docs/port/renderer-plan.md) replaces the GX path part by part. For
// development, from the environment:
// - FRONTLINE_RENDER=old: the GX path draws everything (with the native meshes
//   it takes over, platform/src/mesh/).
// - =scene (the default): the scene draws the parts it has, the GX path the rest.
// - =verify: both draw, the GX path into the EFB (shown) and the scene into a
//   second one, and each frame copy compares the two (compare.h).
// - =alternate: old and scene by turns, 5 s each, to compare their cost on one
//   frozen scene ("[scene]" lines say which).
// FRONTLINE_FREEZE_AT=<seconds> stops the game from then on (it's still
// drawn): with `alternate`, both sides draw the same moment, and with
// FRONTLINE_DISPLAY_DUMP their pictures can be compared, with what `verify`
// leaves out (the particle buffer, ambient occlusion, the color grade).
// FRONTLINE_SCENE_PARTS=world,props,... has the scene draw only those of its parts.
#pragma once

#include <cstdint>

#include "frontline/scene.h"

namespace frontline::render {

// FRONTLINE_RENDER=verify.
bool Verifying();

// Who draws `part` (NATIVE_PART_*) this frame. Both under verify.
bool SceneDraws(int part);
bool OldDraws(int part);

// A new frame, counted from the first: `alternate` changes sides between frames.
void FrameStarts(uint32_t frame);

// Whether FRONTLINE_FREEZE_AT has stopped the game.
bool Frozen();

// FRONTLINE_VERIFY_NUDGE=<steps> with verify: what rounding alone does to the
// picture. Each draw but the level's is moved by that many float steps of its
// distance from the camera in the second picture, about what working out its
// matrices in another order changes (0: no nudge). With "w" after the number,
// steps of the world's coordinates: what working in world space would do,
// which pulls the parts of the weapon in hand apart (renderer-plan.md).
float VerifyNudge();
bool VerifyNudgeInWorld();

}  // namespace frontline::render
