// Photo mode's pictures (game/ui/FreeCamera.cpp): what the screen shows, as a PNG in
// the folder the app gives. Implemented in platform/src/photo.mm.
#ifndef _NATIVE_PHOTO_H_
#define _NATIVE_PHOTO_H_

#ifdef __cplusplus
extern "C" {
#endif

// Saves the frame that's on the screen now, named after `title` (Latin-1) and the time.
// It's read before this returns, and written aside. On the game thread.
void NativePhotoTake(const char* title);

// What became of it, told once: 0 while there's nothing to say, 1 saved, or -1 with
// why not in `reason` (Latin-1).
int NativePhotoResult(char* reason, int size);

#ifdef __cplusplus
}
#endif

#endif
