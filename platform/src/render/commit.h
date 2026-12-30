// Handing the GPU its work. iOS and tvOS refuse it from an app in the background
// (the command buffer fails, and what it was to make is missing: a sky, a sheet of
// smoke), so all of the game's goes through here, and waits while the app is there
// (frontline::SetInBackground).
//
// FRONTLINE_BACKGROUND=<from>:<seconds>[,...] (development) is away then, in seconds
// from the first work, as an app would be.
#pragma once

#ifdef __OBJC__
#import <Metal/Metal.h>

namespace frontline::render {

// Commits `commands`, once the app isn't in the background. On the game's thread its
// interrupts go on meanwhile. Not on the app's main thread, which is told when it's back.
void CommitWork(id<MTLCommandBuffer> commands);
// Commits it, or false if the app is in the background: for the display, which any
// thread may run and which can do without.
bool TryCommitWork(id<MTLCommandBuffer> commands);

}  // namespace frontline::render
#endif
