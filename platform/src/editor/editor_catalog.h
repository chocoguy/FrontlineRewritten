// What the disc's stages hold, for the editor's Imports window and pickers
// (I7 of the imports plan). Read straight from the disc folder's files on
// the host, so browsing never touches the game's memory; each stage is read
// once, on first use, then kept. On the display thread. FRONTLINE_EDITOR
// builds only.
//
// The formats are those tools/assets.py reads: level.viv (a C0FB archive),
// its levelfile.lfc (records of type 9 soldiers, 0xA props, 0x13 player
// guns), and weapbul_hard.dat (the weapon table, the same in every stage).
#pragma once

#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace frontline::editor::catalog {

// A soldier type (lfc type 9): its CRC (a placed soldier's kind, bpd 0x48)
// and its parts.
struct Soldier {
    uint32_t crc = 0;
    std::string body, uniform, face, faceTexture, headgear;  // headgear: "" for none
    std::string Describe() const;  // e.g. "BM16/BT10 face HT03, SideCapGermanKrieg"
};

// A player gun (lfc type 0x13): the first-person version of weapon `crc`.
struct PlayerGun {
    uint32_t crc = 0;
    std::string name, model;
};

// A static prop (lfc type 0xA).
struct Prop {
    uint32_t crc = 0;
    std::string mesh;
};

struct Stage {
    int mission = 0, stage = 0;
    bool ok = false;
    std::string error;
    std::vector<Soldier> soldiers;
    std::vector<PlayerGun> guns;
    std::vector<Prop> props;
    std::set<std::string> files;  // the archive's file names, lower case

    std::string Name() const { return std::to_string(mission) + "_" + std::to_string(stage); }
    bool Has(const std::string& file) const;  // case doesn't matter; a path's last part
    const Soldier* FindSoldier(uint32_t crc) const;
    const PlayerGun* FindGun(uint32_t crc) const;
    const Prop* FindProp(uint32_t crc) const;
};

// One weapon of the global table (weapbul_hard.dat): its type (the index a
// weapon import names), its CRC (what a soldier's gun fields hold, bpd 0x98,
// 0x9C, 0xA0), its enemy model (.msh, "" for none) and a readable name.
struct Weapon {
    int type = -1;
    uint32_t crc = 0;
    std::string model, name;
};

// The single-player stages on the disc (multiplayer's 7_x left out), in order.
const std::vector<std::pair<int, int>>& Stages();
// A stage's catalog, read the first time (ok false, with error, if it can't be).
const Stage& StageAt(int mission, int stage);
// The weapon table, with names from the stages' player guns where they have
// one (the first stage read takes a moment: it reads every stage's records).
const std::vector<Weapon>& Weapons();
const Weapon* WeaponByCrc(uint32_t crc);
const Weapon* WeaponByType(int type);
// The stages whose archive holds `file` (lower case or not).
std::vector<std::pair<int, int>> StagesWith(const std::string& file);

// zlib's CRC-32 of a name: an alias's or a composed type's CRC.
uint32_t Crc32(const std::string& text);

}  // namespace frontline::editor::catalog
