// The player's own free camera (ROADMAP GP7): the picture is drawn from a camera
// that flies through the level, while the game stands still (photo mode) or goes
// on (live). Single player only. docs/port/free-camera-plan.md.
//
// It's moved in the update and only read while drawing
// (docs/architecture/0005-update-and-drawing.md). The game's own cameras stay
// where they are, and so everything that asks where the player looks from is
// answered as before.
//
// Live, the player stands still where he was: everything he presses is the camera's
// but Start, which goes back to him and pauses. He's seen and shot at, and can't be hurt
// (PlayerUnhurt, core/Main.h). There's no quick save, and a checkpoint waits.
//
// FRONTLINE_FREE_CAMERA=<seconds>:<photo|live|off>[,...] (development) turns it on
// and off, by the seconds a level's been up. FRONTLINE_FREE_CAMERA_TRACE=1 says where
// it and the player are, once a second.
#ifndef _GAME_FREE_CAMERA_H_
#define _GAME_FREE_CAMERA_H_

namespace freecamera {

enum Mode {
    OFF,
    PHOTO,  // the game stands still
    LIVE,   // and goes on
};

Mode Now();
inline bool On() { return Now() != OFF; }

// Starts it where the picture is drawn from now, or stops it.
void Set(Mode mode);

// Once a frame, before the input's read: the live one goes on or off if it was asked for
// (NativeTakeFreeCameraAsked).
void TakeAsked();
// Whether it has the player's controls, and he gets none.
bool HoldsPlayer();
// Whether something at the player's height there could be in the live one's picture.
bool Sees(float x, float y);
// A line on the screen for a moment, while it flies: hints don't show then.
void Say(const char* text);

// Once a frame, before it's drawn: flies it. `dt`: 60ths of a second.
void Update(float dt);

// Photo mode's pictures (frontline/photo.h): a press saves what's seen, without the
// controls. It takes a few frames, for one without them to reach the screen.

// The level's: the font of the controls.
void Init();
void Shutdown();

// What flies it, along the bottom, unless they're hidden, and what became of a picture.
void DrawControls();

// Around the single player's g_scene.Draw: draws it from there. The editor's camera
// goes first. EndDraw is freeview::End.
void BeginDraw();

}  // namespace freecamera

#endif
