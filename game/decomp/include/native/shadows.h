// Native build only: Rewritten's blob shadows, implemented in
// FrontlineRewritten's game/native/render/blob_shadows.cpp.
//
// The game was designed with a shadow under each character: a blob texture
// projected down onto the compartment nodes its box reaches
// (CCharacterShadow, CCompartment::DrawShadows), the PS2 version's. The
// GameCube version turns it off (g_config.noCharacterShadows) and its
// shadow bin draws nothing. With NativeBlobShadows() it's back.
#ifndef _NATIVE_SHADOWS_H_
#define _NATIVE_SHADOWS_H_

#ifdef FRONTLINE_NATIVE

class CCharacterShadow;
class CTexture;
struct CDmaPacket;
struct CDmaTag;
struct CPTNode;

// The scene's shadow list natively (CScene's 20 overflow with the kept
// bodies); CCharacterShadow::Draw stops there.
enum { NATIVE_MAX_SHADOWS = 96 };

// LoadLevelSettings: turns the shadows on for the level, or leaves them off.
void NativeBlobShadowLevelStart();

// CCptShadowBin::Render: queues `node` under `shadow`.
void NativeBlobShadowRender(CDmaPacket& packet, CPTNode* node, CCharacterShadow* shadow);

// CCptShadowBin::Link: draws the queued nodes darkened by their shadows'
// blob (`texture`), the compartments' camera matrix being `view`. Opaque
// materials only: natively a compartment material's m_type says which bin
// draws it (2 opaque, 4 alpha).
void NativeBlobShadowLink(CDmaTag* tag, CTexture* texture, const float view[3][4]);

#endif  // FRONTLINE_NATIVE
#endif  // _NATIVE_SHADOWS_H_
