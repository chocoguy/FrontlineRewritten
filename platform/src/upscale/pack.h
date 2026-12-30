// The file the upscaled textures are kept in: written once by the upscaler, a few at a time,
// and mapped by the game, which hands its blocks to the GPU as they are.
//
// Two files in a folder: textures.pack, the textures one after another, and textures.idx, a
// header and a record for each. Both only grow. A texture is on the disk before its record is
// written, so however the program ends (or the Mac loses power), what the index lists is whole:
// opening it again drops what comes after the last good record, and the work goes on from there.
// A third, textures.total, says how many there will be, for whoever asks how far it has got.
#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace frontline::upscale {

struct PackedTexture {
    uint64_t key;     // render::ContentKey of the texture it stands for
    uint64_t offset;  // in textures.pack
    uint32_t size;    // bytes, every level, largest first
    uint16_t width, height;
    uint8_t levels;
    uint8_t format;  // the writer's own number for what the bytes are
};

using PackIndex = std::unordered_map<uint64_t, PackedTexture>;

class PackWriter {
public:
    PackWriter() = default;
    ~PackWriter() { Close(); }
    PackWriter(const PackWriter&) = delete;
    PackWriter& operator=(const PackWriter&) = delete;

    // Opens the pack in `folder` to add to, or starts it. One made by another `recipe` (the
    // model and the rules, as a number) is started over. False if it can't be written, or
    // another copy of the app is at it.
    bool Open(const std::string& folder, uint32_t recipe);
    void Close();

    const PackIndex& Index() const { return m_index; }
    uint64_t Bytes() const { return m_end; }
    // How many textures it will have once all are done.
    void SetTotal(size_t textures);

    // Adds textures, all or none of them: `data[i]` is `textures[i]`'s, whose offset and size are
    // filled in. One that's there already is left out. False if the disk is full (what was
    // there stays good).
    bool Add(std::vector<PackedTexture> textures, const std::vector<std::vector<uint8_t>>& data);

private:
    std::string m_folder;
    int m_data = -1, m_records = -1;
    uint64_t m_end = 0;         // of the good part of textures.pack
    uint64_t m_recordsEnd = 0;  // and of textures.idx
    PackIndex m_index;
};

class PackReader {
public:
    PackReader() = default;
    ~PackReader() { Close(); }
    PackReader(const PackReader&) = delete;
    PackReader& operator=(const PackReader&) = delete;

    // False if there's none, or it's another recipe's.
    bool Open(const std::string& folder, uint32_t recipe);
    void Close();

    const PackIndex& Index() const { return m_index; }
    // Null if it has none for `key`. Good until Close.
    const PackedTexture* Find(uint64_t key) const;
    const uint8_t* Data(const PackedTexture& texture) const { return m_mapped + texture.offset; }

private:
    const uint8_t* m_mapped = nullptr;
    size_t m_size = 0;
    PackIndex m_index;
};

// What's in the pack in `folder`, all 0 if there's none (or it's another recipe's). `total`: 0 if
// it isn't known.
struct PackInfo {
    size_t textures, total;
    uint64_t bytes;
};
PackInfo InfoOf(const std::string& folder, uint32_t recipe);

// Deletes the pack in `folder`, and the folder if nothing else is in it.
void DeletePack(const std::string& folder);

}  // namespace frontline::upscale
