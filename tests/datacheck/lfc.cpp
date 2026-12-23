// Reads levelfile.lfc with the layout of world/LevelFile.h (little-endian;
// field kinds 0 and 4 are string offsets).

#include "lfc.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>

#include "check.h"
#include "core/GameTypes.h"
#include "world/LevelFile.h"

namespace {

u32 Le32(const std::vector<uint8_t>& d, size_t at) {
    u32 v = 0;
    if (at + 4 <= d.size()) {
        std::memcpy(&v, &d[at], 4);
    }
    return v;
}

}  // namespace

std::string Lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    return s;
}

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
