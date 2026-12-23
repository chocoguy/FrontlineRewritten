// Imported sounds (milestone I5): donor stages' gun and voice banks; and the
// stage's own speech banks (E5.5).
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
// - a speech import (NATIVE_IMPORT_SPEECH, added by the speech director): a
//   stage's ScrBnk (about 2 MB) or one of its Load<n>.abk banks (about 300
//   KB), whose lines are event 7's categories 1 and 2 (SpeechRoute).
// - the stage's own Load<n>.abk banks, all of them. The game had one slot for
//   these and read the bank a script wanted from the disc during play. Their
//   file's bank id is the same (4014), which no loaded bank keeps, so their
//   events (14 and 15) play only where they're routed: to the bank a script
//   took last (UseSpeechBank, audio/Sound.cpp), or to the one a line or the
//   speech director chose.
// Samples go to the emulated ARAM's sound pool (56 MB of 64 since S0; a
// stage's banks hold about 4-5 MB). The donors go with the event system when
// the level's sounds are removed.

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
    kMaxBanks = 40,     // as AEMS_MAXDONORS (saems.c); the bank slots allow 40 beside a stage's 8
    kFieldGunBank = 2,  // the sound settings resource (type 0xC)'s fields
    kFieldVoiceBank = 4,
    kFieldScriptBank = 5,
    kLoadBank = 100,    // field 100 + n: Load<n>.abk (no field names it)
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
int g_ownLoadBanks;  // the stage's Load<n>.abk, from Load1 on

// As the game named them.
void LoadBankPath(char* path, int size, int mission, int stage, int n) {
    snprintf(path, size, "data\\%d\\%d_%d\\%d%dload%d.abk", mission, mission, stage, mission, stage, n);
}

const char* FieldName(int field) {
    return field == kFieldGunBank ? "gun" : field == kFieldVoiceBank ? "voice" : field == kFieldScriptBank ? "script" : "load";
}

int g_kept;  // main memory the last donor bank kept (its modules; the samples go to ARAM)

void* BankAlloc(void*, int size, int) {
    g_kept += size;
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
    char path[0x100];
    if (field >= kLoadBank) {
        LoadBankPath(path, sizeof(path), mission, stage, field - kLoadBank);
    } else {
        const char* name = DonorString(mission, stage, kSoundSettings, field);
        if (name == NULL) {
            fprintf(stderr, "[imports] %d_%d names no %s bank\n", mission, stage, FieldName(field));
            return -1;
        }
        snprintf(path, sizeof(path), "data\\%d\\%d_%d\\%s", mission, mission, stage, name);
    }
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
    g_kept = 0;
    // The sound thread may be running (a bank loaded mid-level, by the editor).
    SNDSYS_entercritical();
    int slot = SNDAEMS_addmodulebank(data, NULL, 0, BankAlloc);
    if (slot >= 0) {
        b.donor = SNDAEMS_NativeAddDonor(slot, fromId);
    }
    SNDSYS_leavecritical();
    TLT_CloseFile(data);
    if (slot < 0) {
        fprintf(stderr, "[imports] %s couldn't be added (%d)\n", path, slot);
        return -1;
    }
    if (Tracing()) {
        fprintf(stderr, "[imports] %s (%d KB, %d KB kept in main memory) loaded as bank %04X (it was %d): donor %d, modules",
                path, size / 1024, g_kept / 1024, kFirstBankId + g_numBanks, fromId, b.donor);
        MODULEBANK* added = sndaems.banks[slot];
        for (int m = 0; added != NULL && m < added->numModules; m++) {
            fprintf(stderr, " %d", AEMS_module(added, m)->id);
        }
        fprintf(stderr, "\n");
    }
    return b.donor;
}

}  // namespace

void LoadSoundBanks() {
    g_numBanks = 0;
    int mission = 0;
    int stage = 0;
    CurrentStage(&mission, &stage);
    // The stage's own speech banks first (UseSpeechBank, audio/Sound.cpp): up to
    // eleven, about 4 MB, which stays in main memory.
    char path[0x100];
    for (g_ownLoadBanks = 0;; g_ownLoadBanks++) {
        LoadBankPath(path, sizeof(path), mission, stage, g_ownLoadBanks + 1);
        if (FILESYS_existssync(path, 100) <= 0) {
            break;
        }
        DonorBank(mission, stage, kLoadBank + g_ownLoadBanks + 1);
    }
    for (int i = 0; i < NumImports(); i++) {
        const NativeImport& im = ImportAt(i);
        if (im.kind == NATIVE_IMPORT_WEAPON && im.fromMission != 0 &&
            (im.fromMission != mission || im.fromStage != stage)) {
            DonorBank(im.fromMission, im.fromStage, kFieldGunBank);
        }
    }
    // Speech banks borrowed from other stages (the stage's own are loaded).
    for (int i = 0; i < NumImports(); i++) {
        const NativeImport& im = ImportAt(i);
        if (im.kind == NATIVE_IMPORT_SPEECH && im.fromMission != 0 &&
            (im.bank != 0 || im.fromMission != mission || im.fromStage != stage)) {
            DonorBank(im.fromMission, im.fromStage, im.bank != 0 ? kLoadBank + im.bank : kFieldScriptBank);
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

int NumLoadBanks() {
    return g_ownLoadBanks;
}

int LoadBankRoute(int n) {
    int mission = 0;
    int stage = 0;
    CurrentStage(&mission, &stage);
    return n > 0 && n <= g_ownLoadBanks ? SpeechRoute(mission, stage, n) : kSpeechMissing;
}

void SilenceLoadBanks() {
    for (int n = 1; n <= g_ownLoadBanks; n++) {
        SNDAEMS_NativeSilence(LoadBankRoute(n));
    }
}

int LoadSpeechBankNow(int mission, int stage, int bank) {
    int cm = 0;
    int cs = 0;
    CurrentStage(&cm, &cs);
    if (bank == 0 && mission == cm && stage == cs) {
        return kSpeechHostBank;
    }
    int donor = DonorBank(mission, stage, bank != 0 ? kLoadBank + bank : kFieldScriptBank);
    return donor >= 0 ? donor : kSpeechMissing;
}

int SpeechRoute(int mission, int stage, int bank) {
    int cm = 0;
    int cs = 0;
    CurrentStage(&cm, &cs);
    if (bank == 0 && mission == cm && stage == cs) {
        return kSpeechHostBank;
    }
    int field = bank != 0 ? kLoadBank + bank : kFieldScriptBank;
    for (int b = 0; b < g_numBanks; b++) {
        if (g_banks[b].field == field && g_banks[b].mission == mission && g_banks[b].stage == stage) {
            return g_banks[b].donor >= 0 ? g_banks[b].donor : kSpeechMissing;
        }
    }
    return kSpeechMissing;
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
