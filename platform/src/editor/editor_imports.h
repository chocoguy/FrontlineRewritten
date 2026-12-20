// The level editor's Imports window and import-aware pickers (I7 of the
// imports plan): what the stage borrows from other stages (the overlay's
// "imports" block), browsing other stages' soldiers, guns and props, and the
// composed soldier types of soldier-types.json. On the display thread.
// FRONTLINE_EDITOR builds only.
#pragma once

#include <cstdint>
#include <string>

#include "editor/editor_doc.h"

namespace frontline::editor {

// The window, for stage <mission>_<stage> (whose document is `doc`); Apply
// restarts it at `difficulty`.
void ImportsWindow(int mission, int stage, int difficulty, Document* doc);

// The Inspector's pickers for a placed soldier. Each draws a combo showing
// `current` and returns true with `*picked` when one is chosen.
// A soldier's look (bpd 0x48, its kind): the stage's own soldier types, then
// the ones it imports (pending ones included).
bool LookCombo(const char* label, const Document& doc, uint32_t current, uint32_t* picked);
// A gun (bpd 0x98, 0x9C, 0xA0: a weapon CRC; 0 none): every weapon with an
// enemy model, marked where the stage would have to import it.
bool GunCombo(const char* label, const Document& doc, uint32_t current, uint32_t* picked);
// After a gun is picked: imports its model (from the first stage that has
// it, which also gives its fire sound) if the stage neither has nor imports
// it. No checkpoint of its own: call it right after the change it goes with.
// True (with the stage it comes from) when it added an import.
bool ImportGunIfNeeded(Document& doc, uint32_t weaponCrc, int* fromMission, int* fromStage);

// A readable name for a look or a gun value, for labels.
std::string LookName(const Document& doc, uint32_t crc);
std::string GunName(uint32_t crc);

}  // namespace frontline::editor
