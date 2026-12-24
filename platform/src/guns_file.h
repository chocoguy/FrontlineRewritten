// The ammo crates of the stage being played (frontline/guns.h), for the editor's Level
// window, which moves them. Platform-internal.
#pragma once

#include <string>
#include <vector>

#include "frontline/guns.h"

namespace frontline::guns {

std::vector<NativeCrate> Crates();
// The game makes them again, all of them unused. At most NATIVE_MAX_CRATES.
void SetCrates(const std::vector<NativeCrate>& crates);

// guns.json's text with these as the stage's crates and all else as it was; "" if the
// stage or its "crates" isn't in it.
std::string WithCrates(const std::string& text, int mission, int stage, const std::vector<NativeCrate>& crates);
// Writes them into the file. False with `error`.
bool SaveCrates(int mission, int stage, const std::vector<NativeCrate>& crates, std::string& error);

}  // namespace frontline::guns
