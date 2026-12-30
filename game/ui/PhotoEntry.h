// PHOTO MODE, between CONTINUE and QUIT on the pause menu (ui/Pause.cpp).
//
// The menu is the disc's script, which knows two entries. This one is ours, and
// the script isn't told of it: it keeps the entry it has, and its presses are held
// back while ours is picked. It looks as the script's own do, pulse and all.
// Single player, where the app offers it (NativeFreeCameraOffered).
#ifndef _GAME_PHOTO_ENTRY_H_
#define _GAME_PHOTO_ENTRY_H_

#include "types.h"

class IStudio;

namespace photoentry {

// The pause menu opens: CONTINUE is picked.
void Open();
// Before the script's update: moves between the three, and opens photo mode. `shown`: whether it's the menu that's up, not one of its
// questions. Returns the script's inputs to hold back (IStudio::iSirenUpdate).
u32 Update(IStudio& studio, bool shown);
// Around the script's drawing.
void BeginDraw(IStudio& studio, bool shown);
void EndDraw(IStudio& studio, bool shown);

}  // namespace photoentry

#endif
