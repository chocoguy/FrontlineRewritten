// dmmorph: morph target blending. An object's (up to four) strongest
// morph targets are blended into its own copy of the base part's vertices.
#include "render/DynamicMeshMorph.h"
#include "render/GXStore.h"
#include "render/DynamicMeshRender.h"
#include "render/DynamicMesh.h"
#include "core/Memory.h"
#include "ea/real.h"
#include "math.h"
#include "string.h"

CBlendBufferCache _blendCache(0x10, 0x4C00);

inline void CMemBuffer::Allocate(const char* name, int size) {
    if (m_owned) {
        MEM_free(m_data);
    }
    m_data = (u8*)DWI_alloc(name, size, 0x400);
    m_size = size;
    m_used = 0;
    m_owned = true;
}

CBlendBufferCache::CBlendBufferCache(int count, int bufferSize) {
    m_count = count;
    m_bufferSize = bufferSize;
    m_entries = new BufferCacheData[count];
    for (int i = 0; i < count; i++) {
        m_entries[i].m_vertices.Allocate("Animation memory buffer", m_bufferSize);
        m_entries[i].m_list.Allocate("Animation memory buffer", m_bufferSize);
    }
}

CMemBuffer::~CMemBuffer() {
    if (m_owned) {
        MEM_free(m_data);
    }
}

CBlendBufferCache::~CBlendBufferCache() {
    delete[] m_entries;
}

CBlendBufferCache::BufferCacheData::~BufferCacheData() {}

CBlendBufferCache::BufferCacheData::BufferCacheData() {
    m_owner = NULL;
    m_age = 0;
}

// A selected target and its weight.
struct SMorphTarget {
    u32 m_target;
    f32 m_weight;
};

void DMMorphBlend(DMRenderObject_T* obj) {
    SMorphTarget targets[DMMORPH_MAX_ACTIVE + 1];
    u32 numTargets = 0;
    DMMorphObject_T* morph = obj->m_morph;
    CDMesh* mesh = obj->m_model;

    // The strongest targets (weights from 0.05).
    if (morph != NULL) {
        for (u32 t = 0; t < morph->m_numTargets - 1; t++) {
            f32 w = morph->m_weights[t];
            if (w >= 0.05f) {
                if (numTargets < DMMORPH_MAX_ACTIVE) {
                    targets[numTargets].m_target = t;
                    numTargets++;
                    targets[numTargets - 1].m_weight = w;
                } else {
                    int weakest = numTargets - 1;
                    f32 weakestWeight = (f32)fabs(targets[numTargets - 1].m_weight);
                    for (u32 i = 0; i < numTargets; i++) {
                        f32 a = fabs(targets[i].m_weight);
                        if (a < weakestWeight) {
                            weakest = i;
                            weakestWeight = a;
                        }
                    }
                    if (fabs(w) > weakestWeight) {
                        targets[weakest].m_target = t;
                        targets[weakest].m_weight = w;
                    }
                }
            }
        }
    }
    targets[numTargets].m_target = 0;
    targets[numTargets].m_weight = 1.0f;
    if (numTargets + 1 == 0) {
        return;
    }

    // The object's cache entry (or the oldest/free one).
    CDMeshPart* parts = mesh->m_parts;
    CDMeshDisplayList* base = parts[0].m_lists;
    int pick = 0;
    int pickAge = 0;
    CMemBuffer* buffer = NULL;
    CBlendBufferCache::BufferCacheData* entry = _blendCache.m_entries;
    for (int i = 0; i < _blendCache.m_count; i++, entry++) {
        if (entry->m_owner == obj) {
            _blendCache.m_entries[i].m_age = 0;
            buffer = &_blendCache.m_entries[i].m_vertices;
            break;
        }
        if (entry->m_owner == NULL) {
            pick = i;
            pickAge = 0x7FFFFFFF;
        } else if (entry->m_age > pickAge) {
            pick = i;
            pickAge = entry->m_age;
        }
    }
    if (buffer == NULL) {
        _blendCache.m_entries[pick].m_owner = obj;
        _blendCache.m_entries[pick].m_age = 0;
        buffer = &_blendCache.m_entries[pick].m_vertices;
    }

    DMBlendedVertex* out = (DMBlendedVertex*)buffer->m_data;
    int pair = 0;  // each target's indices for a vertex: 4 bytes
    const u8* cmd = base->data;
    const u8* end = cmd + (base->size << 5);
    while (cmd != end && *cmd != 0) {
        // Primitive header: op byte and vertex count.
        const u8* vtx = cmd + 3;
        const u8* vtxEnd = vtx + GX_LOAD16(cmd + 1) * 7;
        for (; vtx != vtxEnd; vtx += 7, pair += 4, out++) {
            const s16* pos = mesh->m_positions[GX_LOAD16(vtx + 1)];
            const s16* nrm = mesh->m_normals[GX_LOAD16(vtx + 3)];
            for (int c = 0; c < 3; c++) {
                out->m_pos[c] = GX_LOADS16(&pos[c]);
                out->m_nrm[c] = GX_LOADS16(&nrm[c]);
            }
            for (u32 i = 0; i < numTargets; i++) {
                f32 w = targets[i].m_weight;
                const u16* indices = (const u16*)(parts[targets[i].m_target].m_lists->data + pair);
                const s16* tp = mesh->m_positions[GX_LOAD16(&indices[0])];
                const s16* tn = mesh->m_normals[GX_LOAD16(&indices[1])];
                for (int c = 0; c < 3; c++) {
                    out->m_pos[c] += (int)((f32)GX_LOADS16(&tp[c]) * w);
                    out->m_nrm[c] += (int)((f32)GX_LOADS16(&tn[c]) * w);
                }
            }
        }
        cmd = vtxEnd;
    }
    obj->m_parts[0].m_blended = (const DMBlendedVertex*)buffer->m_data;
    obj->m_parts[0].m_numBlended = pair / 4;
}

u32 DMMorphWriteList(const DMRenderObject_T* obj, u8** list) {
    const DMBlendedVertex* in = obj->m_parts[0].m_blended;
    CBlendBufferCache::BufferCacheData* entry = _blendCache.m_entries;
    while (entry->m_vertices.m_data != (const u8*)in) {
        entry++;
    }
    CDMeshDisplayList* base = obj->m_model->m_parts[0].m_lists;
    u8* out = entry->m_list.m_data;
    const u8* cmd = base->data;
    const u8* end = cmd + (base->size << 5);
    while (cmd != end && *cmd != 0) {
        memcpy(out, cmd, 3);
        out += 3;
        const u8* vtx = cmd + 3;
        const u8* vtxEnd = vtx + GX_LOAD16(cmd + 1) * 7;
        // A vertex: the matrix slot, its position and normal, its coordinate's index.
        for (; vtx != vtxEnd; vtx += 7, in++) {
            out[0] = vtx[0];
            for (int c = 0; c < 3; c++) {
                GX_STORE16(out + 1 + c * 2, in->m_pos[c]);
                GX_STORE16(out + 7 + c * 2, in->m_nrm[c]);
            }
            memcpy(out + 0xD, vtx + 5, 2);
            out += 0xF;
        }
        cmd = vtxEnd;
    }
    // Pad to 32 bytes.
    while ((out - entry->m_list.m_data) & 0x1F) {
        *out++ = 0;
    }
    *list = entry->m_list.m_data;
    return out - entry->m_list.m_data;
}

void DMMorphSetMaxActiveTargets(DMMorphObject_T* morph, unsigned long max) {
    morph->m_maxActive = max;
}

void DMMorphInitObject(DMMorphObject_T* morph, unsigned long numTargets) {
    morph->m_numTargets = numTargets;
    for (u32 i = 0; i < morph->m_numTargets; i++) {
        morph->m_weights[i] = 0.0f;
    }
}
