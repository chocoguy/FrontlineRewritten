// renderlist: the frame's render buffer and the registered render bins.
#include "render/RenderList.h"
#include "render/RenderBin.h"
#include "core/Memory.h"
#include "ea/real.h"
#include "frontline/hooks.h"
#include "frontline/scene.h"

#include <stdio.h>
#include <stdlib.h>

bool g_bEmptyList = true;
bool g_bClearRenderList = true;
static u32 g_ClearValue = 0xBEEFCACE;

// Room past the end, so that what goes over it is noticed before it's harm done:
// nothing writes this much in one piece.
static const u32 kSpare = 0x40000;

static inline void CheckRoom(const CRenderList* list) {
    if (list->m_ptr > list->m_end) {
        fprintf(stderr, "frontline: the render list is full: a frame needs more than %u KB\n",
                (u32)(list->m_end - list->m_begin) / 1024);
        abort();
    }
}

// Fills the buffer with the debug pattern and rewinds it.
static inline void Rewind(CRenderList* list) {
    if (g_bClearRenderList) {
        u32* p = (u32*)list->m_begin;
        for (u32 i = 0; i < list->m_capacity; i++) {
            p[0] = g_ClearValue;
            p[1] = g_ClearValue;
            p[2] = g_ClearValue;
            p[3] = g_ClearValue;
            p += 4;
        }
    }
    list->m_ptr = list->m_begin;
}

bool CRenderList::Finish() {
    const int work = NativeWork(NATIVE_WORK_LINK);
    bool screen = false;
    for (CRenderBin* bin = m_bins; bin != NULL; bin = bin->m_pNext) {
        if (bin->m_type > RENDER_TYPE_WEAPON && !screen) {
            screen = true;  // the rest is on the screen
            NativeScreenBegin();
        }
        FinishBin(bin);
    }
    if (screen) {
        NativeScreenEnd();
    }
    NativeWork(work);
    u32 used = m_ptr - m_begin;
    if (m_maxUsed < used) {
        m_maxUsed = used;
    }
    return true;
}

// Links the chunks each used bin wrote (its first tag is in m_count).
void CRenderList::FinishBin(CRenderBin* bin) {
    if (bin->IsUsed()) {
        bin->Link(ADDR_TO_PTR(CDmaTag, bin->m_count), *this);
    }
    for (CRenderBin* child = bin->m_pChildren; child != NULL; child = child->m_pNext) {
        FinishBin(child);
    }
}

// Links the 3D queued so far, and forgets it. What's queued for the screen
// stays. `from`: where in the buffer the 3D began, which is used again.
void CRenderList::DrawScene(u8* from) {
    const int work = NativeWork(NATIVE_WORK_LINK);
    for (CRenderBin* bin = m_bins; bin != NULL && bin->m_type <= RENDER_TYPE_WEAPON; bin = bin->m_pNext) {
        FinishBin(bin);
        bin->Init();
    }
    u32 used = m_ptr - m_begin;
    if (m_maxUsed < used) {
        m_maxUsed = used;
    }
    m_ptr = from;
    NativeWork(work);
}

void CRenderList::Wait() {}

void CRenderList::Kick() {
    if (!g_bEmptyList) {
        Rewind(this);
    }
}

void CRenderList::Restart() {
    Draw();
    if (!g_bEmptyList) {
        Rewind(this);
    }
    NativeFrameDone();
}

void CRenderList::Draw() {
    g_bEmptyList = !Finish();
    if (!g_bEmptyList) {
        for (CRenderBin* bin = m_bins; bin != NULL; bin = bin->m_pNext) {
            bin->Init();
        }
    }
}

// Lets `bin` write a chunk: a tag (next, data) then its data. The bin's
// tags are chained from m_count (first) to field_0xC (last); a chunk with
// no data is dropped.
void CRenderList::Render(CRenderBin& bin, void* context) {
    CDmaTag* tag = (CDmaTag*)m_ptr;
    m_tag = tag;
    m_tag->m_next = NULL;
    m_tag->m_data = NULL;
    m_ptr += sizeof(CDmaTag);
    m_tag->m_data = m_ptr;
    CDmaTag* last = ADDR_TO_PTR(CDmaTag, bin.field_0xC);
    if (last != NULL) {
        last->m_next = m_tag;
    }
    bin.field_0xC = (u32)PTR_TO_ADDR(m_tag);
    u8* start = m_ptr;
    bin.Render(*this, context);
    if (start == m_ptr) {
        m_ptr = (u8*)tag;
        bin.field_0xC = (u32)PTR_TO_ADDR(last);
    } else if (bin.m_count == 0) {
        bin.m_count = (u32)PTR_TO_ADDR(m_tag);
    }
    m_tag = NULL;
    CheckRoom(this);
}

void* CRenderList::Allocate(u32 size) {
    void* memory = m_ptr;
    m_ptr += size;
    CheckRoom(this);
    return memory;
}

void CRenderList::UnRegister(CRenderBin& bin) {
    if (m_bins == &bin) {
        m_bins = bin.m_pNext;
    }
    if (bin.m_pPrev != NULL) {
        bin.m_pPrev->m_pNext = bin.m_pNext;
    }
    if (bin.m_pNext != NULL) {
        bin.m_pNext->m_pPrev = bin.m_pPrev;
    }
    bin.m_pNext = NULL;
    bin.m_pPrev = NULL;
}

// Inserts `bin` before the first bin of a higher type.
void CRenderList::Register(CRenderBin& bin) {
    if (m_bins == NULL) {
        m_bins = &bin;
        return;
    }
    CRenderBin* head = m_bins;
    for (CRenderBin* cur = head; cur != NULL;) {
        if (bin.m_type < cur->m_type) {
            if (cur == head) {
                m_bins = &bin;
            }
            bin.m_pPrev = cur->m_pPrev;
            if (cur->m_pPrev != NULL) {
                cur->m_pPrev->m_pNext = &bin;
            }
            bin.m_pNext = cur;
            cur->m_pPrev = &bin;
            return;
        }
        if (cur->m_pNext == NULL) {
            bin.m_pNext = cur->m_pNext;
            if (cur->m_pNext != NULL) {
                cur->m_pNext->m_pPrev = &bin;
            }
            bin.m_pPrev = cur;
            cur->m_pNext = &bin;
            return;
        }
        cur = cur->m_pNext;
    }
}

CRenderList::~CRenderList() {
    MEM_free(m_begin);
}

CRenderList::CRenderList(unsigned long capacity, unsigned long) {
    m_begin = NULL;
    m_end = NULL;
    m_ptr = NULL;
    m_capacity = capacity;
    m_maxUsed = 0;
    m_bins = NULL;
    m_tag = NULL;
    m_begin = (u8*)DWI_allocalign("Renderlist", m_capacity * 0x10 + kSpare, 0x80, 0x400);
    m_end = m_begin + m_capacity * 0x10;
    Rewind(this);
}
