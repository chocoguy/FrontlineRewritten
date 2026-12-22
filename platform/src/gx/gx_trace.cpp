// The render bins' order and the GX state they draw with (gx_trace.h).

#include "gx_trace.h"

#include <cxxabi.h>
#include <dlfcn.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "frontline/scene.h"
#include "gx_state.h"

namespace frontline::gx {

bool g_traceBins = std::getenv("FRONTLINE_RENDER_TRACE") != nullptr;

namespace {

const char* g_class = "(no bin)";
std::vector<const char*> g_order;                       // this frame's classes, repeats left out
std::set<std::string> g_orders;                         // seen
std::map<std::string, std::map<std::string, int>> g_states;  // class, state: draws since the last report
uint32_t g_frame;

// A bin's class, from its vtable's symbol (the object's first pointer).
const char* ClassOf(const void* bin) {
    static std::map<const void*, const char*> names;
    const void* vtable = *static_cast<const void* const*>(bin);
    const char*& name = names[vtable];
    if (name == nullptr) {
        Dl_info info = {};
        name = "(unknown bin)";
        if (dladdr(vtable, &info) != 0 && info.dli_sname != nullptr) {
            int status = 0;
            char* full = abi::__cxa_demangle(info.dli_sname, nullptr, nullptr, &status);  // "vtable for CSprite"
            static constexpr char kPrefix[] = "vtable for ";
            if (full != nullptr && std::strncmp(full, kPrefix, sizeof(kPrefix) - 1) == 0) {
                name = full + sizeof(kPrefix) - 1;
            }
        }
    }
    return name;
}

std::string Describe() {
    const gx::State& s = g_state;
    const ChanCtrl& c = s.chan[0];
    char text[512];
    char fog[96] = "fog none";
    if (s.fogType != 0) {
        std::snprintf(fog, sizeof(fog), "fog %u (%u %u %u, %.4g %.4g %.4g %.4g)", s.fogType, s.fogColor[0],
                      s.fogColor[1], s.fogColor[2], s.fog[0], s.fog[1], s.fog[2], s.fog[3]);
    }
    std::snprintf(text, sizeof(text),
                  "%s | z %d func %u write %d early %d | alpha %u %u %u %u %u | blend %u %u %u | cull %u | color %d | "
                  "lit %d amb %u mat %u | %u stages, %u texgens, %u channels | %s",
                  s.projection[0] == 0.0f ? "3D" : "2D", s.zEnable, s.zFunc, s.zUpdate, s.zBeforeTex, s.alphaComp[0],
                  s.alphaComp[1], s.alphaComp[2], s.alphaComp[3], s.alphaComp[4], s.blend[0], s.blend[1], s.blend[2],
                  s.cullMode, s.colorUpdate, c.lighting, c.ambSrc, c.matSrc, s.numTevStages, s.numTexGens, s.numChans,
                  fog);
    return text;
}

}  // namespace

void TraceDraw() { g_states[g_class][Describe()]++; }

void TraceFrame() {
    g_frame++;
    std::string order;
    for (const char* name : g_order) {
        order += order.empty() ? "" : ", ";
        order += name;
    }
    g_order.clear();
    if (!order.empty() && g_orders.insert(order).second) {
        std::fprintf(stderr, "[bins] order: %s\n", order.c_str());
    }
    if (g_frame % 600 == 0) {
        for (auto& [name, states] : g_states) {
            for (auto& [state, draws] : states) {
                if (draws != 0) {
                    std::fprintf(stderr, "[bins] %s: %d draws in 600 frames with %s\n", name.c_str(), draws,
                                 state.c_str());
                    draws = 0;
                }
            }
        }
    }
}

}  // namespace frontline::gx

extern "C" void NativeLinkBin(const void* bin) {
    using namespace frontline::gx;
    if (!g_traceBins) {
        return;
    }
    if (bin == nullptr) {
        g_class = "(no bin)";
        return;
    }
    g_class = ClassOf(bin);
    if (g_order.empty() || g_order.back() != g_class) {
        g_order.push_back(g_class);
    }
}
