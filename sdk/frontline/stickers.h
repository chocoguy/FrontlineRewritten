// Stickers (ROADMAP FRM4): unit patches and rank insignia on the soldiers'
// uniforms. A soldier wears a list of them; each is a picture at a place on his
// body. The few triangles of his body under it become a small mesh of its own,
// with the picture over them, drawn right after him and moved by the same bones.
//
// Who wears what is content/levels/stickers.json (platform/src/stickers_file.h).
// The game (render/Stickers.h) knows the soldiers, their bodies and poses; the
// platform reads the file and the pictures, and makes and draws the meshes.
#ifndef FRONTLINE_STICKERS_H
#define FRONTLINE_STICKERS_H

#ifdef __cplusplus
extern "C" {
#endif

enum { NATIVE_MAX_STICKERS = 8 };  // on one soldier

// A picture at a place: their numbers in the file, until the next level starts.
typedef unsigned short NativeSticker;

// Gameloop_Init: reads the file again and lets the last level's meshes go.
// 0 if there are no stickers (no file, or FRONTLINE_STICKERS=0).
int NativeStickersLevelStart(void);

// What the file's rules give a soldier. The stage is the one his look comes
// from, since ranks and imports dress soldiers in other stages' uniforms.
typedef struct {
    const char* body;     // "BM22.dmf"
    const char* uniform;  // "BT21"
    int mission, stage;
    int rank;  // NATIVE_RANK_* (frontline/ranks.h)
} NativeStickerWearer;
int NativeStickersFor(const NativeStickerWearer* wearer, NativeSticker* stickers, int max);
// The stickers of a set by its name, for a prop: how many (0: there's no such set).
int NativeStickersNamed(const char* set, NativeSticker* stickers, int max);
// "us-sergeant@chevrons-left", for logs; good until the next call.
const char* NativeStickerName(NativeSticker sticker);

// What stage <mission>_<stage>'s overlay gives soldiers by hand (its "insignia"
// block, platform/src/overlay.h), named as hand-set ranks are (NativeRankRecord).
typedef struct {
    int record;  // the record, or the clone's ordinal (with clone)
    int clone;
    unsigned int classCRC;
    float at[3];
    int count;
    NativeSticker stickers[NATIVE_MAX_STICKERS];
} NativeInsigniaRecord;
// How many, valid until the next call.
int NativeLevelInsignia(int mission, int stage, const NativeInsigniaRecord** records);

// Where a sticker goes on `body`, in one joint's space, in meters.
typedef struct {
    const char* joint;
    float at[3];     // the picture's middle
    float face[3];   // away from the body
    float up[3];     // the picture's up
    float depth[2];  // how far along `face` from `at` the cloth may be
    float stretch;   // how many times its own height the picture is
    int mirror;      // its left and right change places
    // What the disc paints there is taken off first: the part with this texture
    // (NULL: none) is drawn as plain cloth, from this box of the texture: left,
    // top, right, bottom, each 0 to 1.
    const char* panel;
    float cloth[4];
} NativeStickerPlace;
int NativeStickerPlaceOn(NativeSticker sticker, const char* body, NativeStickerPlace* place);

// The mesh of `sticker` on a body made of `pieces` (NativeSkinLoad's), whose
// bones at rest are `rest`, the place's joint being at `joint`. 0 if none of the
// body is under it.
unsigned NativeStickerMesh(NativeSticker sticker, const NativeStickerPlace* place, const float joint[3][4],
                           const unsigned* pieces, int count, const float (*rest)[3][4], int numBones);

// The same on a prop's `pieces` (NativePropLoad's), the place being in its own space.
// Drawn with NativeObjectSticker, right after the prop.
unsigned NativeStickerPropMesh(NativeSticker sticker, const NativeStickerPlace* place, const unsigned* pieces, int count);

// `piece` with nothing but the box `cloth` of its texture on it, to draw instead of it.
unsigned NativeStickerCloth(unsigned piece, const float cloth[4]);

// Between NativeObjectsBegin and End, after all of `object`'s own pieces.
void NativeObjectSticker(NativeSticker sticker, unsigned mesh, int object);

#ifdef __cplusplus
}
#endif

#endif
