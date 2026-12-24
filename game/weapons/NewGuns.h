// The player's guns that aren't on the disc: the carrot rifle (ROADMAP GPM8) and the
// Kar98k (GPM9), which on the disc only the enemies have.
//
// The disc has 45 weapon types (EWeaponTypes, the entries of weapbul_*.dat).
// Each of ours is one more, from kFirst on, with a slot of its own in
// CPlayerObject::m_weapons. It acts as one of the disc's guns (ActsAs): that
// one's numbers, hands, animations, scope and sounds, brought from a stage that
// has it as an import under a name of its own (world/imports/Imports.h). So a
// stage's real one stays as it is, beside ours.
//
// Code that asks what kind of gun a type is asks about ActsAs(type). Code that
// asks which gun it is (slots, ammo, saves) uses the type itself. The shell's
// tables (NUM_STAT_WEAPONS) are the disc's 45 and can't grow: kills count for the
// gun ours acts as, and ammo isn't carried from stage to stage.
//
// Ours looks like a model of ours (content/models), or the gun a soldier holds: the
// Kar98k is his KAR98.MSH, as it is on the disc, its bolt with the hand's, unless
// there's a kar98k.glb.
//
// Single player only. The carrot is there by its setting as the stage starts; the
// Kar98k always is, for the ones the enemies leave (weapons/GroundGuns.h).
#ifndef _GAME_NEWGUNS_H_
#define _GAME_NEWGUNS_H_

#include "types.h"

class CDMesh;
class CPlayerObject;
struct TLTResourceField;
struct WeaponProperties_struct;

namespace newguns {

enum {
    kFirst = 45,  // the disc's types are below it
    kCarrotRifle = kFirst,
    kKar98k,
    kSlots = 48,  // CPlayerObject::NUM_WEAPONS: room for three of ours
};

// A soldier's gun as the player's: its model, where that lies in the hands, and the
// parts of it that move with the bolt.
struct SoldiersGun {
    int type;  // his weapon's, whose shot it sounds like
    const char* model;
    float at[3];  // in "Weapon"
    const char* bolt;             // the joint
    float boltAt[3];              // where that is in "Weapon", closed
    float boltLow[3], boltHigh[3];  // the parts wholly in this box of the model
    const char* sights;  // content/models/<sights>.glb: what it lacks (tools/kar98k_sights.py)
};

struct Gun {
    int type;
    u32 crc;  // of its name in the code (tools/assets.py crc)
    const char* name;  // on the HUD
    int actsAs;
    u32 actsAsCrc;
    int from[2][2];  // the stage it's brought from, and the one for when that's played
    int (*wanted)(void);  // its setting; NULL: always there, and only for who takes one
    const char* model;  // content/models/<model>.glb (frontline/models.h)
    const char* joints[4];  // what the model can move with, of the gun's it acts as
    const SoldiersGun* soldiers;  // without that file; or NULL
};

// Gameloop_Init, after the stage's imports are read: which ones this stage has.
void LevelStart(int mission, int stage, bool multiplayer);
// This stage's gun with that CRC, or NULL.
const Gun* ByCrc(u32 crc);

// CAnimObjectFactory, with a mesh of its own whose arms (`arm`, by part) stay: puts its
// model in the hands. False if it can't be.
bool PutInHands(const Gun& gun, CDMesh* mesh, const bool* arm, u32 numParts);
// Its record, a copy of the gun's it acts as (world/LevelFile.h, type 0x13), as the
// stage's imports are made: no scope for the Kar98k.
void DressRecord(const Gun& gun, TLTResourceField* fields);

// The disc's type that `type` acts as; the disc's own are themselves.
int ActsAs(int type);

// CWeaponFactory::LoadWeaponParameters: how many entries after the disc's
// `count` the table needs, and filling them in, once the disc's are there.
int NumAdded(int count);
void AddProperties(WeaponProperties_struct* props, int count);

// CPlayerObject::Init, for a slot of ours just made: its ammo.
void Load(CPlayerObject* player, int type);
// Each frame of the player's in a stage with a story start, if he has a slot free
// (weapons/Slots.cpp): ours can be taken up once he has held a gun of the stage's
// own. So openings without one, and disguises, go as on the disc.
void Update(CPlayerObject* player);

// BIFunc_PlayAnimationOnOther: the state the Player script would play if it knew
// `type` as the gun it acts as. (It names three guns whose last round plays 8011,
// without working the bolt, instead of 8004.)
int FiringState(const CPlayerObject* player, int state, int type);

}  // namespace newguns

#endif
