// The message table's prompts that name controller buttons, shown for the
// device in use: the keyboard's keys after the keyboard or mouse was used
// last ("Press F to Open Door"), the original text after a controller was
// ("Press ACTION to Open Door"). See NativePromptDevice in frontline/hooks.h.
//
// The game keeps pointers into the table (hints, objectives) and copies a
// prompt only when it shows it, so each rewritten message gets a slot big
// enough for every version, and a change copies the right one in.
//
// Rewritten's weapons rename two guns (NativeWeaponRename in
// weapons/RewrittenWeapons.h): messages naming them get renamed versions too, shown
// while the setting is on. So a message has up to four versions: original or
// renamed names, for a controller or the keyboard.

#include <cstdio>
#include <cstdlib>
#include <string.h>

#include "ea/real.h"
#include "core/Memory.h"
#include "ui/UserMessages.h"
#include "world/LevelFile.h"
#include "frontline/hooks.h"
#include "weapons/RewrittenWeapons.h"

namespace {

// A rewritten message: its slot in the table and its versions, by names
// (0 original, 1 renamed) and device (0 a controller's, 1 the keyboard's).
struct Prompt {
    UMEntry* entry;
    char* text[2][2];
};

// The message tables loaded now: the shell's and the level's.
struct Table {
    CUserMessageTable* table;
    Prompt* prompts;
    int count;
    int device;
    int names;
};
Table s_tables[4];
unsigned s_seenChanges;

bool IsConfigLabel(int i);

// FRONTLINE_WEAPON_TRACE=1 lists the renamed messages.
bool WeaponTrace() {
    static const bool on = [] {
        const char* v = std::getenv("FRONTLINE_WEAPON_TRACE");
        return v != NULL && std::atoi(v) != 0;
    }();
    return on;
}

// One message's versions, worked out (each points at `original` or a buffer
// when it's the same text); whether any differs from the original.
struct Versions {
    const char* text[2][2];
    char keyboard[256];
    char renamed[256];
    char renamedKeyboard[256];
};

bool MakeVersions(int index, const char* original, Versions& v) {
    bool keyboard = !IsConfigLabel(index) && NativeKeyboardPrompt(original, v.keyboard, sizeof(v.keyboard));
    const char* kb = keyboard ? v.keyboard : original;
    bool renamed = NativeWeaponRename(original, v.renamed, sizeof(v.renamed)) != 0;
    bool renamedKb = NativeWeaponRename(kb, v.renamedKeyboard, sizeof(v.renamedKeyboard)) != 0;
    v.text[0][0] = original;
    v.text[0][1] = kb;
    v.text[1][0] = renamed ? v.renamed : original;
    v.text[1][1] = renamedKb ? v.renamedKeyboard : kb;
    return keyboard || renamed;
}

// The controller-configuration screen's labels (MOVE ... ACTION, ACCEPT),
// which name actions, not buttons: ConfigGC copies 0x2E5..0x2F3, 0x2F7,
// 0x2F8 and 0x2FA (InitializeButtonMovementArray).
bool IsConfigLabel(int i) {
    return (i >= 0x2E5 && i <= 0x2F3) || i == 0x2F7 || i == 0x2F8 || i == 0x2FA;
}

void Show(Table& t, int device, int names) {
    t.device = device;
    t.names = names;
    for (int i = 0; i < t.count; i++) {
        Prompt& p = t.prompts[i];
        const char* text = p.text[names ? 1 : 0][device == NATIVE_DEVICE_KEYBOARD ? 1 : 0];
        strcpy(p.entry->m_string, text);
        p.entry->m_length = (u8)strlen(text);
    }
}

}  // namespace

void NativePromptsLoaded(CUserMessageTable* table) {
    if (table->m_entries == NULL || table->m_text == NULL || table->m_count <= 0) {
        return;
    }
    Table* t = NULL;
    for (Table& candidate : s_tables) {
        if (candidate.table == NULL || candidate.table == table) {
            t = &candidate;
            break;
        }
    }
    if (t == NULL) {
        return;
    }

    // Sizes: every message, with room in its slot for its longest version,
    // then each version of the rewritten ones.
    Versions v;
    int rewritten = 0;
    u32 size = 0;
    for (int i = 0; i < table->m_count; i++) {
        int length = table->m_entries[i].m_length;
        if (MakeVersions(i, table->m_entries[i].m_string, v)) {
            u32 longest = 0;
            for (int n = 0; n < 2; n++) {
                for (int d = 0; d < 2; d++) {
                    u32 l = (u32)strlen(v.text[n][d]);
                    longest = l > longest ? l : longest;
                    size += l + 1;
                }
            }
            size += longest + 1;
            rewritten++;
        } else {
            size += length + 1;
        }
    }
    if (rewritten == 0) {
        return;
    }

    char* text = (char*)DWI_alloc("Native prompts", size, 0x400);
    Prompt* prompts = (Prompt*)DWI_alloc("Native prompts", rewritten * sizeof(Prompt), 0x400);
    char* at = text;
    int n = 0;
    for (int i = 0; i < table->m_count; i++) {
        UMEntry& entry = table->m_entries[i];
        const char* original = entry.m_string;
        int length = entry.m_length;
        char* slot = at;
        if (MakeVersions(i, original, v)) {
            u32 longest = 0;
            for (int a = 0; a < 2; a++) {
                for (int d = 0; d < 2; d++) {
                    u32 l = (u32)strlen(v.text[a][d]);
                    longest = l > longest ? l : longest;
                }
            }
            at += longest + 1;
            Prompt& p = prompts[n++];
            p.entry = &entry;
            if (WeaponTrace() && v.text[1][0] != v.text[0][0]) {
                std::fprintf(stderr, "[weapons] message %d: \"%s\" -> \"%s\"\n", i, v.text[0][0], v.text[1][0]);
            }
            for (int a = 0; a < 2; a++) {
                for (int d = 0; d < 2; d++) {
                    u32 l = (u32)strlen(v.text[a][d]);
                    memcpy(at, v.text[a][d], l + 1);
                    p.text[a][d] = at;
                    at += l + 1;
                }
            }
        } else {
            at += length + 1;
        }
        memcpy(slot, original, length + 1);
        entry.m_string = slot;
        entry.m_gap = 0;
    }

    TLT_CloseFile(table->m_text);
    table->m_text = text;
    t->table = table;
    t->prompts = prompts;
    t->count = rewritten;
    Show(*t, NativePromptDevice(), NativeWeaponNamesOn());
}

void NativePromptsUnloaded(CUserMessageTable* table) {
    for (Table& t : s_tables) {
        if (t.table == table) {
            MEM_free(t.prompts);
            t = Table();
        }
    }
}

void NativePromptsUpdate() {
    // The device (counted changes) and the Rewritten weapons setting.
    unsigned changes = NativePromptDeviceChanges();
    int names = NativeWeaponNamesOn();
    if (changes == s_seenChanges) {
        bool same = true;
        for (Table& t : s_tables) {
            same = same && (t.table == NULL || t.names == names);
        }
        if (same) {
            return;
        }
    }
    s_seenChanges = changes;
    int device = NativePromptDevice();
    for (Table& t : s_tables) {
        if (t.table != NULL && (t.device != device || t.names != names)) {
            Show(t, device, names);
        }
    }
}
