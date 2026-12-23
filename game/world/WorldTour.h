// The picture tour (developer only): what showing the whole stage changes.
//
// FRONTLINE_WORLD_TOUR=<folder>, with FRONTLINE_FREEZE_AT to stop the game: the
// camera goes to the player's start, every loader and some of the AI's path
// nodes, and looks round. Each view is drawn with the four compartments the
// GameCube would have had there, then with what's shown now
// (CWorldObject::ShownFor). Where the two differ, both are saved side by side,
// at half their size, and a line names the view. FRONTLINE_WORLD_TOUR_NODES
// says how many path nodes (default 24).
//
// First it looks for what's newly in the way: every step between linked path
// nodes, and lines of sight between nodes near each other, clear in the
// compartments a loader there would have named, but blocked by another that's
// shown now. That's a wall where people walk: the pair belongs in kApart
// (world/WorldObject.cpp).
#ifndef _GAME_WORLD_TOUR_H_
#define _GAME_WORLD_TOUR_H_

namespace worldtour {

// Once a drawn frame, before the scene is: 1 and where to draw it from, or 0
// when there's no tour.
bool Camera(float rows[3][3], float position[3]);

}  // namespace worldtour

#endif
