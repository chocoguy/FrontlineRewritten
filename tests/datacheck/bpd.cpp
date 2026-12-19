// Level property files (.bpd): every placed object's record, walked the way
// PatchUpAllPropertyData and LoadPropertyData walk it, through the game's own
// structs. The level editor's overlays (tools/bpd.py) rely on this layout.

#include "bpd.h"

#include <cmath>
#include <cstring>

#include "check.h"
#include "types.h"
#include "script/ScriptTypes.h"
#include "core/OffsetPtr.h"
#include "world/PropertyData.h"

namespace {

u32 Word(const u8* record, int offset) {
    u32 v;
    std::memcpy(&v, record + offset, 4);
    return v;
}

// A NUL-terminated printable name of at most 64 characters inside [p, end).
bool IsName(const u8* p, const u8* end) {
    for (int i = 0; i < 64 && p + i < end; i++) {
        if (p[i] == 0) {
            return i > 0;
        }
        if (p[i] < 32 || p[i] >= 127) {
            return false;
        }
    }
    return false;
}

}  // namespace

bool CheckBPD(const std::string& name, const std::vector<uint8_t>& file, BpdStats& stats) {
    auto* header = static_cast<BPDHeader*>(ArenaCopy(file));
    u8* base = (u8*)header;
    u8* end = base + file.size();
    CHECK(file.size() >= sizeof(BPDHeader), "%zu bytes", file.size());
    // The file is little-endian: the native EndianSwap(BPDHeader&) does nothing.
    CHECK(header->m_numProperties > 0 && header->m_numProperties <= MAX_TRIGGERS, "%d records (limit %d)",
          header->m_numProperties, MAX_TRIGGERS);
    offsetPtr(header->m_properties, (int)PTR_TO_ADDR(header));
    u8* record = header->m_properties;
    CHECK(record > base && record < end, "records at %#x", (u32)(record - base));

    for (int i = 0; i < header->m_numProperties; i++) {
        CHECK(record + sizeof(xyzProperty_Struct) <= end, "record %d at %#x past the end", i, (u32)(record - base));
        auto* prop = (xyzProperty_Struct*)record;
        auto* data = (TriggerObjectData_struct*)record;
        u32 size = prop->m_size;
        // Type 0 records are skipped by the game and may be shorter than the core.
        u32 smallest = prop->m_type == 0 ? 0x10 : 0x70;
        CHECK(size >= smallest && record + size <= end, "record %d: size %#x, type %u", i, size, prop->m_type);
        CHECK(prop->m_type <= 15 && (u32)data->m_type == prop->m_type, "record %d: type %u", i, prop->m_type);
        stats.types[prop->m_type]++;
        if (prop->m_type != 0) {
            const f32* q = data->m_orientation;
            f32 length = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
            CHECK(std::isfinite(data->m_position[0]) && std::isfinite(data->m_position[1]) &&
                      std::isfinite(data->m_position[2]),
                  "record %d: position", i);
            CHECK(std::fabs(length - 1.0f) < 1e-3f, "record %d: orientation length %f", i, length);
            CHECK(data->m_team <= 2, "record %d: team %u", i, data->m_team);
            // Record-relative offsets PatchUpCore turns into pointers.
            u32 script = Word(record, 0x40);
            if (script != 0) {
                CHECK(script < size && IsName(record + script, record + size), "record %d: script at %#x", i,
                      script);
                stats.scripts++;
            }
            u32 groups = Word(record, 0x44);
            if (groups != 0) {
                CHECK(groups + 4 <= size, "record %d: groups at %#x", i, groups);
                u32 count = Word(record, groups);
                CHECK(groups + 4 + count * 4 <= size, "record %d: %u groups", i, count);
                for (u32 g = 1; g < count; g++) {
                    CHECK(Word(record, groups + 4 * g) <= Word(record, groups + 4 * (g + 1)),
                          "record %d: groups not sorted", i);
                }
                stats.groups += count;
            }
        }
        record += size;
        stats.records++;
    }
    if (header->m_numProperties > stats.mostRecords) {
        stats.mostRecords = header->m_numProperties;
        stats.mostRecordsIn = name;
    }
    stats.files++;
    return true;
}
