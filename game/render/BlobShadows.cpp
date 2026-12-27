// Rewritten's blob shadows (render/BlobShadows.h).
//
// CCompartment::DrawShadows queues, for each character's shadow, the visible
// compartment nodes its slab reaches (CCharacterShadow::Draw builds the slab
// under the character and fades it with distance); each queued entry is the
// shadow and a node. Here every chunk of those nodes is drawn again over
// itself, darkening what's there by the blob: the level's shadow texture (a
// soft disk) projected straight down through the slab and fading out above and
// below it, times the shadow's fade, wherever the chunk's own texture passes
// the opaque bin's alpha test (so a fence darkens only where it's solid). The
// depth test (less or equal, no write) keeps the shadow on what's in front: the
// renderer draws the chunks from the level's own meshes, so they land on the
// very depths they were drawn at.

#include "collision/VolBox.h"
#include "world/Compartment.h"
#include "core/GameConfig.h"
#include "render/RenderBin.h"
#include "render/CharacterShadow.h"
#include "render/ScorchMarks.h"
#include "render/Texture.h"
#include "frontline/hooks.h"
#include "frontline/scene.h"
#include "render/BlobShadows.h"

namespace {

// What CCptShadowBin::Render queues: a shadow and a node it reaches.
struct Queued {
    PTR32(CCharacterShadow) shadow;  // NULL: a mark on the ground
    PTR32(CPTNode) node;
    int mark;
};

// Where the blob is for `shadow`: across its slab, 0..1 along the box's x and
// y axes (straight down through it along z); the height in the slab, 0..1
// along its z axis; and its fade. False if the slab has no size.
bool Place(const CCharacterShadow& shadow, NativeShadow& place) {
    const CVolBox& box = shadow.m_box;
    const float width = 2.0f * box.m_halfSize[0], depth = 2.0f * box.m_halfSize[1],
                height = 2.0f * box.m_halfSize[2];
    if (!(width > 0.0f) || !(depth > 0.0f) || !(height > 0.0f)) {
        return false;
    }
    const CVector3& c = box.m_center;
    auto along = [&c](const CVector3& axis, float size, float* to) {
        to[0] = axis.x / size;
        to[1] = axis.y / size;
        to[2] = axis.z / size;
        to[3] = 0.5f - (c.x * axis.x + c.y * axis.y + c.z * axis.z) / size;
    };
    along(box.m_axisX, width, place.across[0]);
    along(box.m_axisY, depth, place.across[1]);
    along(box.m_axisZ, height, place.down);
    place.scorch = 0.0f;
    const float alpha = shadow.m_alpha;
    place.fade = (u8)(255.0f * (alpha < 0.0f ? 0.0f : alpha > 1.0f ? 1.0f : alpha) + 0.5f) / 255.0f;
    return true;
}

}  // namespace

// (m_type: the bin, render/BlobShadows.h.)
bool NativeShadowDarkens(const CPTChunk& chunk) {
    return chunk.m_list != NULL && chunk.m_material != NULL && chunk.m_material->m_type != 4;
}

void NativeBlobShadowLevelStart() { g_config.noCharacterShadows = NativeBlobShadows() == 0 ? 1 : 0; }

void NativeBlobShadowRender(CDmaPacket& packet, CPTNode* node, CCharacterShadow* shadow) {
    if (shadow != NULL && (NativeBlobShadows() == 0 || node == NULL)) {
        return;
    }
    Queued* queued = (Queued*)packet.m_ptr;
    queued->shadow = shadow;
    queued->node = shadow != NULL ? node : NULL;
    queued->mark = shadow != NULL ? 0 : (int)(uptr)node;
    packet.m_ptr += sizeof(Queued);
}

void NativeBlobShadowLink(CDmaTag* tag, CTexture* texture, const float view[3][4]) {
    if (tag == NULL) {
        return;
    }
    // The blob, clamped: it's drawn over whole chunks, and past the slab the
    // clamp reads its edge, which is empty. Not mipmapped, and nearest when
    // it's smaller than its texels: the smaller levels (which are made for it,
    // and filtered anisotropically) blur the disk into its edge, and far off it
    // would run out in streaks.
    NativeTexture blob;
    if (texture != NULL) {
        blob = texture->m_native;
        NativeTextureMask(&blob);
    }
    NativeShadowsBegin(view, texture != NULL ? &blob : NULL);
    CCharacterShadow* current = NULL;
    bool placed = false;
    for (; tag != NULL; tag = tag->m_next) {
        const Queued* queued = (const Queued*)tag->m_data;
        CCharacterShadow* shadow = queued->shadow;
        if (shadow == NULL) {
            scorch::Link(queued->mark);
            continue;
        }
        if (texture == NULL) {
            continue;
        }
        if (shadow != current) {
            current = shadow;
            NativeShadow place;
            placed = Place(*shadow, place);
            if (placed) {
                NativeShadowAdd(&place);
            }
        }
        const CPTNode& node = *(CPTNode*)queued->node;
        const CPTChunk* chunk = node.m_chunks;
        for (int i = 0; placed && i < node.m_numChunks; i++, chunk++) {
            if (NativeShadowDarkens(*chunk)) {
                const CCPTMatBin* material = chunk->m_material;
                NativeShadowChunk(chunk->m_native, material->m_shape != NULL ? &material->m_texture : NULL,
                                  !(material->m_flags & CPTMAT_TWO_SIDED));
            }
        }
    }
    NativeShadowsEnd();
}
