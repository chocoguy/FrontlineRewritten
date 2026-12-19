// Rewritten's text overrides in the message table (content/text/strings.json,
// read by the platform: NativeTextString in frontline/hooks.h). As a table
// loads, before the keyboard prompts are made from it (Prompts.cpp), its text
// is copied into one buffer with the replacements in place, and the table
// grows to any new message numbers the file adds (empty until set).

#include <string.h>

#include "core/Memory.h"
#include "ui/UserMessages.h"
#include "world/LevelFile.h"
#include "frontline/hooks.h"

void NativeTextApply(CUserMessageTable* table) {
    int grow = NativeTextReload();
    if (table->m_entries == NULL || table->m_text == NULL) {
        return;
    }
    int count = table->m_count > grow ? table->m_count : grow;
    bool any = count != table->m_count;
    for (int i = 0; i < count && !any; i++) {
        any = NativeTextString(i) != NULL;
    }
    if (!any) {
        return;
    }

    u32 size = 0;
    for (int i = 0; i < count; i++) {
        const char* text = NativeTextString(i);
        size += (text != NULL ? strlen(text) : (i < table->m_count ? table->m_entries[i].m_length : 0)) + 1;
    }
    char* buffer = (char*)DWI_alloc("Text overrides", size, 0x400);
    UMEntry* entries = table->m_entries;
    if (count != table->m_count) {
        entries = (UMEntry*)new u8[count * sizeof(UMEntry)];
        memset(entries, 0, count * sizeof(UMEntry));
    }
    char* at = buffer;
    for (int i = 0; i < count; i++) {
        const char* text = NativeTextString(i);
        if (text != NULL) {
            NativeTextTraceString(i, i < table->m_count ? table->m_entries[i].m_string : NULL, text);
        } else {
            text = i < table->m_count ? table->m_entries[i].m_string : "";
        }
        u32 length = (u32)strlen(text);
        memcpy(at, text, length + 1);
        entries[i].m_string = at;
        entries[i].m_length = (u8)length;
        entries[i].m_gap = 0;
        at += length + 1;
    }
    if (entries != table->m_entries) {
        delete[] (u8*)table->m_entries;
        table->m_entries = entries;
    }
    TLT_CloseFile(table->m_text);
    table->m_text = buffer;
    table->m_count = count;
}
