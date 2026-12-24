// Models of our own (content/models/*.glb; what a file has to be is in
// platform/src/model_file.h), hung on the disc's skeletons. A model is pieces:
// what one joint moves and one material covers. The game says which bone each
// joint is, and draws the pieces with the object that has those bones.
#ifndef FRONTLINE_MODELS_H
#define FRONTLINE_MODELS_H

#include "frontline/scene.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { NATIVE_MAX_MODEL_PIECES = 16 };

// Gameloop_Init: reads content/models/<name>.glb again, so a stage has the file
// as it is then. 0, having said why, if it can't be used, or moves with a joint
// that isn't one of these.
int NativeModelRead(const char* name, const char* const* joints, int numJoints);
// Whether there's such a file to read.
int NativeModelThere(const char* name);

typedef struct {
    const char* joint;
    int bone;  // NativeObject's
} NativeModelBone;
typedef struct {
    unsigned mesh;      // NativeObjectPiece's
    unsigned material;  // NativeObjectModelMaterial's
    // One of the disc's props instead (NativeModelHang): its own.
    const NativeTexture* texture;
    int cull;
} NativeModelPiece;
// Makes the meshes of the model read last by that name, for an object with these
// bones. How many pieces (of at most NATIVE_MAX_MODEL_PIECES); they stay until
// the reboot.
int NativeModelPieces(const char* name, const NativeModelBone* bones, int numBones, NativeModelPiece* pieces);

// A prop's piece (NativePropLoad's) as one that bones move: a soldier's gun, for the
// player's hands. The piece is parts, triangles that share corners, and each goes with
// the first of these whose box it's wholly in (none: it's left out).
typedef struct {
    float low[3], high[3];
    int bone;
    float move[3];  // from the prop's space to the bone's
} NativeModelHold;
unsigned NativeModelHang(unsigned prop, const NativeModelHold* holds, int count);

// Between NativeObjectsBegin and End: the material of the pieces after it.
void NativeObjectModelMaterial(unsigned material);

#ifdef __cplusplus
}
#endif

#endif
