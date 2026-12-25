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
// FRONTLINE_WORLD_TOUR_AT=<x>,<y>,<z>[,<four compartments>[,<look>]][;...] goes to those
// places instead, the eye right there, and draws each view with the disc's water
// and then the GPU's (tools/water_survey.py). Both are saved whole, always.
// Without compartments, the stage's start's. FRONTLINE_WORLD_TOUR_AT=stops[;...]
// goes to the tour's own stops too, and saves only the views where the water
// makes a difference. FRONTLINE_WORLD_TOUR_OF=rays compares ray tracing off and on
// instead, and =shine only what glass and metal mirror (tools/rays_survey.py).
// FRONTLINE_WORLD_TOUR_ALL=1 saves every view.
//
// FRONTLINE_LOOK_FROM=<x>,<y>,<z>,<degrees>[,<more each frame>[,<degrees up>]][;...], on its own: the
// picture is drawn from there while the game goes on where the player is, from each place
// for 60 frames and from the last for good: to see a fire burn far from the start, or
// whether water shimmers as the camera turns.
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
