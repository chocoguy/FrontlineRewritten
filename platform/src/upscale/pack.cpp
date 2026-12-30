// The upscaled textures' file (pack.h).
#include "pack.h"

#include <fcntl.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <filesystem>

namespace frontline::upscale {
namespace {

constexpr uint64_t kAlign = 16;

struct Header {
    char magic[8];
    uint32_t recipe;
    uint32_t check;  // of what's before it
};
constexpr char kMagic[8] = {'F', 'R', 'H', 'D', 'P', 'A', 'K', '1'};

struct Record {
    uint64_t key, offset;
    uint32_t size;
    uint16_t width, height;
    uint8_t levels, format;
    uint8_t zero[2];
    uint32_t check;  // of what's before it
};
static_assert(sizeof(Header) == 16 && sizeof(Record) == 32);

// FNV-1a: a record that's half written, or zeros where there should be one, doesn't pass.
uint32_t Check(const void* data, size_t size) {
    uint32_t h = 0x811C9DC5u;
    for (size_t i = 0; i < size; i++) {
        h = (h ^ static_cast<const uint8_t*>(data)[i]) * 0x01000193u;
    }
    return h;
}

std::string DataPath(const std::string& folder) { return folder + "/textures.pack"; }
std::string RecordsPath(const std::string& folder) { return folder + "/textures.idx"; }
std::string TotalPath(const std::string& folder) { return folder + "/textures.total"; }

uint64_t SizeOf(int file) {
    struct stat s;
    return fstat(file, &s) == 0 ? (uint64_t)s.st_size : 0;
}

bool WriteAll(int file, const void* data, size_t size, uint64_t at) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    while (size != 0) {
        const ssize_t n = pwrite(file, p, std::min<size_t>(size, 1u << 30), (off_t)at);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n <= 0) {
            return false;
        }
        p += n, at += (uint64_t)n, size -= (size_t)n;
    }
    return true;
}

// What was written to `file` before now is on the disk before anything written after.
void Barrier(int file) {
    if (fcntl(file, F_BARRIERFSYNC) == -1) {
        fsync(file);
    }
}

// The index's good records, up to the first that isn't or whose texture isn't all there.
// False if it isn't this recipe's index. `dataEnd`: where the last one's texture ends.
bool ReadRecords(int file, uint32_t recipe, uint64_t dataSize, PackIndex* index, uint64_t* recordsEnd,
                 uint64_t* dataEnd) {
    std::vector<uint8_t> bytes(SizeOf(file));
    index->clear();
    *recordsEnd = sizeof(Header);
    *dataEnd = 0;
    if (bytes.size() < sizeof(Header) || pread(file, bytes.data(), bytes.size(), 0) != (ssize_t)bytes.size()) {
        return false;
    }
    Header header;
    std::memcpy(&header, bytes.data(), sizeof(header));
    if (std::memcmp(header.magic, kMagic, sizeof(kMagic)) != 0 || header.recipe != recipe ||
        header.check != Check(&header, offsetof(Header, check))) {
        return false;
    }
    for (size_t at = sizeof(Header); at + sizeof(Record) <= bytes.size(); at += sizeof(Record)) {
        Record r;
        std::memcpy(&r, &bytes[at], sizeof(r));
        if (r.check != Check(&r, offsetof(Record, check)) || r.offset < *dataEnd || r.offset > dataSize ||
            r.size > dataSize - r.offset) {
            break;
        }
        (*index)[r.key] = {r.key, r.offset, r.size, r.width, r.height, r.levels, r.format};
        *dataEnd = r.offset + r.size;
        *recordsEnd = at + sizeof(Record);
    }
    return true;
}

}  // namespace

bool PackWriter::Open(const std::string& folder, uint32_t recipe) {
    Close();
    m_folder = folder;
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    m_records = open(RecordsPath(folder).c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (m_records < 0 || flock(m_records, LOCK_EX | LOCK_NB) != 0) {
        Close();
        return false;
    }
    m_data = open(DataPath(folder).c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (m_data < 0) {
        Close();
        return false;
    }
    if (!ReadRecords(m_records, recipe, SizeOf(m_data), &m_index, &m_recordsEnd, &m_end)) {
        Header header = {};
        std::memcpy(header.magic, kMagic, sizeof(kMagic));
        header.recipe = recipe;
        header.check = Check(&header, offsetof(Header, check));
        if (ftruncate(m_records, 0) != 0 || !WriteAll(m_records, &header, sizeof(header), 0)) {
            Close();
            return false;
        }
    }
    if (ftruncate(m_records, (off_t)m_recordsEnd) != 0 || ftruncate(m_data, (off_t)m_end) != 0) {
        Close();
        return false;
    }
    return true;
}

void PackWriter::Close() {
    if (m_data >= 0) {
        close(m_data);
    }
    if (m_records >= 0) {
        close(m_records);  // (and lets go of the lock)
    }
    m_data = m_records = -1;
    m_end = m_recordsEnd = 0;
    m_index.clear();
}

void PackWriter::SetTotal(size_t textures) {
    if (FILE* f = m_data >= 0 ? std::fopen(TotalPath(m_folder).c_str(), "w") : nullptr) {
        std::fprintf(f, "%zu\n", textures);
        std::fclose(f);
    }
}

bool PackWriter::Add(std::vector<PackedTexture> textures, const std::vector<std::vector<uint8_t>>& data) {
    if (m_data < 0 || textures.size() != data.size()) {
        return false;
    }
    std::vector<uint8_t> bytes;
    std::vector<Record> records;
    std::vector<PackedTexture> added;
    const uint64_t start = (m_end + kAlign - 1) / kAlign * kAlign;
    for (size_t i = 0; i < textures.size(); i++) {
        PackedTexture& t = textures[i];
        const bool twice = std::any_of(added.begin(), added.end(), [&](const PackedTexture& a) { return a.key == t.key; });
        if (twice || m_index.count(t.key) != 0) {
            continue;
        }
        bytes.resize((bytes.size() + kAlign - 1) / kAlign * kAlign);
        t.offset = start + bytes.size();
        t.size = (uint32_t)data[i].size();
        bytes.insert(bytes.end(), data[i].begin(), data[i].end());
        Record r = {t.key, t.offset, t.size, t.width, t.height, t.levels, t.format, {}, 0};
        r.check = Check(&r, offsetof(Record, check));
        records.push_back(r);
        added.push_back(t);
    }
    if (records.empty()) {
        return true;
    }
    if (!WriteAll(m_data, bytes.data(), bytes.size(), start)) {
        ftruncate(m_data, (off_t)m_end);
        return false;
    }
    Barrier(m_data);
    if (!WriteAll(m_records, records.data(), records.size() * sizeof(Record), m_recordsEnd)) {
        ftruncate(m_records, (off_t)m_recordsEnd);
        ftruncate(m_data, (off_t)m_end);
        return false;
    }
    m_end = start + bytes.size();
    m_recordsEnd += records.size() * sizeof(Record);
    for (const PackedTexture& t : added) {
        m_index[t.key] = t;
    }
    return true;
}

bool PackReader::Open(const std::string& folder, uint32_t recipe) {
    Close();
    const int records = open(RecordsPath(folder).c_str(), O_RDONLY | O_CLOEXEC);
    const int data = open(DataPath(folder).c_str(), O_RDONLY | O_CLOEXEC);
    uint64_t recordsEnd = 0, dataEnd = 0;
    bool ok = records >= 0 && data >= 0 && ReadRecords(records, recipe, SizeOf(data), &m_index, &recordsEnd, &dataEnd);
    if (ok && dataEnd != 0) {
        void* mapped = mmap(nullptr, dataEnd, PROT_READ, MAP_PRIVATE, data, 0);
        ok = mapped != MAP_FAILED;
        m_mapped = ok ? static_cast<const uint8_t*>(mapped) : nullptr;
        m_size = ok ? dataEnd : 0;
    }
    if (records >= 0) {
        close(records);
    }
    if (data >= 0) {
        close(data);
    }
    if (!ok) {
        m_index.clear();
    }
    return ok;
}

void PackReader::Close() {
    if (m_mapped != nullptr) {
        munmap(const_cast<uint8_t*>(m_mapped), m_size);
    }
    m_mapped = nullptr;
    m_size = 0;
    m_index.clear();
}

const PackedTexture* PackReader::Find(uint64_t key) const {
    const auto it = m_index.find(key);
    return it != m_index.end() ? &it->second : nullptr;
}

PackInfo InfoOf(const std::string& folder, uint32_t recipe) {
    PackReader pack;
    if (!pack.Open(folder, recipe)) {
        return {};
    }
    PackInfo info = {pack.Index().size(), 0, 0};
    if (FILE* f = std::fopen(TotalPath(folder).c_str(), "r")) {
        if (std::fscanf(f, "%zu", &info.total) != 1) {
            info.total = 0;
        }
        std::fclose(f);
    }
    for (const auto& [key, t] : pack.Index()) {
        info.bytes = std::max(info.bytes, t.offset + t.size);
    }
    return info;
}

void DeletePack(const std::string& folder) {
    unlink(RecordsPath(folder).c_str());  // (first: without it the rest is nothing)
    unlink(DataPath(folder).c_str());
    unlink(TotalPath(folder).c_str());
    rmdir(folder.c_str());  // (only if it's empty)
}

}  // namespace frontline::upscale
