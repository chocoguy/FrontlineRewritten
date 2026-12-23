// Compartments: how a stage's list, its archive and its loaders fit together
// (see compartments.h). What's in the files is checked in main.cpp.

#include "compartments.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "check.h"
#include "lfc.h"
#include "types.h"
#include "world/Compartment.h"
#include "world/LevelFile.h"
#include "world/PropertyData.h"

namespace {

// Placed objects of this class load compartments (world/ProximityTrigger.cpp).
constexpr u32 kLoaderCRC = 0x4D078F23;
constexpr int kLoaderNumbers = 0x34;

template <class T>
bool Read(const std::vector<uint8_t>& d, size_t at, T& value) {
    if (at + sizeof(T) > d.size()) {
        return false;
    }
    std::memcpy(&value, &d[at], sizeof(T));
    return true;
}

bool HasExtension(const std::string& name, const char* extension) {
    return name.size() > 4 && name.compare(name.size() - 4, 4, extension) == 0;
}

// Field 0 is the file, field 1 twice the number, plus one for the geometry
// (GetCompartmentCDBNameFromIndex).
bool AddList(const std::vector<uint8_t>& lfc, CompartmentsStage& stage) {
    std::vector<Record> records;
    if (!ReadLfc(lfc, records)) {
        return false;
    }
    for (const Record& r : records) {
        if (r.type != TLT_RESOURCE_COMPARTMENT) {
            continue;
        }
        CHECK(r.fields.size() >= 2 && r.fields[0].isString && !r.fields[1].isString && r.fields[1].value >= 0,
              "a compartment without a name or a number");
        const int value = r.fields[1].value;
        CHECK(stage.names[value & 1].emplace(value / 2, r.fields[0].text).second, "two files for %d", value);
    }
    return true;
}

bool AddLoaders(const std::vector<uint8_t>& bpd, CompartmentsStage& stage) {
    u32 at = 0, count = 0;
    CHECK(Read(bpd, offsetof(BPDHeader, m_properties), at) && Read(bpd, offsetof(BPDHeader, m_numProperties), count),
          "%zu bytes", bpd.size());
    for (u32 i = 0; i < count; i++) {
        u32 crc, size;
        CHECK(Read(bpd, at, crc) && Read(bpd, at + 4, size) && size >= 0x10, "record %u", i);
        if (crc == kLoaderCRC) {
            s16 four[4];
            CHECK(Read(bpd, at + kLoaderNumbers, four), "loader %u is cut short", i);
            stage.loaders.emplace_back(four, four + 4);
        }
        at += size;
    }
    return true;
}

bool CheckStage(const CompartmentsStage& stage) {
    const int count = (int)stage.names[0].size();
    CHECK(count > 0 && count <= CPT_MAX_COMPARTMENTS, "%d compartments", count);
    for (int half = 0; half < 2; half++) {
        CHECK((int)stage.names[half].size() == count, "%d of %d files", (int)stage.names[half].size(), count);
        for (int i = 0; i < count; i++) {
            auto it = stage.names[half].find(i);
            CHECK(it != stage.names[half].end(), "the numbers skip %d", i);
            auto file = stage.swaps.find(it->second);
            CHECK(file != stage.swaps.end(), "%s isn't in comp.viv", it->second.c_str());
            CHECK(file->second <= CPT_MAX_TEXSWAPS, "%d texture swaps in %s", file->second, it->second.c_str());
        }
    }
    // Every stage starts with 0-3 (g_idSet).
    CHECK(count >= 4, "%d compartments, and a stage starts with four", count);
    for (const std::vector<int>& four : stage.loaders) {
        for (int n : four) {
            CHECK(n >= 0 && n < count, "a loader names %d of %d", n, count);
        }
    }
    return true;
}

}  // namespace

void AddCompartments(const std::string& name, const std::vector<VivEntry>& entries, CompartmentsStats& stats) {
    CompartmentsStage& stage = stats[name];
    for (const VivEntry& e : entries) {
        const std::string file = Lower(e.name);
        bool ok = true;
        if (file == "levelfile.lfc") {
            ok = AddList(e.data, stage);
        } else if (HasExtension(file, ".bpd")) {
            ok = AddLoaders(e.data, stage);
        } else if (HasExtension(file, ".cdb")) {
            stage.swaps[file] = 0;
        } else if (HasExtension(file, ".cpt")) {
            u32 count = 0;
            Read(e.data, offsetof(CPTHeader, m_numTexSwaps), count);
            stage.swaps[file] = (int)__builtin_bswap32(count);
        }
        if (!ok) {
            std::printf("  in %s (%s)\n", file.c_str(), name.c_str());
        }
    }
}

void CheckCompartments(const CompartmentsStats& stats) {
    size_t total = 0, most = 0, loaders = 0;
    int swaps = 0;
    std::string mostIn;
    for (auto& [name, stage] : stats) {
        if (!CheckStage(stage)) {
            std::printf("  in the compartments of %s\n", name.c_str());
        }
        const size_t count = stage.names[0].size();
        total += count;
        loaders += stage.loaders.size();
        if (count > most) {
            most = count;
            mostIn = name;
        }
        for (auto& [file, n] : stage.swaps) {
            swaps = std::max(swaps, n);
        }
    }
    std::printf("compartments: %zu stages, %zu compartments (most %zu, in %s; limit %d), %zu loaders, at most %d "
                "texture swaps in one (limit %d)\n",
                stats.size(), total, most, mostIn.c_str(), CPT_MAX_COMPARTMENTS, loaders, swaps, CPT_MAX_TEXSWAPS);
}
