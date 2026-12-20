// What the disc's stages hold (editor_catalog.h).

#include "editor/editor_catalog.h"

#if FRONTLINE_EDITOR

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <map>

#include "os/os_internal.h"

namespace frontline::editor::catalog {
namespace {

constexpr uint32_t kResSoldier = 0x9, kResProp = 0xA, kResGun = 0x13;

std::string Lower(std::string s) {
    for (char& c : s) {
        c = (char)std::tolower((unsigned char)c);
    }
    return s;
}

// A path's last part ("data\\1\\1_2\\BM16.dmf" -> "BM16.dmf").
std::string LastPart(const std::string& path) {
    size_t at = path.find_last_of("\\/");
    return at == std::string::npos ? path : path.substr(at + 1);
}

std::string Stem(const std::string& path) {
    std::string s = LastPart(path);
    size_t dot = s.rfind('.');
    return dot == std::string::npos ? s : s.substr(0, dot);
}

uint32_t Be(const uint8_t* p, int n) {
    uint32_t v = 0;
    for (int i = 0; i < n; i++) {
        v = v << 8 | p[i];
    }
    return v;
}

uint32_t Le32(const std::vector<uint8_t>& d, size_t at) {
    if (at + 4 > d.size()) {
        return 0;
    }
    return (uint32_t)d[at] | (uint32_t)d[at + 1] << 8 | (uint32_t)d[at + 2] << 16 | (uint32_t)d[at + 3] << 24;
}

int16_t Le16(const std::vector<uint8_t>& d, size_t at) {
    if (at + 2 > d.size()) {
        return 0;
    }
    return (int16_t)((uint16_t)d[at] | (uint16_t)d[at + 1] << 8);
}

// An archive's directory: name (lower case) -> (offset, size).
struct Archive {
    int fd = -1;
    std::map<std::string, std::pair<uint32_t, uint32_t>> entries;
    ~Archive() {
        if (fd >= 0) {
            close(fd);
        }
    }
    bool Read(const std::string& name, std::vector<uint8_t>& out) const {
        auto it = entries.find(Lower(name));
        if (it == entries.end()) {
            return false;
        }
        out.resize(it->second.second);
        return pread(fd, out.data(), out.size(), it->second.first) == (ssize_t)out.size();
    }
};

bool OpenArchive(int mission, int stage, Archive& a, std::string& error) {
    char path[64];
    std::snprintf(path, sizeof(path), "data/%d/%d_%d/level.viv", mission, mission, stage);
    const char* host = frontline::os::DiscHostPath(path);
    if (host == nullptr) {
        error = std::string("the disc has no ") + path;
        return false;
    }
    a.fd = open(host, O_RDONLY);
    struct stat st;
    if (a.fd < 0 || fstat(a.fd, &st) != 0) {
        error = std::string("can't open ") + host;
        return false;
    }
    // The directory ends before the first file's data; read more until it fits.
    for (size_t want = 64 * 1024;; want *= 2) {
        std::vector<uint8_t> head(std::min<size_t>(want, (size_t)st.st_size));
        if (pread(a.fd, head.data(), head.size(), 0) != (ssize_t)head.size() || head.size() < 6 || head[0] != 0xC0 ||
            head[1] != 0xFB) {
            error = std::string(host) + " isn't a C0FB archive";
            return false;
        }
        const uint32_t count = Be(&head[4], 2);
        size_t at = 6;
        bool fits = true;
        a.entries.clear();
        for (uint32_t i = 0; i < count && fits; i++) {
            if (at + 6 > head.size()) {
                fits = false;
                break;
            }
            const uint32_t off = Be(&head[at], 3), size = Be(&head[at + 3], 3);
            at += 6;
            const uint8_t* end = (const uint8_t*)std::memchr(&head[at], 0, head.size() - at);
            if (end == nullptr) {
                fits = false;
                break;
            }
            std::string name((const char*)&head[at], (size_t)(end - &head[at]));
            at += name.size() + 1;
            a.entries.emplace(Lower(name), std::make_pair(off, size));
        }
        if (fits) {
            return true;
        }
        if (head.size() == (size_t)st.st_size) {
            error = std::string(host) + ": a broken directory";
            return false;
        }
    }
}

// The records of a levelfile.lfc: (type, fields), a string field as text
// and the rest as a number (an empty string reads as 0, as the game reads it).
struct Field {
    bool text = false;
    int32_t value = 0;
    std::string str;
};
struct Record {
    uint32_t type;
    std::vector<Field> fields;
    std::string Str(size_t i) const { return i < fields.size() && fields[i].text ? fields[i].str : ""; }
    uint32_t Num(size_t i) const { return i < fields.size() && !fields[i].text ? (uint32_t)fields[i].value : 0; }
};

bool ReadRecords(const std::vector<uint8_t>& lfc, std::vector<Record>& out, std::string& error) {
    if (Le32(lfc, 0) != 1) {
        error = "levelfile.lfc isn't version 1";
        return false;
    }
    const uint32_t count = Le32(lfc, 8), table = Le32(lfc, 12);
    for (uint32_t i = 0; i < count; i++) {
        const size_t r = table + (size_t)i * 12;
        if (r + 12 > lfc.size()) {
            error = "levelfile.lfc is cut short";
            return false;
        }
        Record rec;
        rec.type = Le32(lfc, r);
        const uint32_t n = Le32(lfc, r + 4), fields = Le32(lfc, r + 8);
        for (uint32_t j = 0; j < n && fields + (size_t)j * 8 + 8 <= lfc.size(); j++) {
            Field f;
            const uint32_t kind = Le32(lfc, fields + (size_t)j * 8);
            f.value = (int32_t)Le32(lfc, fields + (size_t)j * 8 + 4);
            if ((kind == 0 || kind == 4) && f.value > 0 && (size_t)f.value < lfc.size()) {
                const char* s = (const char*)&lfc[(size_t)f.value];
                f.str.assign(s, strnlen(s, lfc.size() - (size_t)f.value));
                f.text = true;
            }
            rec.fields.push_back(std::move(f));
        }
        out.push_back(std::move(rec));
    }
    return true;
}

std::map<int, Stage>& Cache() {
    static std::map<int, Stage> cache;
    return cache;
}

std::vector<uint8_t>& WeaponTable() {
    static std::vector<uint8_t> table;
    return table;
}

void Load(Stage& s) {
    Archive a;
    if (!OpenArchive(s.mission, s.stage, a, s.error)) {
        return;
    }
    for (const auto& [name, where] : a.entries) {
        s.files.insert(name);
    }
    std::vector<uint8_t> lfc;
    if (!a.Read("levelfile.lfc", lfc)) {
        s.error = "no levelfile.lfc";
        return;
    }
    std::vector<Record> records;
    if (!ReadRecords(lfc, records, s.error)) {
        return;
    }
    for (const Record& r : records) {
        if (r.type == kResSoldier) {
            Soldier x;
            x.crc = r.Num(14);
            x.body = r.Str(1);
            x.uniform = r.Str(2);
            x.face = r.Str(3);
            x.faceTexture = r.Str(4);
            x.headgear = r.Str(7);
            if (x.crc != 0 && s.FindSoldier(x.crc) == nullptr) {
                s.soldiers.push_back(x);
            }
        } else if (r.type == kResGun) {
            PlayerGun g;
            g.crc = r.Num(7);
            g.name = r.Str(6);
            g.model = r.Str(1);
            if (g.crc != 0 && s.FindGun(g.crc) == nullptr) {
                s.guns.push_back(g);
            }
        } else if (r.type == kResProp) {
            Prop p;
            p.crc = r.Num(1);
            p.mesh = r.Str(0);
            if (p.crc != 0 && !p.mesh.empty() && s.FindProp(p.crc) == nullptr) {
                s.props.push_back(p);
            }
        }
    }
    auto by = [](const std::string& a, const std::string& b) { return Lower(a) < Lower(b); };
    std::sort(s.soldiers.begin(), s.soldiers.end(),
              [&](const Soldier& a, const Soldier& b) { return by(a.Describe(), b.Describe()); });
    std::sort(s.guns.begin(), s.guns.end(), [&](const PlayerGun& a, const PlayerGun& b) { return by(a.name, b.name); });
    std::sort(s.props.begin(), s.props.end(),
              [&](const Prop& a, const Prop& b) { return by(LastPart(a.mesh), LastPart(b.mesh)); });
    if (WeaponTable().empty()) {
        a.Read("weapbul_hard.dat", WeaponTable());
    }
    s.ok = true;
}

// Weapons no stage has a player gun for (tools/weapon_survey.py's EXPECTED).
const char* KnownName(int type) {
    switch (type) {
    case 18: return "Thompson (allies)";
    case 19: return "MP40 (enemies)";
    case 26: return "MG42 (MG nests)";
    case 27: return "MG42 (player's mounts)";
    case 28: return "Shotgun (enemies)";
    case 43: return "Browning .30 (MGGun1 mount)";
    default: return nullptr;
    }
}

}  // namespace

std::string Soldier::Describe() const {
    std::string hg = headgear.empty() ? "no headgear" : Stem(headgear);
    if (size_t u = hg.find('_'); u != std::string::npos && !headgear.empty()) {
        hg = hg.substr(u + 1);
    }
    return (body.empty() ? std::string("?") : Stem(body)) + "/" + (uniform.empty() ? "-" : uniform) + " face " +
           (faceTexture.empty() ? "-" : faceTexture) + ", " + hg;
}

bool Stage::Has(const std::string& file) const { return files.count(Lower(LastPart(file))) != 0; }

const Soldier* Stage::FindSoldier(uint32_t crc) const {
    for (const Soldier& x : soldiers) {
        if (x.crc == crc) {
            return &x;
        }
    }
    return nullptr;
}

const PlayerGun* Stage::FindGun(uint32_t crc) const {
    for (const PlayerGun& g : guns) {
        if (g.crc == crc) {
            return &g;
        }
    }
    return nullptr;
}

const Prop* Stage::FindProp(uint32_t crc) const {
    for (const Prop& p : props) {
        if (p.crc == crc) {
            return &p;
        }
    }
    return nullptr;
}

const std::vector<std::pair<int, int>>& Stages() {
    static std::vector<std::pair<int, int>> stages;
    static bool listed = false;
    if (!listed) {
        listed = true;
        for (int m = 1; m <= 9; m++) {
            for (int s = 1; s <= 9; s++) {
                char path[64];
                std::snprintf(path, sizeof(path), "data/%d/%d_%d/level.viv", m, m, s);
                if (m != 7 && frontline::os::DiscHostPath(path) != nullptr) {
                    stages.emplace_back(m, s);
                }
            }
        }
    }
    return stages;
}

const Stage& StageAt(int mission, int stage) {
    auto& cache = Cache();
    const int key = mission * 16 + stage;
    auto it = cache.find(key);
    if (it == cache.end()) {
        it = cache.emplace(key, Stage()).first;
        it->second.mission = mission;
        it->second.stage = stage;
        Load(it->second);
    }
    return it->second;
}

const std::vector<Weapon>& Weapons() {
    static std::vector<Weapon> weapons;
    static bool read = false;
    if (read) {
        return weapons;
    }
    read = true;
    std::map<uint32_t, std::string> gunNames;
    for (const auto& [m, s] : Stages()) {
        for (const PlayerGun& g : StageAt(m, s).guns) {
            gunNames.emplace(g.crc, g.name);
        }
    }
    const std::vector<uint8_t>& d = WeaponTable();
    if (d.size() < 12) {
        return weapons;
    }
    const int total = (int)Le32(d, 0) + (int)Le32(d, 4) + (int)Le32(d, 8);
    size_t at = 0xC;
    for (int i = 0; i < total && at + 4 <= d.size(); i++) {
        const int kind = Le16(d, at), type = Le16(d, at + 2);
        const size_t p = at + 4;
        if (kind == 1) {
            Weapon w;
            w.type = type;
            w.crc = Le32(d, p);
            if (p + 0x28 <= d.size()) {
                const char* model = (const char*)&d[p + 0x14];
                w.model.assign(model, strnlen(model, 0x14));
            }
            auto named = gunNames.find(w.crc);
            if (named != gunNames.end() && !named->second.empty()) {
                w.name = named->second;
            } else if (const char* known = KnownName(type)) {
                w.name = known;
            } else if (!w.model.empty()) {
                w.name = Stem(w.model);
            } else {
                w.name = "type " + std::to_string(type);
            }
            weapons.push_back(w);
            at += 0x54;
        } else if (kind == 2) {
            at += 0x44;
        } else if (kind == 3) {
            at += 0x50;
        } else {
            break;
        }
    }
    std::sort(weapons.begin(), weapons.end(), [](const Weapon& a, const Weapon& b) { return a.type < b.type; });
    return weapons;
}

const Weapon* WeaponByCrc(uint32_t crc) {
    for (const Weapon& w : Weapons()) {
        if (w.crc == crc) {
            return &w;
        }
    }
    return nullptr;
}

const Weapon* WeaponByType(int type) {
    for (const Weapon& w : Weapons()) {
        if (w.type == type) {
            return &w;
        }
    }
    return nullptr;
}

std::vector<std::pair<int, int>> StagesWith(const std::string& file) {
    std::vector<std::pair<int, int>> out;
    if (file.empty()) {
        return out;
    }
    for (const auto& [m, s] : Stages()) {
        if (StageAt(m, s).Has(file)) {
            out.emplace_back(m, s);
        }
    }
    return out;
}

uint32_t Crc32(const std::string& text) {
    uint32_t crc = 0xFFFFFFFFu;
    for (unsigned char c : text) {
        crc ^= c;
        for (int k = 0; k < 8; k++) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1)));
        }
    }
    return ~crc;
}

}  // namespace frontline::editor::catalog

#endif  // FRONTLINE_EDITOR
