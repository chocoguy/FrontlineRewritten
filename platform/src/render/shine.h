// What shines (shine_file.h) as it's drawn, for tuning it: the editor's Reflections section
// (editor/editor_shine.h) and tools/rays_survey.py. With ray tracing on.
//
// FRONTLINE_SHINE_SEEN=1, with the game stopped: as the camera comes to rest, a line with
// the textures in the picture and how much of it each has:
//   [seen] <of rays> <key>:<rays>:<width>x<height>:<x>:<y> ...
// x and y (0 to 1) being a place in the picture where it is. With a folder for the 1, each
// texture is written there too, once: <key>.ppm.
#pragma once

#ifdef __OBJC__
#import <Metal/Metal.h>

#include <cstdint>
#include <vector>

namespace frontline::render {

// A texture that was drawn, by what's in it (replace.h ContentKey).
struct Surface {
    uint64_t key = 0;
    uint32_t width = 0, height = 0;
    id<MTLTexture> picture = nil;
    uint32_t ago = 0;     // frames since
    bool inHand = false;  // the weapon's
};

// Any of these from any thread.
// Keep account of what's drawn, or stop.
void WatchSurfaces(bool on);
// The ones that shine, and all of the weapon in hand's.
std::vector<Surface> SurfacesDrawn();
// Asks what's at a place in the picture (0 to 1, from the top left; not the weapon in hand).
void PointAt(float x, float y);
// The last answer. False if there's nothing there; `st`: where in the texture, which may
// be past its edges, where it repeats.
bool PointedAt(Surface* surface, float st[2]);

// To compare: nothing shines but the water.
void SetShineHidden(bool hidden);
bool ShineHidden();

// The game's thread. As a frame begins: takes over what the editor changed (shine_file.h).
void UpdateShine();
// The texture that has this id on the GPU, as rays see it (RayTextureFor); false if it's not known.
bool SurfaceOf(uint64_t id, Surface* surface);
std::vector<uint8_t> PixelsOf(uint64_t id);  // the same one's, RGBA8
void NotePointed(const Surface* surface, const float st[2]);  // null: nothing
bool PointAsked(float at[2]);  // and it's not any more

}  // namespace frontline::render
#endif
