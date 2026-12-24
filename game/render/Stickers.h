// Rewritten: unit patches and rank insignia on the soldiers' uniforms
// (frontline/stickers.h; ROADMAP FRM4). This side knows who a soldier is and how
// his body stands at rest; the platform has the file, the pictures and the
// meshes.
//
// FRONTLINE_STICKER_TRACE=1 prints what each soldier wears.
// FRONTLINE_STICKER_LOOK=<record>[,<degrees>[,<meters>[,<above>]]]: the picture
// is drawn from beside the soldier made from that placed record, once he's
// there: from his left (0), his front (90) or his right (180), and that many
// degrees above his shoulder.
#ifndef _GAME_STICKERS_H_
#define _GAME_STICKERS_H_

#include "types.h"
#include "frontline/stickers.h"

class CDMesh;
class CPartBin;
class CTexturePack;
class CSoldierObject;
struct CharSkel_t;
struct LevelFileContentsStruct_;

namespace stickers {

// What a soldier wears, each with its mesh on his body.
struct Worn {
    Worn() : look(NULL), pack(NULL), record(-1), count(0), numPanels(0) {}
    const LevelFileContentsStruct_* look;  // his character record
    CTexturePack* pack;                    // its body's textures
    int record;                            // the placed one he was made from
    int count;
    NativeSticker list[NATIVE_MAX_STICKERS];
    u32 meshes[NATIVE_MAX_STICKERS];
    // The body's parts drawn as plain cloth, and what's drawn instead.
    struct Panel {
        const CPartBin* part;
        u32 mesh;
    };
    enum { kMaxPanels = 2 };
    Panel panels[kMaxPanels];
    int numPanels;
};

// Gameloop_Init, before any soldier is made.
void LevelStart(int mission, int stage);

// CAnimObjectFactory::AllocateObject: what the rules give the look `res`, whose
// mesh and skeleton he has, with textures from `pack`. (He has no rank yet.)
void Dress(CSoldierObject* soldier, const LevelFileContentsStruct_* res, CTexturePack* pack);

// CreateGerman, once he has his rank: again, with it.
void DressPlaced(CSoldierObject* soldier, int record);

// Whom the level editor has selected: the look and rank placed record `record` is
// made with. False if it's no soldier. The names live as long as the level.
bool WearerOf(int record, NativeStickerWearer* wearer);

// FRONTLINE_STICKER_LOOK: where to draw from, or false.
bool Camera(float rows[3][3], float position[3]);

}  // namespace stickers

#endif
