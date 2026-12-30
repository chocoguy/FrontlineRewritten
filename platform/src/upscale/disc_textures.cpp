// The disc's level textures (disc_textures.h). They are EA "SHPG" shape files: entries of a
// .viv (.gsh), named ones in a texture pack (.tpk), and unnamed ones inside meshes,
// compartments, props and level files, found by looking for "SHPG".
#include "disc_textures.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>

#include "archive/viv.h"
#include "render/content_key.h"
#include "render/texture_decode.h"

namespace frontline::upscale {
namespace {

using Bytes = std::vector<uint8_t>;

// (0 past the end, which no valid file asks for)
uint32_t Be(const Bytes& d, size_t at, int bytes) {
    uint32_t v = 0;
    for (int i = 0; i < bytes; i++) {
        v = v << 8 | (at + i < d.size() ? d[at + i] : 0);
    }
    return v;
}

std::string Lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    return s;
}

// A sky box's face, by its name.
bool IsSkyFace(const std::string& name) {
    static constexpr std::string_view kFaces[] = {"_bk", "_dn", "_fr", "_lf", "_rt", "_up"};
    const std::string n = Lower(name);
    return std::any_of(std::begin(kFaces), std::end(kFaces), [&](std::string_view f) { return n.ends_with(f); });
}

// Where one of a texture's copies was found, all together.
struct Uses {
    bool model = false;  // a model, a weapon, a sprite: seen up close
    bool world = false;  // level geometry, which tiles
    bool sky = false;
};

class Reader {
public:
    explicit Reader(std::vector<DiscTexture>* textures) : m_textures(textures) {}

    void ReadArchive(const std::filesystem::path& path) {
        for (const VivEntry& entry : ReadViv(path)) {
            const std::string name = Lower(entry.name);
            const size_t dot = name.rfind('.');
            const std::string kind = dot == std::string::npos ? "" : name.substr(dot);
            const std::string stem = name.substr(0, dot);
            if (kind == ".tpk" && entry.data.size() >= 16 && std::memcmp(entry.data.data(), "TPAC", 4) == 0) {
                ReadPack(entry.data);
            } else {
                Scan(entry.data, kind, stem);
            }
        }
    }

    // Once every copy has been seen: how much larger, and what's past the edges.
    void Decide() {
        for (size_t i = 0; i < m_textures->size(); i++) {
            DiscTexture& t = (*m_textures)[i];
            const Uses& uses = m_uses[i];
            t.scale = uses.model ? 4 : 2;
            t.edges = uses.sky ? Edges::kRepeat : uses.world && !uses.model ? Edges::kWrap : Edges::kMirror;
        }
    }

private:
    // A "TPAC" pack: the count at 4, a table of 16-byte names at the offset at 8, one of
    // records at the offset at 12. A record's first word is where its shape file is.
    void ReadPack(const Bytes& d) {
        const uint32_t count = Be(d, 4, 4), names = Be(d, 8, 4), records = Be(d, 12, 4);
        for (uint32_t i = 0; i < count && (size_t)names + (i + 1) * 16 <= d.size(); i++) {
            const char* name = reinterpret_cast<const char*>(&d[names + i * 16]);
            Add(d, Be(d, Be(d, records + i * 4, 4), 4), {.model = true, .sky = IsSkyFace({name, strnlen(name, 16)})});
        }
    }

    void Scan(const Bytes& d, const std::string& kind, const std::string& stem) {
        Uses uses = {.model = kind == ".msh" || kind == ".mpk" || kind == ".tpk", .world = kind == ".cpt" || kind == ".bpd"};
        static constexpr uint8_t kMagic[4] = {'S', 'H', 'P', 'G'};
        for (auto at = d.begin(); (at = std::search(at, d.end(), std::begin(kMagic), std::end(kMagic))) != d.end();) {
            const size_t offset = (size_t)(at - d.begin());
            if (kind == ".gsh" && offset == 0) {
                uses = {.model = true, .sky = IsSkyFace(stem)};
            }
            const size_t size = Add(d, offset, uses);
            at += (ptrdiff_t)std::max<size_t>(size, 4);
        }
    }

    // The shape file at `at`, if it's a valid one: its size, or 0. Its header has "SHPG", its
    // size (little-endian, unlike the rest) and, at 0x14, where its texture is: the format, the
    // palette's offset from there (0 for none), the size, and at 0x10 the texels.
    size_t Add(const Bytes& d, size_t at, const Uses& uses) {
        if (at + 0x28 > d.size() || std::memcmp(&d[at], "SHPG", 4) != 0) {
            return 0;
        }
        const size_t size = d[at + 4] | d[at + 5] << 8 | d[at + 6] << 16 | (size_t)d[at + 7] << 24;
        const size_t first = Be(d, at + 0x14, 4);
        if (size < 0x40 || size > d.size() - at || first < 0x18 || first > size - 0x10) {
            return 0;
        }
        const size_t shape = at + first, end = at + size;
        const uint32_t format = d[shape] - 0x10u;
        if (render::ShapeFormat(format) == 0) {
            return 0;
        }
        DiscTexture t = {.format = format, .width = Be(d, shape + 4, 2), .height = Be(d, shape + 6, 2)};
        const size_t texels = shape + 0x10, bytes = render::TextureLevelSize(format, t.width, t.height);
        const bool indexed = format == render::kTexC4 || format == render::kTexC8;
        const size_t palette = shape + Be(d, shape + 1, 3), most = format == render::kTexC4 ? 32 : 512;
        // (Its record has how many entries there are, at 4. Many have fewer than the format could.)
        const uint32_t count = indexed ? Be(d, palette + 4, 2) : 0;
        const size_t entries = std::min<size_t>((count + 7) / 8 * 16, most);
        if (t.width == 0 || t.height == 0 || bytes > end - texels ||
            (indexed && (palette == shape || count == 0 || palette + 0x10 + entries > end || d[palette] < 0x30 || d[palette] > 0x32))) {
            std::fprintf(stderr, "frontline: upscale: a %ux%u texture is cut short\n", t.width, t.height);
            return size;
        }
        t.paletteFormat = indexed ? d[palette] - 0x30u : 0;
        t.key = render::ContentKey(format, t.width, t.height, &d[texels], indexed ? &d[palette + 0x10] : nullptr,
                                   t.paletteFormat, count);
        const auto [known, isNew] = m_byKey.emplace(t.key, m_textures->size());
        if (isNew) {
            t.texels.assign(d.begin() + (ptrdiff_t)texels, d.begin() + (ptrdiff_t)(texels + bytes));
            if (indexed) {
                t.palette.assign(d.begin() + (ptrdiff_t)palette + 0x10, d.begin() + (ptrdiff_t)(palette + 0x10 + entries));
                t.palette.resize(most);
            }
            m_textures->push_back(std::move(t));
            m_uses.emplace_back();
        }
        Uses& all = m_uses[known->second];
        all.model |= uses.model, all.world |= uses.world, all.sky |= uses.sky;
        return size;
    }

    std::vector<DiscTexture>* m_textures;
    std::vector<Uses> m_uses;                       // beside m_textures
    std::unordered_map<uint64_t, size_t> m_byKey;  // to m_textures
};

}  // namespace

bool ReadDiscTextures(const std::filesystem::path& disc, std::vector<DiscTexture>* textures,
                      const std::atomic<bool>* stop) {
    namespace fs = std::filesystem;
    textures->clear();
    std::vector<fs::path> archives;
    for (char level = '1'; level <= '7'; level++) {
        std::error_code error;
        for (fs::recursive_directory_iterator it(disc / "files" / "DATA" / std::string(1, level), error), end;
             !error && it != end; it.increment(error)) {
            if (it->is_regular_file(error) && Lower(it->path().extension().string()) == ".viv") {
                archives.push_back(it->path());
            }
        }
    }
    std::sort(archives.begin(), archives.end());
    Reader reader(textures);
    for (const fs::path& path : archives) {
        if (stop != nullptr && stop->load(std::memory_order_relaxed)) {
            return false;
        }
        try {
            reader.ReadArchive(path);
        } catch (const std::out_of_range&) {
            std::fprintf(stderr, "frontline: upscale: %s is cut short\n", path.c_str());
        }
    }
    reader.Decide();
    return !textures->empty();
}

}  // namespace frontline::upscale
