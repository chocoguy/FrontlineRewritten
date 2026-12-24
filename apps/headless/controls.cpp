// The controls screen's bindings without the app (frontline/platform.h,
// SetControls): the rows the app would hand over, kept here, and changed as it would.
//
// FRONTLINE_CONTROLS=<press>,<press>... are the keys and buttons "pressed" when the
// screen asks for one, a second later each: "K,ESC,Left Mouse Button". ESC gives up.
// Without any left it's never pressed. FRONTLINE_CONTROLS=none has no controls, and
// the disc's screens.

#include "controls.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "frontline/platform.h"

namespace {

struct Row {
    std::string name;
    std::vector<std::string> bound;
};
const std::vector<Row> kDefaults[2] = {
    {{"Forward", {"W"}}, {"Back", {"S"}}, {"Left", {"A"}}, {"Right", {"D"}}, {"Walk (hold)", {"Shift"}},
     {"Jump", {"Space"}}, {"Crouch", {"C", "Control"}}, {"Action", {"F"}}, {"Fire", {"Left Mouse Button"}},
     {"Aim (hold)", {"Right Mouse Button"}}, {"Reload", {"R"}}, {"Melee", {"V"}},
     {"Grenade (hold)", {"G", "Middle Mouse Button"}}, {"Next weapon", {"Q"}}, {"Previous weapon", {"E"}}, {"Center view", {}}, {"Hint from HQ", {"H"}},
     {"Frag counts (hold)", {"Tab"}}, {"Pause / continue", {"Esc"}}},
    {{"Fire", {"Right Trigger"}}, {"Aim", {"Left Trigger"}}, {"Reload", {"Right Shoulder"}},
     {"Melee", {"B"}}, {"Grenade", {"Left Shoulder"}}, {"Action", {"A"}}, {"Jump", {"Y"}}, {"Crouch", {"X"}}, {"Next weapon", {"D-pad Down"}},
     {"Previous weapon", {"D-pad Up"}}, {"Center view", {"D-pad Left"}}, {"Hint from HQ", {"D-pad Right"}},
     {"Pause", {"Menu"}}},
};
std::vector<Row> g_rows[2];
std::vector<std::string> g_presses;
frontline::ControlRequest g_asked;
double g_pressAt = -1;

void Send(int device) {
    std::vector<frontline::ControlText> out;
    for (const Row& row : g_rows[device]) {
        out.push_back({row.name.c_str(),
                       {!row.bound.empty() ? row.bound[0].c_str() : "", row.bound.size() > 1 ? row.bound[1].c_str() : ""}});
    }
    frontline::SetControls(device, out.data(), (int)out.size());
}

void Press(const std::string& press) {
    std::string note;
    if (press != "ESC") {
        std::vector<Row>& rows = g_rows[g_asked.device];
        for (size_t i = 0; i < rows.size(); i++) {
            for (size_t b = 0; b < rows[i].bound.size(); b++) {
                if (rows[i].bound[b] == press) {
                    rows[i].bound.erase(rows[i].bound.begin() + (long)b);
                    if ((int)i != g_asked.row) {
                        note = press + " moved from " + rows[i].name + ".";
                    }
                    break;
                }
            }
        }
        std::vector<std::string>& bound = rows[(size_t)g_asked.row].bound;
        if (g_asked.slot < (int)bound.size()) {
            bound[(size_t)g_asked.slot] = press;
        } else {
            bound.push_back(press);
        }
        Send(g_asked.device);
    }
    std::fprintf(stderr, "[controls] pressed %s: \"%s\"\n", press.c_str(), note.c_str());
    frontline::ControlDone(note.c_str());
}

}  // namespace

void StartControls() {
    const char* script = std::getenv("FRONTLINE_CONTROLS");
    if (script != nullptr && std::strcmp(script, "none") == 0) {
        return;
    }
    for (const char* at = script; at != nullptr && *at != 0;) {
        const char* end = std::strchr(at, ',');
        g_presses.emplace_back(at, end != nullptr ? (size_t)(end - at) : std::strlen(at));
        at = end != nullptr ? end + 1 : nullptr;
    }
    for (int device = 0; device < 2; device++) {
        g_rows[device] = kDefaults[device];
        Send(device);
    }
}

void UpdateControls(double now) {
    frontline::ControlRequest request;
    while (frontline::TakeControlRequest(&request)) {
        std::fprintf(stderr, "[controls] request %d: device %d, row %d, slot %d\n", request.kind, request.device,
                     request.row, request.slot);
        std::vector<Row>& rows = g_rows[request.device];
        switch (request.kind) {
        case frontline::ControlRequest::kAsk:
            g_asked = request;
            g_pressAt = g_presses.empty() ? -1 : now + 1;
            break;
        case frontline::ControlRequest::kCancel:
            g_pressAt = -1;
            frontline::ControlDone("");
            break;
        case frontline::ControlRequest::kClear: {
            std::vector<std::string>& bound = rows[(size_t)request.row].bound;
            if (request.slot < (int)bound.size()) {
                bound.erase(bound.begin() + request.slot);
            }
            Send(request.device);
            break;
        }
        case frontline::ControlRequest::kReset:
            rows = kDefaults[request.device];
            Send(request.device);
            break;
        case frontline::ControlRequest::kInvertMouse:
            break;
        }
    }
    if (g_pressAt >= 0 && now >= g_pressAt) {
        g_pressAt = -1;
        const std::string press = g_presses.front();
        g_presses.erase(g_presses.begin());
        Press(press);
    }
}
