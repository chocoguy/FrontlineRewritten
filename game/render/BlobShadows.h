// Rewritten's blob shadows, implemented in
// game/render/BlobShadows.cpp.
//
// The game was designed with a shadow under each character: a blob texture
// projected down onto the compartment nodes its box reaches
// (CCharacterShadow, CCompartment::DrawShadows), the PS2 version's. The
// GameCube version turns it off (g_config.noCharacterShadows) and its
// shadow bin draws nothing. With NativeBlobShadows() it's back.
#ifndef _NATIVE_SHADOWS_H_
#define _NATIVE_SHADOWS_H_

class CCharacterShadow;
class CTexture;
struct CDmaPacket;
struct CDmaTag;
struct CPTNode;
struct CPTChunk;

// The scene's shadow list natively (CScene's 20 overflow with the kept
// bodies); CCharacterShadow::Draw stops there.
enum { NATIVE_MAX_SHADOWS = 96 };

// LoadLevelSettings: turns the shadows on for the level, or leaves them off.
void NativeBlobShadowLevelStart();

// A chunk that a shadow falls on. Not blended ones (water, glass): darkening them darkens
// what's seen through them too.
bool NativeShadowDarkens(const CPTChunk& chunk);

// CCptShadowBin::Render: queues `node` under `shadow`. With no shadow, `node` is the number of a
// mark on the ground (render/ScorchMarks.h); those are there with the shadows off too.
void NativeBlobShadowRender(CDmaPacket& packet, CPTNode* node, CCharacterShadow* shadow);

// CCptShadowBin::Link: draws the queued nodes darkened by their shadows'
// blob (`texture`), the compartments' camera matrix being `view`. Opaque
// materials only: natively a compartment material's m_type says which bin
// draws it (2 opaque, 4 alpha).
void NativeBlobShadowLink(CDmaTag* tag, CTexture* texture, const float view[3][4]);

#endif  // _NATIVE_SHADOWS_H_
