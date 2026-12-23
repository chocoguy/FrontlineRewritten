// FRONTLINE_MENU_TRACE=1 logs what the menu scripts do: the screens they load,
// activate and unload (by their disc file), and the messages they send the
// game with its answers. For finding out what a disc screen expects.
#ifndef _GAME_MENUTRACE_H_
#define _GAME_MENUTRACE_H_

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ui/studio/ExportDefs.h"
#include "ui/studio/UISTypes.h"

namespace menutrace {

inline bool On() {
    static const bool on = [] {
        const char* v = getenv("FRONTLINE_MENU_TRACE");
        return v != NULL && atoi(v) != 0;
    }();
    return on;
}

// "<what> Save_MEM_Main (0:17)", with a script's value if it isn't 0.
inline void Screen(const char* what, unsigned group, unsigned screen, long value = 0) {
    if (!On()) {
        return;
    }
    const char* name = "?";
    if (group == 0 && ScreenInfo != NULL && screen < (unsigned)ScreenInfo[0].numScreens) {
        name = ScreenInfo[0].screenNames[screen];
        for (const char* p = name; *p != 0; p++) {
            if (*p == '\\') {
                name = p + 1;
            }
        }
    }
    fprintf(stderr, "[menu] %s %s (%u:%u) %ld\n", what, name, group, screen, value);
}

// A message the script sent, after the game answered it.
inline void Message(unsigned long message, unsigned screen, unsigned long numParams, const UISParam_t* params,
                    const UISParam_t* result) {
    if (!On()) {
        return;
    }
    char text[128] = "";
    int at = 0;
    for (unsigned long i = 0; i < numParams && at < (int)sizeof(text) - 16; i++) {
        at += snprintf(text + at, sizeof(text) - at, " %#x", params[i].value);
    }
    // Scripts poll some messages every frame: a line said lately isn't repeated.
    static char lately[16][192];
    static int next;
    char line[192];
    snprintf(line, sizeof(line), "screen %u message %#lx%s -> %d", screen, message, text, (int)result[0].value);
    for (int i = 0; i < 16; i++) {
        if (strcmp(lately[i], line) == 0) {
            return;
        }
    }
    strcpy(lately[next], line);
    next = (next + 1) % 16;
    fprintf(stderr, "[menu] %s\n", line);
}

}  // namespace menutrace

#endif
