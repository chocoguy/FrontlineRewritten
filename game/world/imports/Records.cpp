// Imported records (milestone I2): soldier types and static objects copied
// from other stages' levelfile.lfc into the stage's contents table (see
// Imports.h, MergeRecords).
//
// A model CRC means the same record in every stage (tools/assets.py check),
// so the donor's record is used as it is; it stays in the donor's relocated
// file, which is kept for the level, and its strings point there. A copy only
// differs by an alias: its CRC field changed, in a field array of its own.

#include <stdio.h>
#include <string.h>

#include "core/Memory.h"
#include "ea/real.h"
#include "world/LevelFile.h"
#include "render/TexturePack.h"
#include "world/imports/DiscIndex.h"
#include "world/imports/Imports.h"
#include "world/imports/ImportsInternal.h"
#include "weapons/NewGuns.h"

namespace frontline {
namespace imports {
namespace {

enum {
    kMaxDonors = 16,
    kMaxRecords = 64,
    kSoldier = 0x9,
    kProp = 0xA,
    kGun = 0x13,
};

// A donor stage's levelfile.lfc, loaded and relocated once a boot.
struct Donor {
    int mission, stage;
    LevelFileContentsStruct_* records;
    int count;
    CTexturePack* pack;  // its .tpk, built once (StagePack)
    bool packTried;
};
Donor g_donors[kMaxDonors];
int g_numDonors;

// Where an imported record's parts come from: {mission, stage} each (a
// plain import's are all its donor; a composed type's are its parts').
struct Sources {
    int base[2];
    int body[2];
    int uniform[2];
    int face[2];
    int faceTexture[2];
    int voice[2];
};

// The merged table's imported tail, and each record's sources.
LevelFileContentsStruct_* g_imported;
int g_numImported;

// DrawGunAs's.
struct Dressed {
    u32 crc;
    int stage[2];
};
Dressed g_dressed[8];
int g_numDressed;
Sources g_sources[kMaxRecords];

int RecordType(int kind) {
    return kind == NATIVE_IMPORT_PROP ? kProp : kind == NATIVE_IMPORT_WEAPON ? kGun : kSoldier;
}

int CrcField(int type) {
    return type == kSoldier ? 14 : type == kGun ? 7 : 1;
}

const char* KindName(int kind) {
    return kind == NATIVE_IMPORT_PROP     ? "prop"
           : kind == NATIVE_IMPORT_TYPE   ? "soldier type"
           : kind == NATIVE_IMPORT_WEAPON ? "player gun"
                                          : "soldier";
}

// The CRC of weapon type `type`: weapbul_*.dat (the same in every stage)
// lists the types, each with its CRC first (CWeaponFactory::LoadWeaponParameters).
u32 WeaponCrc(int type) {
    u8* file = (u8*)TLT_LoadFileFromLevelBigFile("weapbul_hard.dat", NULL);
    if (file == NULL) {
        return 0;
    }
    int counts[3];
    memcpy(counts, file, sizeof(counts));
    u32 crc = 0;
    int at = 0xC;
    for (int i = 0; i < counts[0] + counts[1] + counts[2]; i++) {
        s16 kind;
        s16 t;
        memcpy(&kind, file + at, 2);
        memcpy(&t, file + at + 2, 2);
        if (kind == 1 && t == type) {
            memcpy(&crc, file + at + 4, 4);
            break;
        }
        at += kind == 1 ? 2 + 0x52 : kind == 2 ? 2 + 0x42 : 2 + 0x4E;
    }
    TLT_CloseFile(file);
    return crc;
}

u32 CrcOf(const LevelFileContentsStruct_& res) {
    int field = CrcField((int)res.type);
    return res.numFields > field ? (u32)res.fields[field].value : 0;
}

bool Has(const LevelFileContentsStruct_* records, int count, int type, u32 crc) {
    for (int i = 0; i < count; i++) {
        if ((int)records[i].type == type && CrcOf(records[i]) == crc) {
            return true;
        }
    }
    return false;
}

// The donor's resources, or NULL if its file can't be had.
const Donor* LoadDonor(int mission, int stage) {
    for (int i = 0; i < g_numDonors; i++) {
        if (g_donors[i].mission == mission && g_donors[i].stage == stage) {
            return g_donors[i].records != NULL ? &g_donors[i] : NULL;
        }
    }
    if (g_numDonors == kMaxDonors) {
        fprintf(stderr, "[imports] more than %d donor stages; %d_%d ignored\n", (int)kMaxDonors, mission, stage);
        return NULL;
    }
    Donor& d = g_donors[g_numDonors++];
    d.mission = mission;
    d.stage = stage;
    d.records = NULL;
    d.count = 0;
    d.pack = NULL;
    d.packTried = false;
    int offset = 0;
    int size = 0;
    int index = FindOnDisc("levelfile.lfc", mission, stage, &offset, &size);
    int foundMission = 0;
    int foundStage = 0;
    if (index >= 0) {
        DiscStage(index, &foundMission, &foundStage);
    }
    if (index < 0 || foundMission != mission || foundStage != stage) {
        fprintf(stderr, "[imports] stage %d_%d isn't on the disc\n", mission, stage);
        return NULL;
    }
    TLTLevelContentsHeader* header = (TLTLevelContentsHeader*)ReadFromStage(index, offset, size, "levelfile.lfc");
    if (header == NULL) {
        fprintf(stderr, "[imports] %d_%d's levelfile.lfc couldn't be read\n", mission, stage);
        return NULL;
    }
    d.records = TLT_RelocateLevelContents(header);
    d.count = header->numResources;
    if (header->version != TLT_CONTENTS_VERSION || header->checksum != TLT_CONTENTS_CHECKSUM) {
        fprintf(stderr, "[imports] %d_%d's levelfile.lfc is version %d, checksum %x; not used\n", mission, stage,
                header->version, header->checksum);
        d.records = NULL;
        return NULL;
    }
    return &d;
}

// Every string field that names a file joins the borrow set.
void AllowRecordFiles(const LevelFileContentsStruct_& res, const NativeImport& im, u32 crc) {
    char why[64];
    snprintf(why, sizeof(why), "%s %08X from %d_%d", KindName(im.kind), crc, im.fromMission, im.fromStage);
    for (int i = 0; i < res.numFields; i++) {
        const TLTResourceField& f = res.fields[i];
        if ((f.kind != 0 && f.kind != 4) || f.value == 0) {
            continue;
        }
        const char* text = ADDR_TO_PTR(const char, f.value);
        const char* name = text;
        for (const char* p = text; *p != 0; p++) {
            if (*p == '\\' || *p == '/') {
                name = p + 1;
            }
        }
        const char* dot = strrchr(name, '.');
        if (dot != NULL && dot[1] != 0 && dot[1] != ' ' && strchr(name, ' ') == NULL) {
            AllowFile(name, im.fromMission, im.fromStage, why);
        }
    }
}

}  // namespace

void ResetRecords() {
    g_numDonors = 0;
    g_imported = NULL;
    g_numImported = 0;
    g_numDressed = 0;
}

void DrawGunAs(u32 crc, int mission, int stage) {
    if (g_numDressed == (int)(sizeof(g_dressed) / sizeof(g_dressed[0]))) {
        fprintf(stderr, "[imports] too many guns with another stage's look; %08X dropped\n", crc);
        return;
    }
    Dressed& gun = g_dressed[g_numDressed++];
    gun.crc = crc;
    gun.stage[0] = mission;
    gun.stage[1] = stage;
}

// A record's field array, copied into memory of its own (for a copy whose
// fields change).
static TLTResourceField* CopyFields(const LevelFileContentsStruct_& res) {
    int bytes = res.numFields * (int)sizeof(TLTResourceField);
    TLTResourceField* fields = (TLTResourceField*)MEM_alloc("Imported record", bytes, 0x400);
    if (fields != NULL) {
        memcpy(fields, res.fields, bytes);
    }
    return fields;
}

// Points a string field at a copy of `text` (in memory of its own).
static bool SetString(TLTResourceField& field, const char* text) {
    char* copy = (char*)MEM_alloc("Imported record string", (int)strlen(text) + 1, 0x400);
    if (copy == NULL) {
        return false;
    }
    strcpy(copy, text);
    field.kind = 0;
    field.value = (int)PTR_TO_ADDR(copy);
    return true;
}

// A composed type's parts, written into its record (fields of a soldier
// type: 1 body, 2 uniform, 3 face, 4 face texture, 7 headgear, 8-10 its
// offset) and noted in its sources.
static bool ApplyParts(LevelFileContentsStruct_& rec, const NativeSoldierType& t, Sources& src) {
    if (rec.numFields < 15) {
        return false;
    }
    TLTResourceField* f = rec.fields;
    struct {
        const NativeTypePart& part;
        int field;
        int* source;
    } parts[] = {{t.body, 1, src.body}, {t.uniform, 2, src.uniform}, {t.face, 3, src.face},
                 {t.faceTexture, 4, src.faceTexture}};
    for (auto& p : parts) {
        if (p.part.mission != 0) {
            if (!SetString(f[p.field], p.part.name)) {
                return false;
            }
            p.source[0] = p.part.mission;
            p.source[1] = p.part.stage;
        }
    }
    if (t.noHeadgear) {
        f[7].value = 0;
    } else if (t.headgear.mission != 0 && !SetString(f[7], t.headgear.name)) {
        return false;
    }
    if (t.hasHeadgearOffset) {
        for (int i = 0; i < 3; i++) {
            memcpy(&f[8 + i].value, &t.headgearOffset[i], 4);
        }
    }
    if (t.voiceMission != 0) {
        src.voice[0] = t.voiceMission;
        src.voice[1] = t.voiceStage;
    }
    return true;
}

LevelFileContentsStruct_* MergeRecords(LevelFileContentsStruct_* host, int hostCount, int* count) {
    *count = hostCount;
    LevelFileContentsStruct_ picked[kMaxRecords];
    Sources sources[kMaxRecords];
    int n = 0;
    int mission = 0;
    int stage = 0;
    CurrentStage(&mission, &stage);
    const NativeSoldierType* types = NULL;
    int numTypes = -1;  // read the first time a type is imported
    for (int i = 0; i < NumImports(); i++) {
        const NativeImport& im = ImportAt(i);
        if (im.kind != NATIVE_IMPORT_SOLDIER && im.kind != NATIVE_IMPORT_PROP && im.kind != NATIVE_IMPORT_TYPE &&
            !(im.kind == NATIVE_IMPORT_WEAPON && im.player)) {
            continue;
        }
        // A composed type: its definition gives the base record and the parts.
        const NativeSoldierType* composed = NULL;
        if (im.kind == NATIVE_IMPORT_TYPE) {
            if (numTypes < 0) {
                numTypes = NativeSoldierTypes(&types);
            }
            for (int t = 0; t < numTypes; t++) {
                if (types[t].crc == im.crc) {
                    composed = &types[t];
                }
            }
            if (composed == NULL) {
                fprintf(stderr, "[imports] no soldier type with CRC %08X in soldier-types.json\n", im.crc);
                continue;
            }
        }
        int type = RecordType(im.kind);
        u32 gunCrc = 0;
        if (type == kGun) {
            gunCrc = im.crc != 0 ? im.crc : WeaponCrc(im.weaponType);
            if (gunCrc == 0) {
                fprintf(stderr, "[imports] no weapon type %d in weapbul_hard.dat\n", im.weaponType);
                continue;
            }
        }
        u32 crc = type == kGun && im.alias == 0 ? gunCrc : composed != NULL ? composed->crc : im.alias != 0 ? im.alias : im.crc;
        if (Has(host, hostCount, type, crc) || Has(picked, n, type, crc)) {
            if (Tracing() || im.alias != 0 || composed != NULL) {
                fprintf(stderr, "[imports] %d_%d already has %s %08X; %s\n", mission, stage, KindName(im.kind), crc,
                        composed != NULL ? "rename the type"
                        : im.alias != 0  ? "pick another alias"
                                         : "its own is used (an alias would add the donor's)");
            }
            continue;
        }
        if (n == kMaxRecords) {
            fprintf(stderr, "[imports] more than %d imported records; the rest dropped\n", (int)kMaxRecords);
            break;
        }
        int fromMission = composed != NULL ? composed->baseMission : im.fromMission;
        int fromStage = composed != NULL ? composed->baseStage : im.fromStage;
        u32 baseCrc = type == kGun ? gunCrc : composed != NULL ? composed->baseCrc : im.crc;
        const Donor* donor = LoadDonor(fromMission, fromStage);
        if (donor == NULL) {
            continue;
        }
        const LevelFileContentsStruct_* found = NULL;
        for (int r = 0; r < donor->count; r++) {
            if ((int)donor->records[r].type == type && CrcOf(donor->records[r]) == baseCrc &&
                (type != kProp || donor->records[r].fields[0].value != 0)) {
                found = &donor->records[r];
                break;
            }
        }
        if (found == NULL) {
            fprintf(stderr, "[imports] %d_%d has no %s %08X\n", fromMission, fromStage,
                    type == kProp ? "prop" : type == kGun ? "player gun" : "soldier", baseCrc);
            continue;
        }
        LevelFileContentsStruct_ copy = *found;
        Sources& src = sources[n];
        int base[2] = {fromMission, fromStage};
        memcpy(src.base, base, sizeof(base));
        memcpy(src.body, base, sizeof(base));
        memcpy(src.uniform, base, sizeof(base));
        memcpy(src.face, base, sizeof(base));
        memcpy(src.faceTexture, base, sizeof(base));
        memcpy(src.voice, base, sizeof(base));
        if (im.keepVoice) {
            memset(src.voice, 0, sizeof(src.voice));  // the stage's own (VoiceStageFor's 0)
        }
        if (im.alias != 0 || composed != NULL) {
            TLTResourceField* fields = CopyFields(*found);
            if (fields == NULL) {
                continue;
            }
            fields[CrcField(type)].value = (int)crc;
            copy.fields = fields;
            // One of ours (weapons/NewGuns.h) has a name of its own too.
            const newguns::Gun* gun = type == kGun ? newguns::ByCrc(crc) : NULL;
            if (gun != NULL) {
                if (!SetString(fields[6], gun->name)) {
                    continue;
                }
                newguns::DressRecord(*gun, fields);
            }
        }
        NativeImport from = im;
        from.fromMission = fromMission;
        from.fromStage = fromStage;
        if (composed != NULL && !ApplyParts(copy, *composed, src)) {
            continue;
        }
        AllowRecordFiles(copy, from, crc);
        if (composed != NULL && composed->headgear.mission != 0) {
            AllowFile(composed->headgear.name, composed->headgear.mission, composed->headgear.stage, composed->name);
        }
        picked[n++] = copy;
        if (Tracing()) {
            if (composed != NULL) {
                fprintf(stderr,
                        "[imports] %d_%d builds soldier type %s (%08X) on %d_%d's %08X: body %d_%d, uniform %d_%d, "
                        "face %d_%d, face texture %d_%d\n",
                        mission, stage, composed->name, crc, fromMission, fromStage, baseCrc, src.body[0], src.body[1],
                        src.uniform[0], src.uniform[1], src.face[0], src.face[1], src.faceTexture[0],
                        src.faceTexture[1]);
            } else {
                fprintf(stderr, "[imports] %d_%d imports %s %08X from %d_%d%s\n", mission, stage, KindName(im.kind),
                        baseCrc, fromMission, fromStage, im.alias != 0 ? " (aliased)" : "");
                if (im.alias != 0) {
                    fprintf(stderr, "[imports]     as %08X\n", im.alias);
                }
            }
        }
    }
    if (n == 0) {
        return host;
    }
    LevelFileContentsStruct_* merged = (LevelFileContentsStruct_*)MEM_alloc(
        "Merged level contents", (hostCount + n) * (int)sizeof(LevelFileContentsStruct_), 0x400);
    if (merged == NULL) {
        fprintf(stderr, "[imports] no memory for the merged contents table; nothing imported\n");
        return host;
    }
    memcpy(merged, host, hostCount * sizeof(LevelFileContentsStruct_));
    memcpy(merged + hostCount, picked, n * sizeof(LevelFileContentsStruct_));
    g_imported = merged + hostCount;
    g_numImported = n;
    memcpy(g_sources, sources, sizeof(sources[0]) * n);
    *count = hostCount + n;
    return merged;
}

// The .tpk a contents table names (its settings resource, type 0xD, field 28).
static const char* PackName(const LevelFileContentsStruct_* records, int count) {
    for (int i = 0; i < count; i++) {
        if ((int)records[i].type == 0xD && records[i].numFields > 28 && records[i].fields[28].value != 0) {
            return ADDR_TO_PTR(const char, records[i].fields[28].value);
        }
    }
    return NULL;
}

// Stage <mission>_<stage>'s pack, loaded and built once a boot; NULL for the
// stage being loaded's own pack file (or none).
static CTexturePack* StagePack(int mission, int stage) {
    int hostMission = 0;
    int hostStage = 0;
    CurrentStage(&hostMission, &hostStage);
    if (mission == hostMission && stage == hostStage) {
        return NULL;
    }
    const Donor* found = LoadDonor(mission, stage);
    if (found == NULL) {
        return NULL;
    }
    Donor* donor = (Donor*)found;
    if (!donor->packTried) {
        donor->packTried = true;
        const char* name = PackName(donor->records, donor->count);
        LevelFileContentsStruct_* host = TLT_FindNextResourceByType((TLTResourceID)0xD, NULL);
        const char* hostName = host != NULL && host->numFields > 28 ? ADDR_TO_PTR(const char, host->fields[28].value)
                                                                    : NULL;
        if (name == NULL || (hostName != NULL && stricmp(name, hostName) == 0)) {
            return NULL;  // the stage's own pack file (mission 7's stages share one)
        }
        bool loaded = false;
        void* data = LoadFromStage(name, mission, stage, NULL, &loaded);
        if (data != NULL) {
            donor->pack = loaded ? (CTexturePack*)data : new (data) CTexturePack;
            if (Tracing()) {
                fprintf(stderr, "[imports] %d_%d's pack %s (%u textures) loaded for imports\n", mission, stage, name,
                        donor->pack->m_numTextures);
            }
        }
    }
    return donor->pack;
}

static void Source(const int where[2], PartSource* out) {
    out->mission = where[0];
    out->stage = where[1];
    out->pack = StagePack(where[0], where[1]);
}

bool PartsFor(const LevelFileContentsStruct_* res, RecordParts* parts) {
    if (g_imported == NULL || res < g_imported || res >= g_imported + g_numImported) {
        for (int i = 0; i < g_numDressed; i++) {
            if ((int)res->type == kGun && CrcOf(*res) == g_dressed[i].crc) {
                Source(g_dressed[i].stage, &parts->body);  // (a gun has no other part)
                parts->uniform = parts->face = parts->faceTexture = parts->body;
                return true;
            }
        }
        return false;
    }
    const Sources& src = g_sources[res - g_imported];
    Source(src.body, &parts->body);
    Source(src.uniform, &parts->uniform);
    Source(src.face, &parts->face);
    Source(src.faceTexture, &parts->faceTexture);
    return true;
}

const char* DonorString(int mission, int stage, int type, int field) {
    const Donor* d = LoadDonor(mission, stage);
    if (d == NULL) {
        return NULL;
    }
    for (int i = 0; i < d->count; i++) {
        const LevelFileContentsStruct_& r = d->records[i];
        if ((int)r.type == type) {
            if (r.numFields <= field || r.fields[field].value == 0 ||
                (r.fields[field].kind != 0 && r.fields[field].kind != 4)) {
                return NULL;
            }
            return ADDR_TO_PTR(const char, r.fields[field].value);
        }
    }
    return NULL;
}

int ImportedCount(int type) {
    int n = 0;
    for (int i = 0; i < g_numImported; i++) {
        n += (int)g_imported[i].type == type;
    }
    return n;
}

bool VoiceStageFor(u32 kindCrc, int* mission, int* stage) {
    for (int i = 0; i < g_numImported; i++) {
        if ((int)g_imported[i].type == kSoldier && CrcOf(g_imported[i]) == kindCrc) {
            *mission = g_sources[i].voice[0];
            *stage = g_sources[i].voice[1];
            return true;
        }
    }
    return false;
}

bool ImportedFrom(const LevelFileContentsStruct_* res, int* mission, int* stage) {
    if (g_imported == NULL || res < g_imported || res >= g_imported + g_numImported) {
        return false;
    }
    const Sources& src = g_sources[res - g_imported];
    *mission = src.base[0];
    *stage = src.base[1];
    return true;
}

}  // namespace imports
}  // namespace frontline
