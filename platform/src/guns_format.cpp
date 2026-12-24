// Changing guns.json's text, which is laid out by hand: see guns_file.h.

#include "guns_file.h"

#include <cstdio>

namespace frontline::guns {

std::string WithCrates(const std::string& text, int mission, int stage, const std::vector<NativeCrate>& crates) {
    char key[32];
    std::snprintf(key, sizeof(key), "\"%d_%d\": {", mission, stage);
    const std::string field = "\"crates\": [";
    const size_t own = text.find(key);
    size_t from = own != std::string::npos ? text.find(field, own) : own;
    // (Not the next stage's: each is on a line of its own, four spaces in.)
    if (from == std::string::npos || from > text.find("\n    \"", own)) {
        return "";
    }
    from += field.size();
    size_t to = from;
    for (int depth = 1; to < text.size() && depth > 0; to++) {
        depth += text[to] == '[' ? 1 : text[to] == ']' ? -1 : 0;
    }
    std::string list;
    for (const NativeCrate& c : crates) {
        char line[128];
        std::snprintf(line, sizeof(line), "%s{\"at\": [%.2f, %.2f, %.2f], \"yaw\": %.0f}",
                      list.empty() ? "" : ",\n                  ", (double)c.at[0], (double)c.at[1], (double)c.at[2],
                      (double)c.yaw);
        list += line;
    }
    return text.substr(0, from) + list + "]" + text.substr(to);
}

}  // namespace frontline::guns
