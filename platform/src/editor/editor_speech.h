// The level editor's Speech window (S2 of the speech plan): the disc's voice
// lines from content/speech/lines.json, with their subtitles from the catalog
// (build/speech/catalog.json, tools/speech.py catalog), auditioned through
// the game (NativeEditorTakeAudition) and tagged: voice, ranks, category,
// fit, a note. The file saves by itself, with undo, like soldier-types.json.
// On the display thread. FRONTLINE_EDITOR builds only.
#pragma once

#include <string>
#include <vector>

#include "frontline/editor.h"

namespace frontline::editor {

// The window. `frame` (null before the game's first) gives the stage the
// audition loads banks into and the game's audition status.
void SpeechWindow(const NativeEditorFrame* frame);

// The lines for the Inspector's Speech section (editor_ui.mm): every line
// lines.json tags, in its order, with the catalog's subtitle.
struct SpeechLineBrief {
    std::string id, category, text;
    float seconds = 0;
};
const std::vector<SpeechLineBrief>& SpeechLineList();
const SpeechLineBrief* SpeechLineFind(const std::string& id);
const std::vector<std::string>& SpeechCategoryList();
void SpeechPlay(const std::string& id);  // auditions it (as the window's Play)

}  // namespace frontline::editor
