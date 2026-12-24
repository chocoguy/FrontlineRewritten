// dmcluster: skinning: skeleton traversal into joint matrices and the
// cluster (skin) matrices of DM meshes. Hand-maintained.
#ifndef _GAME_DMCLUSTER_H_
#define _GAME_DMCLUSTER_H_

#include "types.h"
#include "core/GameTypes.h"
#include "anim/Skeleton.h"

class CDMesh;
class CMatrix;
class CVector3;
struct CharFrame_t;
struct CharOrient3_t;
struct CharSkel_t;

// Free functions
// static void _matrix_rot_yzx(CMatrix&, long, long, long);  // 0x800F4E98
void DMClusterSkelTraverse(CharFrame_t*, CharSkel_t*, CMatrix*, CVector3*, CVector3*);  // 0x800F52A8
void DMClusterSkelTraverseHeirarchy(CharOrient3_t*, CharSkel_t*, CMatrix*, CVector3*, CVector3*);  // 0x800F53C0
void DMClusterSynthesizeMatrices(float (*out)[3][4], const CDMesh*, const CharSkel_t*, const CharOrient3_t*, const CMatrix* bones);  // 0x800F561C
// Rewritten: a mesh's cluster matrices (room for them all) and its skeleton's
// joints at rest, standing at the origin (render/Stickers.cpp).
void DMClusterRestPose(float (*out)[3][4], const CDMesh*, CharSkel_t*, CMatrix* joints);
void DMClusterShutdown();  // 0x800F57B4
void DMClusterInit();  // 0x800F57DC

#endif
