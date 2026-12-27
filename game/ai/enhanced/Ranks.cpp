// Enemy ranks (frontline/ranks.h; docs/port/phase2-status.md, "Enemy ranks and
// speech"): contractor, grunt, guard, NCO and officer, handed out to a stage's
// enemy soldiers as it loads, with looks and guns to match.
//
// The rules are content/levels/ranks.json (read by the platform). This file
// makes the same choices as tools/ranks.py, the reference, from the same
// records, in the same order: the tool's help describes the rules, and
// `tools/ranks.py compare` checks a FRONTLINE_RANK_TRACE log against it.
//
// - At level start (NativeRanksLevelStart, before the contents table loads):
//   the weapon table (weapbul_hard.dat, the same on every stage) is read from
//   the disc, and the ranks' primary guns the stage has no model for are
//   imported, so a rank's gun always has its model and fire sound.
// - In LoadPropertyData, right after the overlay (NativeApplyRanks): the
//   ranks are worked out on the records as the game will use them (the
//   overlay's moves, deletes and clones applied), then each enemy's kind
//   (0x48) and guns (0x98, 0x9C, 0xA0) are written into its record, before
//   anything is made from it. A restart reuses the records; a reboot starts
//   over and makes the same choices (every choice is seeded by crc32 of the
//   stage, the soldier and what is chosen).
//
// Single player only; FRONTLINE_RANKS=0 turns it off (=looks or =guns writes
// only that, to bisect a problem).

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "ai/SoldierObject.h"
#include "ai/enhanced/EnhancedAI.h"
#include "anim/AnimDatabase.h"
#include "anim/AnimSetup.h"
#include "ea/real.h"
#include "frontline/limits.h"
#include "frontline/overlay.h"
#include "frontline/ranks.h"
#include "script/ScriptTypes.h"
#include "ui/ShellMenu.h"
#include "weapons/Weapon.h"
#include "world/LevelFile.h"
#include "world/PropertyData.h"
#include "world/imports/DiscIndex.h"
#include "world/imports/Imports.h"

namespace {

using frontline::imports::DiscStage;
using frontline::imports::FindOnDisc;
using frontline::imports::ReadFromStage;

const char* const kRankNames[NATIVE_RANK_COUNT] = {"contractor", "grunt", "guard", "nco", "officer"};

enum {
    kMaxTypes = 64,      // weapon types (the table has 45)
    kMaxLooks = 128,     // a stage's character records
    kMaxSoldiers = 1024,
    kGunNone = -1,       // an empty gun slot
    kGunUnknown = -2,    // a CRC not in the weapon table
    kSingleGroup = 65536,
};

const u32 kNoWeapon = 0xFB9630C9;  // AddWeapon: the slot left empty
const int kKindWord = 0x48;
const int kGunWords[3] = {0x98, 0x9C, 0xA0};

bool g_on;
bool g_trace;
bool g_writeLooks, g_writeGuns;  // FRONTLINE_RANKS=looks|guns writes only one (to bisect)
int g_mission, g_stage;
int g_rankOf[NATIVE_MAX_TRIGGERS];

// --- the weapon table ------------------------------------------------------------------

struct Weapon {
    bool valid;
    u32 crc;
    char model[24];
    bool hostHas;   // the stage's own archive has the model
    bool imported;  // imported at level start
};
Weapon g_weapons[kMaxTypes];

u32 Crc32(const char* text) {
    static u32 table[256];
    static bool made;
    if (!made) {
        for (u32 i = 0; i < 256; i++) {
            u32 c = i;
            for (int k = 0; k < 8; k++) {
                c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            }
            table[i] = c;
        }
        made = true;
    }
    u32 c = 0xFFFFFFFFu;
    for (const u8* p = (const u8*)text; *p; p++) {
        c = table[(c ^ *p) & 0xFF] ^ (c >> 8);
    }
    return c ^ 0xFFFFFFFFu;
}

u32 Seed(const char* key, const char* what) {
    char text[64];
    snprintf(text, sizeof(text), "%d_%d:%s:%s", g_mission, g_stage, key, what);
    return Crc32(text);
}

// The disc's little-endian reads (the host is little-endian too, but the
// file's records aren't aligned).
int S16(const u8* p) { return (s16)(p[0] | (p[1] << 8)); }
u32 U32(const u8* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((u32)p[3] << 24); }

bool UsableModel(const char* model) {
    return model[0] != 0 && strcasecmp(model, "NOTUSED") != 0 && strcasecmp(model, "NOTNUSED") != 0;
}

bool HostHas(const char* name) {
    int offset, size, mission, stage;
    int index = FindOnDisc(name, g_mission, g_stage, &offset, &size);
    if (index < 0) {
        return false;
    }
    DiscStage(index, &mission, &stage);
    return mission == g_mission && stage == g_stage;
}

// weapbul_hard.dat (CWeaponFactory::LoadWeaponParameters; tools/weapon_survey.py):
// three counts, then records of a kind: 1 a weapon type (type, then 0x50 bytes:
// the CRC first, the model name at 0x14), 2 a projectile bullet (0x40), 3 a
// thrown bullet (0x4C).
bool ReadWeaponTable() {
    memset(g_weapons, 0, sizeof(g_weapons));
    int offset, size;
    int index = FindOnDisc("weapbul_hard.dat", g_mission, g_stage, &offset, &size);
    if (index < 0) {
        return false;
    }
    u8* data = (u8*)ReadFromStage(index, offset, size, "weapbul_hard.dat");
    if (data == NULL || size < 12) {
        return false;
    }
    const int total = (int)U32(data) + (int)U32(data + 4) + (int)U32(data + 8);
    int at = 12;
    bool ok = true;
    for (int i = 0; i < total && ok; i++) {
        if (at + 4 > size) {
            ok = false;
            break;
        }
        const int kind = S16(data + at);
        const int type = S16(data + at + 2);
        const u8* p = data + at + 4;
        int body = kind == 1 ? 0x50 : kind == 2 ? 0x40 : kind == 3 ? 0x4C : -1;
        if (body < 0 || at + 4 + body > size) {
            ok = false;
            break;
        }
        if (kind == 1 && type >= 0 && type < kMaxTypes) {
            Weapon& w = g_weapons[type];
            w.valid = true;
            w.crc = U32(p);
            memcpy(w.model, p + 0x14, sizeof(w.model) - 1);
            w.model[sizeof(w.model) - 1] = 0;
            w.hostHas = UsableModel(w.model) && HostHas(w.model);
        }
        at += 4 + body;
    }
    MEM_free(data);
    return ok;
}

int TypeOfCrc(u32 crc) {
    if (crc == 0 || crc == kNoWeapon) {
        return kGunNone;
    }
    for (int t = 0; t < kMaxTypes; t++) {
        if (g_weapons[t].valid && g_weapons[t].crc == crc) {
            return t;
        }
    }
    return kGunUnknown;
}

bool HasModel(int type) {
    return type >= 0 && type < kMaxTypes && g_weapons[type].valid && UsableModel(g_weapons[type].model) &&
           g_weapons[type].hostHas;
}

const char* GunName(int type) {
    if (type == kGunNone) {
        return "-";
    }
    if (type < 0 || type >= kMaxTypes || !g_weapons[type].valid) {
        return "?";
    }
    return g_weapons[type].model;
}

// --- names -------------------------------------------------------------------------------

bool ContainsNoCase(const char* text, const char* part) {
    if (text == NULL || part == NULL) {
        return false;
    }
    const size_t n = strlen(part);
    for (const char* p = text; *p; p++) {
        if (strncasecmp(p, part, n) == 0) {
            return true;
        }
    }
    return n == 0;
}

// "BM14.dmf" -> "BM14" (a path's file name without its extension).
void Stem(const char* path, char* out, int size) {
    out[0] = 0;
    if (path == NULL) {
        return;
    }
    const char* name = path;
    for (const char* p = path; *p; p++) {
        if (*p == '/') {
            name = p + 1;
        }
    }
    snprintf(out, size, "%s", name);
    char* dot = strrchr(out, '.');
    if (dot != NULL && dot != out) {
        *dot = 0;
    }
}

// A headgear .msh's name: "GM01GT02_HelmetGermanSS.msh" -> "HelmetGermanSS".
void HeadgearName(const char* msh, char* out, int size) {
    char stem[64];
    Stem(msh, stem, sizeof(stem));
    const char* under = strchr(stem, '_');
    snprintf(out, size, "%s", under != NULL ? under + 1 : stem);
}

// --- looks -------------------------------------------------------------------------------

const char* Str(const LevelFileContentsStruct_* res, int i) {
    if (i >= res->numFields) {
        return NULL;
    }
    const TLTResourceField& f = res->fields[i];
    if ((f.kind != 0 && f.kind != 4) || f.value == 0) {
        return NULL;
    }
    return ADDR_TO_PTR(const char, f.value);
}

struct Look {
    u32 crc;
    unsigned ranks;        // the ranks it may be given (bit per rank): all for the stage's own, else those it's borrowed for
    bool soldierSkeleton;  // on assign.skeleton (another lacks the soldiers' animation states)
    char body[32];     // the body's stem, as the file has it
    char uniform[32];
    char headgear[48];  // the headgear's name ("" for none)
    int dress, head, branch;
};

Look g_looks[kMaxLooks];
int g_numLooks;

int DressOf(const NativeRankRules& r, const char* body, const char* uniform) {
    char key[NATIVE_RANK_NAME * 2];
    snprintf(key, sizeof(key), "%s/%s", body, uniform);
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < r.numDress; i++) {
            if (strcasecmp(r.dress[i].key, pass == 0 ? key : body) == 0) {
                return r.dress[i].value;
            }
        }
    }
    return NATIVE_DRESS_NONE;
}

void ClassifyLook(const NativeRankRules& r, Look& look, const char* bodyFile, const char* uniform, const char* msh) {
    Stem(bodyFile, look.body, sizeof(look.body));
    snprintf(look.uniform, sizeof(look.uniform), "%s", uniform != NULL ? uniform : "");
    look.headgear[0] = 0;
    if (msh != NULL) {
        HeadgearName(msh, look.headgear, sizeof(look.headgear));
    }
    look.dress = bodyFile != NULL ? DressOf(r, look.body, look.uniform) : NATIVE_DRESS_NONE;
    look.head = NATIVE_HEAD_BARE;
    for (int i = 0; i < r.numHeadgear; i++) {
        if (ContainsNoCase(look.headgear, r.headgear[i].pattern)) {
            look.head = r.headgear[i].value;
            break;
        }
    }
    look.branch = -1;
    for (int i = 0; i < r.numBranches; i++) {
        if (ContainsNoCase(look.headgear, r.branches[i].pattern)) {
            look.branch = r.branches[i].value;
            break;
        }
    }
    if (look.branch < 0) {
        look.branch = NATIVE_BRANCH_ANY;
        for (int i = 0; i < r.numUniformBranches; i++) {
            if (strcasecmp(look.uniform, r.uniformBranches[i].pattern) == 0) {
                look.branch = r.uniformBranches[i].value;
                break;
            }
        }
    }
}

// The ranks the stage borrows record `crc` of stage <mission>_<stage> for
// (ranks.json "borrow"), as a bit per rank; 0 if it doesn't.
unsigned BorrowedFor(const NativeRankRules& r, u32 crc, int mission, int stage) {
    unsigned ranks = 0;
    for (int i = 0; i < r.numBorrow; i++) {
        const NativeRankBorrow& b = r.borrow[i];
        if (b.mission == g_mission && b.stage == g_stage && b.crc == crc && b.fromMission == mission &&
            b.fromStage == stage) {
            ranks |= 1u << b.rank;
        }
    }
    return ranks;
}

// The stage's own character records, then those it borrows for ranks (other
// imports, the overlay's own, aren't handed out).
void ReadLooks(const NativeRankRules& r) {
    g_numLooks = 0;
    for (LevelFileContentsStruct_* res = TLT_FindNextResourceByType((TLTResourceID)9, NULL); res != NULL;
         res = TLT_FindNextResourceByType((TLTResourceID)9, res)) {
        if (res->numFields <= 14) {
            continue;
        }
        const u32 crc = (u32)res->fields[14].value;
        int m, s;
        unsigned ranks = (1u << NATIVE_RANK_COUNT) - 1;
        if (frontline::imports::ImportedFrom(res, &m, &s) && (ranks = BorrowedFor(r, crc, m, s)) == 0) {
            continue;
        }
        bool seen = false;
        for (int i = 0; i < g_numLooks && !seen; i++) {
            seen = g_looks[i].crc == crc;
        }
        if (seen || g_numLooks == kMaxLooks) {
            continue;
        }
        Look& look = g_looks[g_numLooks++];
        look.crc = crc;
        look.ranks = ranks;
        const char* skel = Str(res, 0);
        look.soldierSkeleton = skel != NULL && strcasecmp(skel, r.skeleton) == 0;
        ClassifyLook(r, look, Str(res, 1), Str(res, 2), Str(res, 7));
    }
}

const Look* FindLook(u32 crc) {
    for (int i = 0; i < g_numLooks; i++) {
        if (g_looks[i].crc == crc) {
            return &g_looks[i];
        }
    }
    return NULL;
}

// --- soldiers ----------------------------------------------------------------------------

struct Soldier {
    int record;
    char key[16];  // "r12", or "c0" for the overlay's clone 0
    TriggerObjectData_struct* data;
    const char* beh;  // the behaviour script
    int group1;       // the category-1 group, or -1
    double pos[3];
    const Look* look;
    const Look* newLook;
    bool roamer, keep, keepLook, keepGuns, fixed;
    bool civvies;  // wears civilian clothes (the rank's "civvies")
    int handRank;
    int rank;
    const char* why;
    int group;  // its group's number
    int area;
    int guns[3], newGuns[3];
};

Soldier g_soldiers[kMaxSoldiers];
int g_numSoldiers;
const NativeRankRules* g_rules;
int g_branches[4];

// Whether the stage's animation file has the states a holder of gun `type`
// plays (guns.animationChecks; soldiers are animation object type 0): a gun
// without them crashes its holder's script (2_2 and 6_1 have no pistol states).
bool Animated(int type) {
    for (int c = 0; c < g_rules->numAnimationChecks; c++) {
        const int state = g_rules->animationChecks[c].state;
        for (int i = 0; i < g_rules->animationChecks[c].numGuns; i++) {
            if (g_rules->animationChecks[c].guns[i] == type && g_AnimDB.GetStateInfo(state, 0) == NULL) {
                return false;
            }
        }
    }
    return true;
}
int g_numBranches;
bool g_helmets;  // the stage is in "helmets": only looks with a helmet are handed out

// A field uniform with a helmet, which any rank but contractor wears there.
bool HelmetLook(int rank, const Look* look) {
    return g_helmets && rank != NATIVE_RANK_CONTRACTOR && look->dress == NATIVE_DRESS_FIELD &&
           look->head == NATIVE_HEAD_HELMET;
}

bool BranchOk(const Look* look) {
    if (look->branch == NATIVE_BRANCH_ANY || look->branch == NATIVE_BRANCH_SPECIAL) {
        return true;
    }
    for (int i = 0; i < g_numBranches; i++) {
        if (g_branches[i] == look->branch) {
            return true;
        }
    }
    return false;
}

bool UniformedWorker(const Look* look) {
    return g_rules->uniformedWorkersAreSoldiers && look->dress == NATIVE_DRESS_WORKER &&
           (look->head == NATIVE_HEAD_SIDECAP || look->head == NATIVE_HEAD_FIELDCAP);
}

bool BodyIn(const Look* look, const char (*list)[NATIVE_RANK_NAME], int count) {
    for (int i = 0; i < count; i++) {
        if (strcasecmp(look->body, list[i]) == 0) {
            return true;
        }
    }
    return false;
}

bool Fits(int rank, const Look* look) {
    if (BodyIn(look, g_rules->ranks[rank].avoid, g_rules->ranks[rank].numAvoid)) {
        return false;  // the rank's "avoid" (a leader in an apron)
    }
    if (HelmetLook(rank, look)) {
        return BranchOk(look);
    }
    if (UniformedWorker(look) && (rank == NATIVE_RANK_GRUNT || rank == NATIVE_RANK_GUARD || rank == NATIVE_RANK_NCO)) {
        return BranchOk(look);
    }
    const NativeRankRule& rule = g_rules->ranks[rank];
    for (int i = 0; i < rule.numLooks; i++) {
        if (rule.lookDress[i] == look->dress && rule.lookHead[i] == look->head) {
            return BranchOk(look);
        }
    }
    return false;
}

bool ScriptIn(const char* beh, const char (*list)[NATIVE_RANK_NAME], int count) {
    for (int i = 0; i < count; i++) {
        if (ContainsNoCase(beh, list[i])) {
            return true;
        }
    }
    return false;
}

int Group1(const TriggerObjectData_struct* data) {
    const u32* g = data->m_groups;
    if (g == NULL) {
        return -1;
    }
    for (u32 i = 1; i <= g[0]; i++) {
        if ((g[i] >> 16) == 1) {
            return (int)(g[i] & 0xFFFF);
        }
    }
    return -1;
}

u32 Word(const TriggerObjectData_struct* data, int offset) {
    u32 v;
    memcpy(&v, (const u8*)data + offset, 4);
    return v;
}

void SetWord(TriggerObjectData_struct* data, int offset, u32 v) { memcpy((u8*)data + offset, &v, 4); }

bool Near(const float* a, const float* b) {
    return fabsf(a[0] - b[0]) <= 0.01f && fabsf(a[1] - b[1]) <= 0.01f && fabsf(a[2] - b[2]) <= 0.01f;
}

// Whether overlay edit `e` (not a clone) was applied to `data`: its class, and
// its disc position (or, moved, the position it moved the record to).
bool EditApplied(const NativeOverlayEdit& e, const TriggerObjectData_struct* data) {
    if (*(const u32*)data != e.classCRC) {
        return false;
    }
    return Near(data->m_position, e.at) || ((e.flags & NATIVE_OVERLAY_MOVE) && Near(data->m_position, e.position));
}

void NoteSets(Soldier& s, const NativeOverlayEdit& e) {
    for (int i = 0; i < e.numSets; i++) {
        const int off = e.sets[i].offset;
        if (off == kKindWord) {
            s.keepLook = true;
        }
        for (int g = 0; g < 3; g++) {
            if (off == kGunWords[g]) {
                s.keepGuns = true;
            }
        }
    }
}

// The stage's enemy soldiers, as the tool lists them: records in order (the
// overlay's clones come after the disc's), team 2, wearing a character look.
void GatherSoldiers() {
    g_numSoldiers = 0;
    const NativeOverlayEdit* edits = NULL;
    const int numEdits = NativeLevelOverlay(g_mission, g_stage, &edits);
    for (int i = 0; i < g_pNumTriggers; i++) {
        TriggerObjectData_struct* data = g_pTriggerObjects[i].m_data;
        if (data == NULL || data->m_type != 3 || data->m_team != 2) {
            continue;
        }
        const Look* look = FindLook((u32)data->field_0x48);
        if (look == NULL) {
            continue;  // a vehicle crew (no character look)
        }
        if (look->dress == NATIVE_DRESS_NONE) {
            fprintf(stderr, "frontline: ranks %d_%d: record %d wears %s/%s, which has no dress in ranks.json\n",
                    g_mission, g_stage, i, look->body, look->uniform);
            continue;
        }
        if (look->dress == NATIVE_DRESS_ALLIED) {
            continue;
        }
        if (g_numSoldiers == kMaxSoldiers) {
            fprintf(stderr, "frontline: ranks %d_%d: more than %d soldiers; the rest get no rank\n", g_mission,
                    g_stage, kMaxSoldiers);
            break;
        }
        Soldier& s = g_soldiers[g_numSoldiers++];
        memset(&s, 0, sizeof(s));
        s.record = i;
        s.data = data;
        const int ordinal = NativeOverlayCloneOrdinal(i);
        if (ordinal >= 0) {
            snprintf(s.key, sizeof(s.key), "c%d", ordinal);
        } else {
            snprintf(s.key, sizeof(s.key), "r%d", i);
        }
        s.beh = *(PTR32(const char)*)((u8*)data + 0x4C);
        if (s.beh == NULL) {
            s.beh = "";
        }
        s.group1 = Group1(data);
        for (int k = 0; k < 3; k++) {
            s.pos[k] = data->m_position[k];
        }
        s.look = look;
        s.newLook = look;
        s.roamer = strncmp(s.beh, "Soldier", 7) == 0 && strstr(s.beh, "_Roamer") != NULL;
        s.handRank = NATIVE_RANK_NONE;
        s.rank = NATIVE_RANK_NONE;
        s.area = -1;
        // The overlay's own kind and gun sets win.
        int clones = 0;
        for (int e = 0; e < numEdits; e++) {
            const NativeOverlayEdit& edit = edits[e];
            if (edit.flags & NATIVE_OVERLAY_CLONE) {
                if (ordinal >= 0 && clones == ordinal) {
                    NoteSets(s, edit);
                }
                clones++;
            } else if (ordinal < 0 && edit.record == i && EditApplied(edit, data)) {
                NoteSets(s, edit);
            }
        }
    }
    // Hand-set ranks (the overlay's "ranks" block).
    const NativeRankRecord* hand = NULL;
    int numBranches = 0;
    int branches[4];
    const int numHand = NativeLevelRanks(g_mission, g_stage, &hand, &numBranches, branches);
    if (numBranches > 0) {
        g_numBranches = numBranches;
        memcpy(g_branches, branches, sizeof(g_branches));
    }
    for (int h = 0; h < numHand; h++) {
        for (int i = 0; i < g_numSoldiers; i++) {
            Soldier& s = g_soldiers[i];
            if (NativeRecordIs(s.record, hand[h].record, hand[h].clone != 0, hand[h].classCRC, hand[h].at)) {
                s.handRank = hand[h].rank;
            }
        }
    }
}

// --- ranks -------------------------------------------------------------------------------

struct Group {
    int number;
    int members[kMaxSoldiers / 4];
    int count;
    double middle[3];
};
Group g_groups[kMaxSoldiers];
int g_numGroups;
int g_order[kMaxSoldiers];  // groups, largest first
int g_areaOf[kMaxSoldiers];  // per group (index into g_groups)
int g_areas[kMaxSoldiers][2];  // [first, count] into g_areaGroups
int g_areaGroups[kMaxSoldiers];
int g_numAreas;

int GroupIndex(int number) {
    for (int i = 0; i < g_numGroups; i++) {
        if (g_groups[i].number == number) {
            return i;
        }
    }
    return -1;
}

int GroupSize(const Soldier& s) { return g_groups[GroupIndex(s.group)].count; }

void AssignRanks() {
    const NativeRankRules& r = *g_rules;
    static int free[kMaxSoldiers];
    int numFree = 0;
    for (int i = 0; i < g_numSoldiers; i++) {
        Soldier& s = g_soldiers[i];
        s.keep = ScriptIn(s.beh, r.keepScripts, r.numKeepScripts) || s.look->dress == NATIVE_DRESS_SPECIAL ||
                 s.look->dress == NATIVE_DRESS_OFFDUTY;
        if (s.keep) {
            if (ScriptIn(s.beh, r.officerScripts, r.numOfficerScripts) || s.look->dress == NATIVE_DRESS_OFFICER ||
                s.look->dress == NATIVE_DRESS_SPECIAL || s.look->head == NATIVE_HEAD_OFFICERCAP) {
                s.rank = NATIVE_RANK_OFFICER;
            } else if (s.look->dress == NATIVE_DRESS_WORKER || s.look->dress == NATIVE_DRESS_CIVILIAN) {
                s.rank = NATIVE_RANK_CONTRACTOR;
            } else {
                s.rank = NATIVE_RANK_GUARD;
            }
            s.why = "kept (story or scene character)";
        } else if ((s.look->dress == NATIVE_DRESS_WORKER || s.look->dress == NATIVE_DRESS_CIVILIAN) &&
                   !UniformedWorker(s.look)) {
            s.rank = NATIVE_RANK_CONTRACTOR;
            s.why = "worker or civilian dress";
        } else if (UniformedWorker(s.look)) {
            s.rank = s.roamer ? NATIVE_RANK_GRUNT : NATIVE_RANK_GUARD;
            s.why = "uniformed worker";
            s.fixed = true;
            free[numFree++] = i;
        } else {
            free[numFree++] = i;
        }
        if (s.handRank != NATIVE_RANK_NONE) {
            s.rank = s.handRank;
            s.why = "set in the overlay";
        }
    }
    // Groups: category-1 ids, or kSingleGroup + the soldier's place.
    g_numGroups = 0;
    for (int f = 0; f < numFree; f++) {
        Soldier& s = g_soldiers[free[f]];
        s.group = s.group1 >= 0 ? s.group1 : kSingleGroup + free[f];
        int gi = GroupIndex(s.group);
        if (gi < 0) {
            gi = g_numGroups++;
            g_groups[gi].number = s.group;
            g_groups[gi].count = 0;
        }
        Group& g = g_groups[gi];
        if (g.count < (int)(sizeof(g.members) / sizeof(g.members[0]))) {
            g.members[g.count++] = free[f];
        }
    }
    for (int gi = 0; gi < g_numGroups; gi++) {
        Group& g = g_groups[gi];
        for (int k = 0; k < 3; k++) {
            double sum = 0;
            for (int m = 0; m < g.count; m++) {
                sum += g_soldiers[g.members[m]].pos[k];
            }
            g.middle[k] = sum / g.count;
        }
        g_order[gi] = gi;
    }
    // Largest first, then by number (insertion sort: a few dozen groups).
    for (int i = 1; i < g_numGroups; i++) {
        int v = g_order[i];
        int j = i - 1;
        while (j >= 0 && (g_groups[g_order[j]].count < g_groups[v].count ||
                          (g_groups[g_order[j]].count == g_groups[v].count &&
                           g_groups[g_order[j]].number > g_groups[v].number))) {
            g_order[j + 1] = g_order[j];
            j--;
        }
        g_order[j + 1] = v;
    }
    // Areas: unplaced groups within areaJoin of a seed group's middle.
    for (int gi = 0; gi < g_numGroups; gi++) {
        g_areaOf[gi] = -1;
    }
    g_numAreas = 0;
    int numAreaGroups = 0;
    for (int o = 0; o < g_numGroups; o++) {
        const int k = g_order[o];
        if (g_areaOf[k] >= 0) {
            continue;
        }
        const int a = g_numAreas++;
        g_areas[a][0] = numAreaGroups;
        g_areaOf[k] = a;
        g_areaGroups[numAreaGroups++] = k;
        for (int p = 0; p < g_numGroups; p++) {
            const int q = g_order[p];
            if (g_areaOf[q] >= 0) {
                continue;
            }
            const double dx = g_groups[k].middle[0] - g_groups[q].middle[0];
            const double dy = g_groups[k].middle[1] - g_groups[q].middle[1];
            const double dz = g_groups[k].middle[2] - g_groups[q].middle[2];
            if (sqrt(dx * dx + dy * dy + dz * dz) <= (double)r.areaJoin) {
                g_areaOf[q] = a;
                g_areaGroups[numAreaGroups++] = q;
            }
        }
        g_areas[a][1] = numAreaGroups - g_areas[a][0];
    }
    static int members[kMaxSoldiers];
    for (int a = 0; a < g_numAreas; a++) {
        // The area's soldiers, group by group.
        int n = 0;
        for (int i = 0; i < g_areas[a][1]; i++) {
            const Group& g = g_groups[g_areaGroups[g_areas[a][0] + i]];
            for (int m = 0; m < g.count; m++) {
                members[n++] = g.members[m];
            }
        }
        bool handOfficer = false;
        for (int m = 0; m < n; m++) {
            g_soldiers[members[m]].area = a;
            handOfficer |= g_soldiers[members[m]].handRank == NATIVE_RANK_OFFICER;
        }
        if (handOfficer || n < r.officerMin) {
            continue;
        }
        // An officer: someone with an officer cap, else a Roamer of the largest
        // group, else anyone open.
        const Group& largest = g_groups[g_areaGroups[g_areas[a][0]]];
        static int pick[kMaxSoldiers];
        int numPick = 0;
        for (int pass = 0; pass < 3 && numPick == 0; pass++) {
            const int* list = pass == 1 ? largest.members : members;
            const int count = pass == 1 ? largest.count : n;
            for (int m = 0; m < count; m++) {
                const Soldier& s = g_soldiers[list[m]];
                const bool open = s.handRank == NATIVE_RANK_NONE && !s.fixed;
                if (open && (pass == 2 || (pass == 0 && s.look->head == NATIVE_HEAD_OFFICERCAP) ||
                             (pass == 1 && s.roamer))) {
                    pick[numPick++] = list[m];
                }
            }
        }
        int boss = -1;
        int bossSize = 0;
        u32 bossSeed = 0;
        for (int p = 0; p < numPick; p++) {
            const Soldier& s = g_soldiers[pick[p]];
            const int size = GroupSize(s);
            const u32 seed = Seed(s.key, "officer");
            if (boss < 0 || size > bossSize || (size == bossSize && seed < bossSeed)) {
                boss = pick[p];
                bossSize = size;
                bossSeed = seed;
            }
        }
        if (boss >= 0) {
            g_soldiers[boss].rank = NATIVE_RANK_OFFICER;
            g_soldiers[boss].why = "an area's officer";
        }
    }
    // NCOs: one per ncoPer of an area's fighters, spread over its groups.
    for (int a = 0; a < g_numAreas; a++) {
        int n = 0;
        for (int i = 0; i < g_areas[a][1]; i++) {
            const Group& g = g_groups[g_areaGroups[g_areas[a][0] + i]];
            for (int m = 0; m < g.count; m++) {
                members[n++] = g.members[m];
            }
        }
        static int open[kMaxSoldiers];
        int numOpen = 0, have = 0, fixed = 0;
        static int perGroup[kMaxSoldiers];
        for (int gi = 0; gi < g_numGroups; gi++) {
            perGroup[gi] = 0;
        }
        for (int m = 0; m < n; m++) {
            const Soldier& s = g_soldiers[members[m]];
            if (s.rank == NATIVE_RANK_NONE) {
                open[numOpen++] = members[m];
            } else if (s.rank == NATIVE_RANK_NCO) {
                have++;
                perGroup[GroupIndex(s.group)]++;
            }
            if (s.fixed && s.handRank == NATIVE_RANK_NONE) {
                fixed++;
            }
        }
        const int fighters = numOpen + have + fixed;
        if (fighters < r.ncoMin) {
            continue;
        }
        int want = (int)rint((double)fighters / (double)r.ncoPer);
        if (want < 1) {
            want = 1;
        }
        want -= have;
        for (int w = 0; w < want && numOpen > 0; w++) {
            int best = -1;
            int bestKey[4] = {0, 0, 0, 0};
            u32 bestSeed = 0;
            for (int o = 0; o < numOpen; o++) {
                const Soldier& s = g_soldiers[open[o]];
                const int gi = GroupIndex(s.group);
                const int key[4] = {perGroup[gi], -g_groups[gi].count, s.roamer ? 0 : 1,
                                    Fits(NATIVE_RANK_NCO, s.look) ? 0 : 1};
                const u32 seed = Seed(s.key, "nco");
                int cmp = 0;
                for (int k = 0; k < 4 && cmp == 0; k++) {
                    cmp = key[k] < bestKey[k] ? -1 : key[k] > bestKey[k] ? 1 : 0;
                }
                if (best < 0 || cmp < 0 || (cmp == 0 && seed < bestSeed)) {
                    best = o;
                    memcpy(bestKey, key, sizeof(bestKey));
                    bestSeed = seed;
                }
            }
            Soldier& s = g_soldiers[open[best]];
            s.rank = NATIVE_RANK_NCO;
            s.why = "an area's NCO";
            perGroup[GroupIndex(s.group)]++;
            for (int o = best; o < numOpen - 1; o++) {
                open[o] = open[o + 1];
            }
            numOpen--;
        }
    }
    for (int f = 0; f < numFree; f++) {
        Soldier& s = g_soldiers[free[f]];
        if (s.rank == NATIVE_RANK_NONE) {
            s.rank = s.roamer ? NATIVE_RANK_GRUNT : NATIVE_RANK_GUARD;
            s.why = s.roamer ? "Roamer" : "holds its spot";
        }
    }
}

// --- looks and guns ------------------------------------------------------------------------

// Whether `look` is dress `dress` with headgear `head`, may be handed out here
// and, with civvies, is on one of the rank's civvies bodies.
bool LookMatches(const Look* look, int dress, int head, const NativeRankRule* civvies) {
    if (look->dress != dress || look->head != head || !BranchOk(look) || !look->soldierSkeleton ||
        BodyIn(look, g_rules->neverHandOut, g_rules->numNeverHandOut)) {
        return false;
    }
    if (civvies == NULL) {
        return true;
    }
    for (int i = 0; i < civvies->numCivviesBodies; i++) {
        if (strcasecmp(look->body, civvies->civviesBodies[i]) == 0) {
            return true;
        }
    }
    return false;
}

bool InBranches(int branch) {
    for (int i = 0; i < g_numBranches; i++) {
        if (g_branches[i] == branch) {
            return true;
        }
    }
    return false;
}

// A rank with "civvies": a soldier whose disc look fits and is one of its
// "from" looks wears civilian clothes the rule's share of the time.
void MarkCivvies(Soldier& s) {
    s.civvies = false;
    if (s.rank < 0 || s.rank >= NATIVE_RANK_COUNT || s.keep || s.keepLook || !s.look->soldierSkeleton) {
        return;
    }
    const NativeRankRule& rule = g_rules->ranks[s.rank];
    bool from = false;
    for (int i = 0; i < rule.numCivviesFrom && !from; i++) {
        from = rule.civviesFromDress[i] == s.look->dress && rule.civviesFromHead[i] == s.look->head;
    }
    if (rule.numCivviesLooks == 0 || !from || !Fits(s.rank, s.look)) {
        return;
    }
    s.civvies = (float)(Seed(s.key, "civvies") % 100) < rule.civviesShare;
}

void ChooseLook(Soldier& s) {
    s.newLook = s.look;
    if (s.keep || s.keepLook || !s.look->soldierSkeleton || (Fits(s.rank, s.look) && !s.civvies)) {
        return;
    }
    const NativeRankRule& rule = g_rules->ranks[s.rank];
    const unsigned bit = 1u << s.rank;
    // Civvies try only the civilian looks (else keep the disc's, which fits).
    const bool helmet = g_helmets && s.rank != NATIVE_RANK_CONTRACTOR && !s.civvies;
    const int numTiers = s.civvies ? rule.numCivviesLooks : helmet ? 1 : rule.numLooks;
    const NativeRankRule* civvies = s.civvies ? &rule : NULL;
    const bool mine = InBranches(s.look->branch);
    const Look* cands[kMaxLooks];
    for (int l = 0; l < numTiers; l++) {
        const int dress = s.civvies ? rule.civviesDress[l] : helmet ? (int)NATIVE_DRESS_FIELD : rule.lookDress[l];
        const int head = s.civvies ? rule.civviesHead[l] : helmet ? (int)NATIVE_HEAD_HELMET : rule.lookHead[l];
        // Preferences, as the tool's: his uniform in his branch, his branch,
        // his uniform, any.
        for (int pref = 0; pref < 4; pref++) {
            int count = 0;
            for (int i = 0; i < g_numLooks; i++) {
                const Look* look = &g_looks[i];
                if (!(look->ranks & bit) || !LookMatches(look, dress, head, civvies)) {
                    continue;
                }
                const bool branch = mine && look->branch == s.look->branch;
                const bool outfit = strcmp(look->body, s.look->body) == 0 && strcmp(look->uniform, s.look->uniform) == 0;
                if ((pref == 0 && !(branch && outfit)) || (pref == 1 && !branch) || (pref == 2 && !outfit)) {
                    continue;
                }
                cands[count++] = look;
            }
            if (count == 0) {
                continue;
            }
            // By CRC, as the tool sorts them.
            for (int i = 1; i < count; i++) {
                const Look* v = cands[i];
                int j = i - 1;
                while (j >= 0 && cands[j]->crc > v->crc) {
                    cands[j + 1] = cands[j];
                    j--;
                }
                cands[j + 1] = v;
            }
            s.newLook = cands[Seed(s.key, "look") % (u32)count];
            return;
        }
    }
    // No look for the rank here (none borrowed either): the disc's stays.
}

bool InList(int type, const int* list, int count) {
    for (int i = 0; i < count; i++) {
        if (list[i] == type) {
            return true;
        }
    }
    return false;
}

int DrawLong(const Soldier& s) {
    const NativeRankRules& r = *g_rules;
    double total = 0;
    for (int i = 0; i < r.numLongWeights; i++) {
        if (HasModel(r.longWeightType[i]) && Animated(r.longWeightType[i])) {
            total += r.longWeight[i];
        }
    }
    if (total <= 0) {
        return kGunNone;  // none the stage has: keep the disc's
    }
    double x = (double)(Seed(s.key, "gun") % 10000u) / 10000.0 * total;
    int last = kGunNone;
    for (int i = 0; i < r.numLongWeights; i++) {
        if (!HasModel(r.longWeightType[i]) || !Animated(r.longWeightType[i])) {
            continue;
        }
        last = r.longWeightType[i];
        x -= r.longWeight[i];
        if (x < 0) {
            return last;
        }
    }
    return last;
}

int GrenadeType() {
    for (int i = 0; i < g_rules->numGrenades; i++) {
        if (HasModel(g_rules->grenades[i])) {
            return g_rules->grenades[i];
        }
    }
    return kGunNone;
}

void ChooseGuns(Soldier& s) {
    const NativeRankRules& r = *g_rules;
    for (int i = 0; i < 3; i++) {
        s.guns[i] = TypeOfCrc(Word(s.data, kGunWords[i]));
        s.newGuns[i] = s.guns[i];
    }
    if (s.keep || s.keepGuns || (s.fixed && s.handRank == NATIVE_RANK_NONE)) {
        return;
    }
    const NativeRankRule& rule = r.ranks[s.rank];
    int* guns = s.newGuns;
    if (rule.guns == NATIVE_GUNS_HANDGUN) {
        int hand = kGunNone;
        for (int i = 0; i < 3 && hand == kGunNone; i++) {
            if (InList(guns[i], r.handguns, r.numHandguns) && Animated(guns[i])) {
                hand = guns[i];
            }
        }
        if (hand == kGunNone && Animated(rule.primary)) {
            hand = rule.primary;
        }
        if (hand != kGunNone) {  // else (no pistol animations here) the disc's guns
            guns[0] = hand;
            guns[1] = guns[2] = kGunNone;
        }
    } else if (rule.guns == NATIVE_GUNS_ONLY) {
        if (Animated(rule.primary)) {
            guns[0] = rule.primary;
            guns[1] = guns[2] = kGunNone;
        }
    } else if (rule.guns == NATIVE_GUNS_LONG && !InList(guns[0], r.longGuns, r.numLong)) {
        int second = -1;
        for (int i = 1; i < 3 && second < 0; i++) {
            if (InList(guns[i], r.longGuns, r.numLong)) {
                second = i;
            }
        }
        if (second >= 0) {
            guns[0] = guns[second];
            guns[second] = kGunNone;
        } else {
            const int drawn = DrawLong(s);
            if (drawn != kGunNone) {
                guns[0] = drawn;
            }
        }
    }
    if (rule.grenade) {
        bool has = false;
        for (int i = 0; i < 3; i++) {
            has |= InList(guns[i], r.grenades, r.numGrenades);
        }
        if (!has) {
            const int g = GrenadeType();
            const int slot = guns[1] == kGunNone ? 1 : guns[2] == kGunNone ? 2 : -1;
            if (g != kGunNone && slot > 0) {
                guns[slot] = g;
            }
        }
    } else {
        for (int i = 0; i < 3; i++) {
            if (InList(guns[i], r.grenades, r.numGrenades)) {
                guns[i] = kGunNone;
            }
        }
        if (guns[0] == kGunNone) {
            guns[0] = Animated(rule.primary) ? rule.primary : s.guns[0];
        }
    }
}

void FormatGuns(const int* guns, char* out, int size) {
    snprintf(out, size, "%d,%d,%d", guns[0], guns[1], guns[2]);
}

}  // namespace

extern "C" void NativeRanksLevelStart(int mission, int stage, int multiplayer) {
    g_mission = mission;
    g_stage = stage;
    g_rules = NULL;
    for (int i = 0; i < NATIVE_MAX_TRIGGERS; i++) {
        g_rankOf[i] = NATIVE_RANK_NONE;
    }
    const char* env = getenv("FRONTLINE_RANKS");
    const char* trace = getenv("FRONTLINE_RANK_TRACE");
    g_trace = trace != NULL && *trace != 0 && strcmp(trace, "0") != 0;
    g_on = !multiplayer && mission >= 1 && mission <= 6 && !(env != NULL && strcmp(env, "0") == 0);
    g_writeLooks = !(env != NULL && strcmp(env, "guns") == 0);
    g_writeGuns = !(env != NULL && strcmp(env, "looks") == 0);
    if (!g_on) {
        return;
    }
    g_rules = NativeRankRulesRead();
    if (g_rules == NULL) {
        g_on = false;
        return;
    }
    if (!ReadWeaponTable()) {
        fprintf(stderr, "frontline: ranks %d_%d: the weapon table couldn't be read; no ranks\n", mission, stage);
        g_on = false;
        return;
    }
    // The ranks' primaries the stage has no model for: imported, with the
    // first stage that has the model as the donor (its gun bank for the shots).
    for (int k = 0; k < NATIVE_RANK_COUNT; k++) {
        const NativeRankRule& rule = g_rules->ranks[k];
        const int t = rule.primary;
        if ((rule.guns != NATIVE_GUNS_HANDGUN && rule.guns != NATIVE_GUNS_ONLY) || t < 0 || t >= kMaxTypes ||
            !g_weapons[t].valid || !UsableModel(g_weapons[t].model) || g_weapons[t].hostHas || g_weapons[t].imported) {
            continue;
        }
        int offset, size, fromMission, fromStage;
        const int index = FindOnDisc(g_weapons[t].model, 0, 0, &offset, &size);
        if (index < 0) {
            continue;
        }
        DiscStage(index, &fromMission, &fromStage);
        NativeImport im;
        memset(&im, 0, sizeof(im));
        im.kind = NATIVE_IMPORT_WEAPON;
        im.fromMission = fromMission;
        im.fromStage = fromStage;
        im.weaponType = t;
        im.crc = g_weapons[t].crc;
        frontline::imports::AddImport(im);
        g_weapons[t].imported = true;
        g_weapons[t].hostHas = true;  // available from here on, as the tool assumes for primaries
        fprintf(stderr, "frontline: ranks %d_%d: imports %s (type %d) from %d_%d, a rank's gun the stage lacks\n",
                mission, stage, g_weapons[t].model, t, fromMission, fromStage);
    }
    // The looks the stage borrows for ranks it has none for (ranks.json
    // "borrow"): whole soldier records of donor stages, speaking with the
    // stage's own voice.
    int borrowed = 0;
    for (int i = 0; i < g_rules->numBorrow; i++) {
        const NativeRankBorrow& b = g_rules->borrow[i];
        if (b.mission != mission || b.stage != stage) {
            continue;
        }
        bool again = false;  // one record borrowed for two ranks is one import
        for (int j = 0; j < i && !again; j++) {
            const NativeRankBorrow& o = g_rules->borrow[j];
            again = o.mission == mission && o.stage == stage && o.crc == b.crc && o.fromMission == b.fromMission &&
                    o.fromStage == b.fromStage;
        }
        if (again) {
            continue;
        }
        NativeImport im;
        memset(&im, 0, sizeof(im));
        im.kind = NATIVE_IMPORT_SOLDIER;
        im.fromMission = b.fromMission;
        im.fromStage = b.fromStage;
        im.crc = b.crc;
        im.keepVoice = 1;
        frontline::imports::AddImport(im);
        borrowed++;
    }
    if (borrowed > 0) {
        fprintf(stderr, "frontline: ranks %d_%d: borrows %d soldier look(s) from other stages\n", mission, stage,
                borrowed);
    }
}

extern "C" void NativeApplyRanks(void) {
    if (!g_on || g_rules == NULL) {
        return;
    }
    // The stage's branches (the overlay may replace them: GatherSoldiers).
    g_numBranches = 0;
    g_helmets = false;
    for (int i = 0; i < g_rules->numStages; i++) {
        if (g_rules->stages[i].mission == g_mission && g_rules->stages[i].stage == g_stage) {
            g_numBranches = g_rules->stages[i].numBranches;
            g_helmets = g_rules->stages[i].helmets != 0;
            memcpy(g_branches, g_rules->stages[i].branches, sizeof(g_branches));
        }
    }
    // Primaries imported at level start count as the stage's; the tool
    // measures the models the archive itself has, so forget the import here
    // for the long-gun and grenade choices.
    bool importedHas[kMaxTypes];
    for (int t = 0; t < kMaxTypes; t++) {
        importedHas[t] = g_weapons[t].imported;
        if (g_weapons[t].imported) {
            g_weapons[t].hostHas = false;
        }
    }
    ReadLooks(*g_rules);
    GatherSoldiers();
    AssignRanks();
    for (int i = 0; i < g_numSoldiers; i++) {
        MarkCivvies(g_soldiers[i]);
    }
    int counts[NATIVE_RANK_COUNT] = {0, 0, 0, 0, 0};
    int looks = 0, guns = 0;
    for (int i = 0; i < g_numSoldiers; i++) {
        Soldier& s = g_soldiers[i];
        ChooseLook(s);
        ChooseGuns(s);
    }
    for (int t = 0; t < kMaxTypes; t++) {
        if (importedHas[t]) {
            g_weapons[t].hostHas = true;
        }
    }
    for (int i = 0; i < g_numSoldiers; i++) {
        Soldier& s = g_soldiers[i];
        if (s.rank >= 0 && s.rank < NATIVE_RANK_COUNT) {
            counts[s.rank]++;
            g_rankOf[s.record] = s.rank;
        }
        if (s.newLook != s.look && g_writeLooks) {
            s.data->field_0x48 = (s32)s.newLook->crc;
            looks++;
        }
        bool changed = false;
        for (int k = 0; k < 3; k++) {
            if (s.newGuns[k] == s.guns[k] || !g_writeGuns) {
                continue;
            }
            const int t = s.newGuns[k];
            SetWord(s.data, kGunWords[k], t >= 0 && t < kMaxTypes && g_weapons[t].valid ? g_weapons[t].crc : 0);
            changed = true;
        }
        guns += changed;
        if (g_trace) {
            char before[32], after[32];
            FormatGuns(s.guns, before, sizeof(before));
            FormatGuns(s.newGuns, after, sizeof(after));
            fprintf(stderr, "[rank] %d_%d %s %s kind %08X %08X guns %s %s (%s; %s)\n", g_mission, g_stage, s.key,
                    kRankNames[s.rank], s.look->crc, s.newLook->crc, before, after, s.why, s.beh);
        }
    }
    fprintf(stderr,
            "frontline: ranks %d_%d: %d enemies: %d contractors, %d grunts, %d guards, %d NCOs, %d officers; "
            "%d new looks, %d new loadouts\n",
            g_mission, g_stage, g_numSoldiers, counts[0], counts[1], counts[2], counts[3], counts[4], looks, guns);
}

extern "C" void NativeRankSpawned(int record, void* object) {
    if (!g_on || object == NULL || record < 0 || record >= g_pNumTriggers) {
        return;
    }
    CSoldierObject* soldier = (CSoldierObject*)object;
    if (NativeAIOn()) {
        NativeAISetRank(soldier, record < NATIVE_MAX_TRIGGERS ? g_rankOf[record] : NATIVE_RANK_NONE);
    }
    if (!g_trace) {
        return;
    }
    const int ordinal = NativeOverlayCloneOrdinal(record);
    char key[16];
    if (ordinal >= 0) {
        snprintf(key, sizeof(key), "c%d", ordinal);
    } else {
        snprintf(key, sizeof(key), "r%d", record);
    }
    int held[3];
    for (int k = 0; k < 3; k++) {
        CWeapon* w = soldier->m_pWeapons[k];
        held[k] = w != NULL && w->m_pProperties != NULL ? TypeOfCrc(w->m_pProperties->m_crc) : kGunNone;
    }
    fprintf(stderr, "[rank-spawn] %d_%d %s kind %08X guns %d,%d,%d\n", g_mission, g_stage, key,
            (u32)g_pTriggerObjects[record].m_data->field_0x48, held[0], held[1], held[2]);
}

extern "C" const NativeRankRule* NativeRankRuleOf(int rank) {
    if (!g_on || g_rules == NULL || rank < 0 || rank >= NATIVE_RANK_COUNT) {
        return NULL;
    }
    return &g_rules->ranks[rank];
}

extern "C" int NativeRankOfRecord(int record) {
    if (!g_on || record < 0 || record >= NATIVE_MAX_TRIGGERS) {
        return NATIVE_RANK_NONE;
    }
    return g_rankOf[record];
}

bool NativeRecordIs(int record, int handRecord, bool clone, unsigned int classCRC, const float at[3]) {
    if (record < 0 || record >= g_pNumTriggers || g_pTriggerObjects[record].m_data == NULL) {
        return false;
    }
    const int ordinal = NativeOverlayCloneOrdinal(record);
    if (clone) {
        return ordinal == handRecord;
    }
    const TriggerObjectData_struct* data = g_pTriggerObjects[record].m_data;
    if (ordinal >= 0 || record != handRecord || *(const u32*)data != classCRC) {
        return false;
    }
    if (Near(data->m_position, at)) {
        return true;
    }
    // Moved by the overlay: its disc position is the move edit's "at".
    const NativeOverlayEdit* edits = NULL;
    const int n = NativeLevelOverlay(g_mission, g_stage, &edits);  // set at level start, ranks on or off
    for (int e = 0; e < n; e++) {
        if (!(edits[e].flags & NATIVE_OVERLAY_CLONE) && edits[e].record == record &&
            (edits[e].flags & NATIVE_OVERLAY_MOVE) && Near(edits[e].at, at)) {
            return true;
        }
    }
    return false;
}
