// Cross-stage imports: the disc facts the framework rests on, checked over
// every level.viv (see imports.h). levelfile.lfc is read with the layout of
// world/LevelFile.h (little-endian; field kinds 0 and 4 are string offsets).

#include "imports.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>

#include "check.h"
#include "types.h"
#include "core/GameTypes.h"
#include "world/LevelFile.h"

namespace {

// Model record types and the field holding each one's CRC
// (anim/AnimObjectFactory.cpp, world/StaticObjectFactory.cpp).
constexpr int kSoldier = 0x9, kProp = 0xA, kGun = 0x13, kHier = 0x15;

int CrcField(int type) {
    switch (type) {
    case kSoldier:
        return 14;
    case kGun:
        return 7;
    case kProp:
    case kHier:
        return 1;
    default:
        return -1;
    }
}

const char* TypeName(int type) {
    switch (type) {
    case kSoldier:
        return "soldier";
    case kGun:
        return "gun";
    case kProp:
        return "prop";
    default:
        return "hier";
    }
}

// The tables every stage must hold in one version.
const char* const kGlobalTables[] = {"bsbifunc.dat",       "weapbul_easy.dat", "weapbul_medium.dat",
                                     "weapbul_hard.dat",   "weapbul_mp.dat",   "soldier.skl",
                                     "eventsystem.aem"};

std::string Lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    return s;
}

uint64_t Fnv(const std::vector<uint8_t>& d) {
    uint64_t h = 0xCBF29CE484222325ull;
    for (uint8_t b : d) {
        h = (h ^ b) * 0x100000001B3ull;
    }
    return h ^ d.size();
}

u32 Le32(const std::vector<uint8_t>& d, size_t at) {
    u32 v = 0;
    if (at + 4 <= d.size()) {
        std::memcpy(&v, &d[at], 4);
    }
    return v;
}

// A field: its string (lower case, a string field with a non-zero offset) or
// its number. An empty string field is 0, as the game reads it: stages differ
// in the kind they give an empty field.
struct Field {
    bool isString = false;
    std::string text;
    s32 value = 0;
};

struct Record {
    int type;
    std::vector<Field> fields;
};

bool ReadLfc(const std::vector<uint8_t>& lfc, std::vector<Record>& out) {
    CHECK(lfc.size() >= sizeof(TLTLevelContentsHeader), "levelfile.lfc is %zu bytes", lfc.size());
    CHECK((int)Le32(lfc, 0) == TLT_CONTENTS_VERSION && (int)Le32(lfc, 4) == TLT_CONTENTS_CHECKSUM,
          "levelfile.lfc version %u checksum %#x", Le32(lfc, 0), Le32(lfc, 4));
    u32 count = Le32(lfc, 8), table = Le32(lfc, 12);
    CHECK(table + (size_t)count * sizeof(LevelFileContentsStruct_) <= lfc.size(), "%u resources at %#x", count,
          table);
    for (u32 i = 0; i < count; i++) {
        size_t at = table + i * sizeof(LevelFileContentsStruct_);
        Record r;
        r.type = (int)Le32(lfc, at);
        u32 n = Le32(lfc, at + 4), fields = Le32(lfc, at + 8);
        CHECK(n < 256 && fields + (size_t)n * sizeof(TLTResourceField) <= lfc.size(), "resource %u: %u fields", i,
              n);
        for (u32 j = 0; j < n; j++) {
            Field f;
            int kind = (int)Le32(lfc, fields + j * 8);
            f.value = (s32)Le32(lfc, fields + j * 8 + 4);
            if ((kind == 0 || kind == 4) && f.value != 0) {
                CHECK((u32)f.value < lfc.size(), "resource %u field %u string at %#x", i, j, f.value);
                const char* s = reinterpret_cast<const char*>(&lfc[f.value]);
                f.text = Lower(std::string(s, strnlen(s, lfc.size() - f.value)));
                f.isString = true;
            }
            r.fields.push_back(f);
        }
        out.push_back(std::move(r));
    }
    return true;
}

std::string Text(const Record& r) {
    std::string s;
    for (const Field& f : r.fields) {
        s += f.isString ? "\"" + f.text + "\"" : std::to_string(f.value);
        s += ',';
    }
    return s;
}

// The model files a record names (as tools/assets.py record_files).
std::vector<std::string> RecordFiles(const Record& r) {
    std::vector<int> idx;
    switch (r.type) {
    case kSoldier:
        idx = {0, 1, 3, 7, 11, 12, 13};
        break;
    case kGun:
        idx = {0, 1, 2, 3, 4, 5};
        break;
    case kProp:
        idx = {0, 5};
        break;
    case kHier:
        if (!r.fields.empty() && !r.fields[0].isString) {
            for (int i = 0; i < r.fields[0].value && i < 64; i++) {
                idx.push_back(5 + 3 * i);
                idx.push_back(7 + 3 * i);
            }
        }
        break;
    }
    static const char* const kExtensions[] = {".dmf", ".msh", ".skl", ".cls", ".mvd", ".mpk", ".gsh", ".tpk"};
    std::vector<std::string> out;
    for (int i : idx) {
        if (i >= (int)r.fields.size() || !r.fields[i].isString) {
            continue;
        }
        std::string name = r.fields[i].text;
        size_t slash = name.find_last_of('\\');
        if (slash != std::string::npos) {
            name = name.substr(slash + 1);
        }
        for (const char* ext : kExtensions) {
            size_t n = std::strlen(ext);
            if (name.size() > n && name.compare(name.size() - n, n, ext) == 0) {
                out.push_back(name);
                break;
            }
        }
    }
    return out;
}

void Fail(const char* fmt, const std::string& a, const std::string& b) {
    std::printf("    FAIL imports: ");
    std::printf(fmt, a.c_str(), b.c_str());
    std::printf("\n");
    g_failures++;
}

}  // namespace

void AddImportsStage(const std::string& stage, const std::vector<VivEntry>& entries, ImportsStats& stats) {
    stats.stages++;
    std::set<std::string> names;
    const std::vector<uint8_t>* lfc = nullptr;
    for (const VivEntry& e : entries) {
        std::string name = Lower(e.name);
        bool first = names.insert(name).second;  // an archive can list a name twice
        if (name == "levelfile.lfc") {
            lfc = &e.data;
            continue;
        }
        uint64_t h = Fnv(e.data);
        auto [it, added] = stats.files.emplace(name, std::make_pair(h, stage));
        if (first) {
            stats.fileStages[name]++;
        }
        if (!added && it->second.first != h) {
            stats.differingFiles++;
            Fail("%s differs between stages (first in %s)", name + " in " + stage, it->second.second);
        }
    }
    for (const char* table : kGlobalTables) {
        if (!names.count(table)) {
            Fail("%s lacks %s", stage, table);
        }
    }
    if (lfc == nullptr) {
        Fail("%s has no %s", stage, "levelfile.lfc");
        return;
    }
    std::vector<Record> records;
    if (!ReadLfc(*lfc, records)) {
        std::printf("  in levelfile.lfc (%s)\n", stage.c_str());
        return;
    }
    std::set<std::pair<int, uint32_t>> seen;
    for (const Record& r : records) {
        int crcField = CrcField(r.type);
        if (crcField < 0 || crcField >= (int)r.fields.size() || r.fields[crcField].isString) {
            continue;
        }
        auto key = std::make_pair(r.type, (uint32_t)r.fields[crcField].value);
        std::string text = Text(r);
        auto [it, added] = stats.records.emplace(key, std::make_pair(text, stage));
        if (seen.insert(key).second) {
            stats.recordStages[key]++;
        }
        if (!added && it->second.first != text) {
            stats.differingRecords++;
            char crc[32];
            std::snprintf(crc, sizeof(crc), "%s %08X", TypeName(r.type), key.second);
            Fail("%s differs between stages (first in %s)", std::string(crc) + " in " + stage, it->second.second);
        }
        for (const std::string& file : RecordFiles(r)) {
            if (!names.count(file)) {
                stats.missingFiles++;
                Fail("%s names a file its archive lacks: %s", stage + " " + TypeName(r.type), file);
            }
        }
    }
}

void CheckImports(ImportsStats& stats) {
    long sharedFiles = 0, sharedRecords = 0;
    for (auto& [name, n] : stats.fileStages) {
        sharedFiles += n > 1;
    }
    for (auto& [key, n] : stats.recordStages) {
        sharedRecords += n > 1;
    }
    for (const char* table : kGlobalTables) {
        if (stats.fileStages[table] != stats.stages) {
            Fail("%s is in only some stages%s", table, "");
        }
    }
    std::printf("imports: %d stages; %zu file names (%ld shared, %ld differing); %zu model CRCs (%ld shared, "
                "%ld differing); %ld model files missing from their stage\n",
                stats.stages, stats.files.size(), sharedFiles, stats.differingFiles, stats.records.size(),
                sharedRecords, stats.differingRecords, stats.missingFiles);
}
