// Every stage's level.viv, for borrowing files from other stages (see
// Imports.h). File names are one namespace across the disc: a name in two
// archives is the same bytes (tools/assets.py check), so a file can come from
// any stage that has it.
#ifndef _GAME_WORLD_IMPORTS_DISCINDEX_H_
#define _GAME_WORLD_IMPORTS_DISCINDEX_H_

namespace frontline {
namespace imports {

// Finds `name` (any case, no directories) in the stages' level.viv files:
// the preferred stage first (0, 0 for none), then the others in disc order.
// Returns the stage's index for ReadFromStage and the entry's offset and
// size, or -1. The archives' headers are read the first time, once a boot.
int FindOnDisc(const char* name, int preferMission, int preferStage, int* offset, int* size);

// Stage `index`'s disc folder numbers.
void DiscStage(int index, int* mission, int* stage);

// Reads `size` bytes at `offset` of stage `index`'s level.viv into a new
// buffer, 64-byte aligned like an entry of a loaded archive (MEM_free frees
// it). NULL if the read fails.
void* ReadFromStage(int index, int offset, int size, const char* name);

}  // namespace imports
}  // namespace frontline

#endif
