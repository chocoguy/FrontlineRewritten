// Imported sounds (milestone I5): donor stages' gun and voice banks.
//
// Each stage's banks are one module bank per kind (GunBnk, VocBnk, ...), every
// stage's with the same bank id, all resolving against the one EventSystem.aem
// - but a bank's samples are its own (the same slot holds different samples
// in different stages), so a donor's bank loads whole, beside the stage's own,
// under a bank id of its own (0xF000 up), and the events of a borrowed thing
// are routed to it (SNDAEMS_NativeRoute, game/ea/snd/aems.h):
// - a weapon imported with a "from" stage: its fire (CWeapon::Fire's events 9
//   and 1) goes to that stage's GunBnk (GunRoute);
// - an imported or composed soldier type: its voice (event 8, from the
//   AEMSEvent built-in) goes to its voice stage's VocBnk (VoiceRoute). Only
//   2_1 and 3_3 have voice banks with more than a placeholder (their allies'),
//   so other stages' aren't loaded.
// Samples go to the emulated ARAM's sound half (8 MB; a stage's banks hold
// about 4-5 MB, a GunBnk about 0.5 MB). The donors go with the event system
// when the level's sounds are removed.

#include <stdio.h>
#include <string.h>

#include "ea/real.h"
#include "ea/snd/aems.h"
#include "ai/SoldierObject.h"
#include "weapons/PlayerWeaponObject.h"
#include "weapons/Weapon.h"
#include "world/LevelFile.h"
#include "world/imports/Imports.h"
#include "world/imports/ImportsInternal.h"

namespace frontline {
namespace imports {
namespace {

enum {
    kMaxBanks = 8,
    kFieldGunBank = 2,  // the sound settings resource (type 0xC)'s fields
    kFieldVoiceBank = 4,
    kSoundSettings = 0xC,
    kFirstBankId = 0xF000,
    kPlaceholderBank = 16 * 1024,  // VocBnk files this small hold one placeholder sample
};

struct Bank {
    int mission, stage, field;
    int donor;  // SNDAEMS_NativeAddDonor's, or -1 (couldn't load)
};
Bank g_banks[kMaxBanks];
int g_numBanks;

const char* FieldName(int field) {
    return field == kFieldGunBank ? "gun" : "voice";
}

void* BankAlloc(void*, int size, int) {
    return MEM_allocalign("Imported AEMS bank", size, 0x10, 0, 0x400);
}

// The donor number of stage <mission>_<stage>'s bank of `field`, loaded the
// first time; -1 if it can't be.
int DonorBank(int mission, int stage, int field) {
    for (int i = 0; i < g_numBanks; i++) {
        if (g_banks[i].mission == mission && g_banks[i].stage == stage && g_banks[i].field == field) {
            return g_banks[i].donor;
        }
    }
    if (g_numBanks == kMaxBanks) {
        fprintf(stderr, "[imports] more than %d donor sound banks; %d_%d's %s bank not loaded\n", (int)kMaxBanks,
                mission, stage, FieldName(field));
        return -1;
    }
    Bank& b = g_banks[g_numBanks++];
    b.mission = mission;
    b.stage = stage;
    b.field = field;
    b.donor = -1;
    const char* name = DonorString(mission, stage, kSoundSettings, field);
    if (name == NULL) {
        fprintf(stderr, "[imports] %d_%d names no %s bank\n", mission, stage, FieldName(field));
        return -1;
    }
    char path[0x100];
    snprintf(path, sizeof(path), "data\\%d\\%d_%d\\%s", mission, mission, stage, name);
    int size = 0;
    void* data = TLT_LoadFileNormal(path, &size, 0);
    if (data == NULL) {
        fprintf(stderr, "[imports] %s couldn't be read\n", path);
        return -1;
    }
    if (field == kFieldVoiceBank && size < kPlaceholderBank) {
        if (Tracing()) {
            fprintf(stderr, "[imports] %s holds only a placeholder; voices stay the stage's own\n", path);
        }
        TLT_CloseFile(data);
        return -1;
    }
    MODULEBANK* bank = (MODULEBANK*)data;
    AEMSBankHeaderFromBigEndian(bank);
    u16 fromId = bank->bankId;
    bank->bankId = (u16)(kFirstBankId + g_numBanks);
    int slot = SNDAEMS_addmodulebank(data, NULL, 0, BankAlloc);
    TLT_CloseFile(data);
    if (slot < 0) {
        fprintf(stderr, "[imports] %s couldn't be added (%d)\n", path, slot);
        return -1;
    }
    b.donor = SNDAEMS_NativeAddDonor(slot, fromId);
    if (Tracing()) {
        fprintf(stderr, "[imports] %s loaded as bank %04X (it was %d): donor %d\n", path, kFirstBankId + g_numBanks,
                fromId, b.donor);
    }
    return b.donor;
}

}  // namespace

void LoadSoundBanks() {
    g_numBanks = 0;
    int mission = 0;
    int stage = 0;
    CurrentStage(&mission, &stage);
    for (int i = 0; i < NumImports(); i++) {
        const NativeImport& im = ImportAt(i);
        if (im.kind == NATIVE_IMPORT_WEAPON && im.fromMission != 0 &&
            (im.fromMission != mission || im.fromStage != stage)) {
            DonorBank(im.fromMission, im.fromStage, kFieldGunBank);
        }
    }
    // Soldiers' voices: from the imported records (their CRCs as merged).
    for (LevelFileContentsStruct_* res = TLT_FindNextResourceByType((TLTResourceID)0x9, NULL); res != NULL;
         res = TLT_FindNextResourceByType((TLTResourceID)0x9, res)) {
        int m = 0;
        int s = 0;
        if (res->numFields > 14 && VoiceStageFor((u32)res->fields[14].value, &m, &s) && m != 0 &&
            (m != mission || s != stage)) {
            DonorBank(m, s, kFieldVoiceBank);
        }
    }
}

int GunRoute(int weaponType, u32 crc) {
    for (int i = 0; i < NumImports(); i++) {
        const NativeImport& im = ImportAt(i);
        if (im.kind == NATIVE_IMPORT_WEAPON && im.fromMission != 0 &&
            (im.weaponType == weaponType || (im.crc != 0 && im.crc == crc))) {
            for (int b = 0; b < g_numBanks; b++) {
                if (g_banks[b].field == kFieldGunBank && g_banks[b].mission == im.fromMission &&
                    g_banks[b].stage == im.fromStage) {
                    static int s_shots;
                    if (Tracing() && g_banks[b].donor >= 0 && (++s_shots <= 3 || s_shots % 50 == 0)) {
                        fprintf(stderr, "[imports] weapon type %d fires through %d_%d's gun bank (shot %d)\n",
                                weaponType, im.fromMission, im.fromStage, s_shots);
                    }
                    return g_banks[b].donor;
                }
            }
        }
    }
    return -1;
}

int ReloadRoute(CAnimObject* owner) {
    if (g_numBanks == 0 || owner == NULL) {
        return -1;
    }
    CWeapon* weapon = NULL;
    if (CPlayerWeaponObject* gun = owner->AsPlayerWeaponObject()) {
        weapon = gun->m_pWeapon;
    } else if (CSoldierObject* soldier = owner->AsSoldierObject()) {
        if (soldier->m_curWeapon >= 0 && soldier->m_curWeapon < SOLDIER_NUM_WEAPONS) {
            weapon = soldier->m_pWeapons[soldier->m_curWeapon];
        }
    }
    if (weapon == NULL || weapon->m_pProperties == NULL) {
        return -1;
    }
    return GunRoute(weapon->m_weaponType, weapon->m_pProperties->m_crc);
}

void RouteNextSound(int donor) {
    SNDAEMS_NativeRoute(donor);
}

int VoiceRoute(u32 kindCrc) {
    int m = 0;
    int s = 0;
    if (g_numBanks == 0 || !VoiceStageFor(kindCrc, &m, &s)) {
        return -1;
    }
    for (int b = 0; b < g_numBanks; b++) {
        if (g_banks[b].field == kFieldVoiceBank && g_banks[b].mission == m && g_banks[b].stage == s) {
            static int s_lines;
            if (Tracing() && g_banks[b].donor >= 0 && (++s_lines <= 3 || s_lines % 20 == 0)) {
                fprintf(stderr, "[imports] soldier type %08X speaks through %d_%d's voice bank (line %d)\n", kindCrc,
                        m, s, s_lines);
            }
            return g_banks[b].donor;
        }
    }
    return -1;
}

}  // namespace imports
}  // namespace frontline
