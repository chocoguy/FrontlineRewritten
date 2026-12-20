// Shared between the imports module's files (see Imports.h).
#ifndef _GAME_WORLD_IMPORTS_IMPORTSINTERNAL_H_
#define _GAME_WORLD_IMPORTS_IMPORTSINTERNAL_H_

#include "frontline/overlay.h"

namespace frontline {
namespace imports {

// The stage's imports (from the platform, then AddImport's).
int NumImports();
const NativeImport& ImportAt(int index);

// The stage being loaded.
void CurrentStage(int* mission, int* stage);

// Lets `name` (no directories) be borrowed, preferably from stage
// <fromMission>_<fromStage>; `why` is for the trace.
void AllowFile(const char* name, int fromMission, int fromStage, const char* why);

// Forgets the records' state (LevelStart).
void ResetRecords();

// A string field of stage <mission>_<stage>'s first resource of `type` (its
// levelfile.lfc, loaded once a boot), or NULL.
const char* DonorString(int mission, int stage, int type, int field);

// The stage whose voices an imported or composed soldier type of CRC
// `kindCrc` has (its donor's, or its type's "voice"); false if it isn't one.
bool VoiceStageFor(u32 kindCrc, int* mission, int* stage);

}  // namespace imports
}  // namespace frontline

#endif
