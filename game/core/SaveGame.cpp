// The campaign and options sections of the saves (core/SaveGame.h).
//
// CShellMenu keeps the progress in packed bits and unnamed bytes; here it's
// written out by name, and by stage ("1_2", the disc's folder names). Each
// section's function both writes and reads (frontline/save.h), so a value
// added needs one line and a fallback that suits the saves without it.
#include "core/SaveGame.h"

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio/Sound.h"
#include "core/LevelState.h"
#include "core/Main.h"
#include "render/Color.h"
#include "render/Font.h"
#include "render/Screen.h"
#include "ui/ControllerConfig.h"
#include "ui/ShellMenu.h"
#include "weapons/NewGuns.h"
#include "frontline/hooks.h"
#include "frontline/save.h"

namespace save = frontline::save;

namespace savegame {
namespace {

const int kNumMissions = 6;
const int kStages[kNumMissions + 1] = {0, 4, 3, 3, 3, 4, 2};  // by mission
const int kNumSecrets = 10;
const int kNumMedals = 10;
const long long kCount = 0xFFFFFFFFll;  // any u32

struct Notice {
    char text[96];
    float left;  // frames
};
Notice s_notice;
bool s_autosave;
int s_screen = -1;

// The campaign with a level under way.
struct Checkpoint {
    CShellMenu& shell;
    levelstate::State& level;
    bool there;  // read: there's a level
};

// Values by weapon number, the zeros left out.
void Weapons(save::Archive& ar, const char* key, u32* values) {
    ar.Begin(key);
    for (int i = 0; i < NUM_STAT_WEAPONS; i++) {
        if (ar.Reading() || values[i] != 0) {
            char number[8];
            sprintf(number, "%d", i);
            ar.Int(number, values[i], 0, 0, kCount);
        }
    }
    ar.End();
}

// The nine medals' bits (CShellMenu::GetMedalStatus; the tenth is only ever
// set by the password for everything). The 7th has two levels.
int GetMedal(const CShellMenu& shell, int medal) {
    if (medal < 6) {
        return (shell.m_medals[0] >> (7 - medal)) & 1;
    }
    return medal == 6 ? shell.m_medals[0] & 3 : (shell.m_medals[1] >> (14 - medal)) & 1;
}

void SetMedal(CShellMenu& shell, int medal, int value) {
    if (medal < 6) {
        shell.m_medals[0] |= value << (7 - medal);
    } else if (medal == 6) {
        shell.m_medals[0] |= value;
    } else {
        shell.m_medals[1] |= value << (14 - medal);
    }
}

void StageProgress(save::Archive& ar, CShellMenu& shell, int mission, int stage, int unlocked, int stars) {
    const u32 id = mission * 10 + stage;
    const bool first = mission == 6 && stage == 1;  // D-Day, where the game starts
    char key[8];
    sprintf(key, "%d_%d", mission, stage);
    ar.Begin(key);
    ar.Flag("unlocked", unlocked, first);
    ar.Int("stars", stars, 0, 0, 3);
    // What was carried out of the stage; the next one starts with it.
    SFinishedLevel& done = shell.m_finishedLevels[mission - 1][stage - 1];
    ar.Flag("finished", done.m_finished, false);
    if (ar.Reading() || done.m_finished) {
        ar.Real("health", done.m_health, 100.0f, 0.0f, 1000.0f);
        Weapons(ar, "ammo", done.m_ammo);
    }
    ar.End();
    if (ar.Reading()) {
        SetUnlockedLevelStatus(&shell.m_unlocked, id, first || unlocked);
        SetStarRatingStatus(&shell.m_stars, id, stars);
        if (!done.m_finished) {
            done.m_health = 0.0f;
        }
    }
}

// A mission's stage: within the ones there are.
void Stage(save::Archive& ar, const char* missionKey, const char* stageKey, int& mission, int& stage) {
    ar.Int(missionKey, mission, 6, 1, kNumMissions);
    ar.Int(stageKey, stage, 1, 1, 4);
    if (ar.Reading() && stage > kStages[mission]) {
        stage = 1;
    }
}

void CampaignFields(save::Archive& ar, void* context) {
    CShellMenu& shell = *(CShellMenu*)context;
    const bool reading = ar.Reading();
    ar.Begin("campaign");

    // Whether a game is under way: Play then goes on with it, rather than to
    // the Mission Log.
    ar.Flag("underWay", shell.field_0x254, false);
    ar.Int("difficulty", shell.m_difficulty, 1, 1, 3);
    int mission = shell.m_mission, stage = shell.m_stage;
    Stage(ar, "mission", "stage", mission, stage);
    int nextMission = shell.field_0xC, nextStage = shell.field_0xD;
    Stage(ar, "nextMission", "nextStage", nextMission, nextStage);
    // What the menus have asked already, and don't ask again.
    int difficultySet = (shell.field_0x218 & SHELL_DIFFICULTY_SET) != 0;
    int controlsSet = (shell.field_0x218 & SHELL_CONTROLS_SET) != 0;
    ar.Flag("difficultyChosen", difficultySet, false);
    ar.Flag("controlsChosen", controlsSet, false);
    // The last mission's special medals have been looked at.
    int specialMedals = (shell.field_0x218 & SHELL_FLAG_04) != 0;
    ar.Flag("specialMedals", specialMedals, false);

    int unlocked[kNumMissions * 4], stars[kNumMissions * 4];
    memset(unlocked, 0, sizeof(unlocked));
    memset(stars, 0, sizeof(stars));
    if (reading) {
        shell.m_mission = mission;
        shell.m_stage = stage;
        shell.field_0xC = nextMission;
        shell.field_0xD = nextStage;
        shell.field_0x218 &= ~(SHELL_DIFFICULTY_SET | SHELL_CONTROLS_SET | SHELL_FLAG_04 | SHELL_FLAG_08);
        shell.field_0x218 |= (difficultySet ? SHELL_DIFFICULTY_SET : 0) | (controlsSet ? SHELL_CONTROLS_SET : 0) |
                             (specialMedals ? SHELL_FLAG_04 : 0);
        // (Stars are only ever raised, and medals added, bit by bit.)
        memset(&shell.m_unlocked, 0, sizeof(shell.m_unlocked));
        memset(&shell.m_stars, 0, sizeof(shell.m_stars));
        memset(shell.m_medals, 0, sizeof(shell.m_medals));
        memset(shell.m_secrets, 0, sizeof(shell.m_secrets));
        memset(shell.m_finishedLevels, 0, sizeof(shell.m_finishedLevels));
        // A level's own, not the campaign's.
        memset(&shell.m_levelStats, 0, sizeof(shell.m_levelStats));
        shell.m_objectivesDone = 0;
        shell.field_0xF = 0;
        shell.field_0x10 = 0;
    } else {
        shell.GetLevelUnlockedStatus(unlocked);
        shell.GetAllLevelsStarStatus(stars);
    }
    ar.Begin("stages");
    for (int m = 1; m <= kNumMissions; m++) {
        for (int s = 1; s <= kStages[m]; s++) {
            const int i = (m - 1) * 4 + s - 1;
            StageProgress(ar, shell, m, s, unlocked[i], stars[i]);
        }
    }
    ar.End();

    ar.Begin("medals");
    for (int i = 0; i < kNumMedals; i++) {
        char key[8];
        sprintf(key, "%d", i + 1);
        int value = GetMedal(shell, i);
        ar.Int(key, value, 0, 0, i == 6 ? 3 : 1);
        if (reading) {
            SetMedal(shell, i, value);
        }
    }
    ar.End();

    // Bonuses: 0 not found, 1 found, 2 found and turned on.
    ar.Begin("bonuses");
    int secrets[kNumSecrets];
    shell.GetSecretsStatus(secrets);
    for (int i = 0; i < kNumSecrets; i++) {
        char key[8];
        sprintf(key, "%d", i + 1);
        ar.Int(key, secrets[i], 0, 0, 3);
        if (reading) {
            shell.SetIndividualSecretsStatus(i + 1, secrets[i]);
        }
    }
    ar.End();

    ar.Begin("gallery");
    for (int m = 0; m < kNumMissions; m++) {
        char key[16];
        sprintf(key, "history%d", m + 1);
        ar.Flag(key, shell.m_moviesUnlocked[m][0], false);
        sprintf(key, "making%d", m + 1);
        ar.Flag(key, shell.m_moviesUnlocked[m][1], false);
    }
    for (int i = 0; i < (int)sizeof(shell.m_extrasUnlocked); i++) {
        char key[16];
        sprintf(key, "extra%d", i + 1);
        ar.Flag(key, shell.m_extrasUnlocked[i], false);
    }
    ar.End();

    // Personal Records. The accuracy and best weapon are worked out from these.
    SLevelStats& career = shell.m_careerStats;
    if (reading) {
        memset(&career, 0, sizeof(career));
    }
    ar.Begin("records");
    ShotStats(ar, career);
    // The comment on them, picked again once more shots were fired.
    ar.Int("evaluation", career.m_evaluation, 0, 0, NUM_SHOT_LOCATIONS * 5 - 1);
    ar.Int("evaluatedAt", shell.field_0x13F8, 0, 0, kCount);
    ar.End();

    ar.End();
}

void OptionFields(save::Archive& ar, void* context) {
    CShellMenu& shell = *(CShellMenu*)context;

    ar.Begin("audio");
    ar.Int("effects", shell.field_0x28, 7, 1, 7);
    ar.Int("music", shell.m_musicVolume, 7, 1, 7);
    ar.Int("output", shell.m_soundMode, 0, 0, 2);  // 0 stereo, 1 surround, 2 mono
    ar.End();

    int subtitles = (shell.field_0x218 & SHELL_SUBTITLES) != 0;
    ar.Flag("subtitles", subtitles, false);

    ar.Begin("controls");
    ar.Flag("invertLook", shell.m_invertLook, false);
    ar.Flag("crosshair", shell.m_crosshair, false);
    // Until the crosshair was chosen, Easy turns it on.
    int crosshairChosen = (shell.field_0x218 & SHELL_NEWGAME) != 0;
    ar.Flag("crosshairChosen", crosshairChosen, false);
    ar.Flag("rumble", shell.m_rumble, true);
    ar.Flag("cookGrenades", shell.m_cookGrenades, false);
    ar.Int("layout", shell.m_controllerSetting, 1, 0, 9);
    char buttons[0x10];
    g_ControllerConfig.GetDefaultCustomControllerValues(buttons);
    ar.List("customLayouts", 4, 4);
    for (int i = 0; i < 4; i++) {
        ar.Item(i);
        for (int b = 0; b < 0xD; b++) {
            char key[8];
            sprintf(key, "%d", b);
            ar.Int(key, shell.m_customButtons[i][b], buttons[b], 0, 14);
        }
        ar.End();
    }
    ar.End();
    ar.End();
    if (ar.Reading()) {
        shell.field_0x218 &= ~(SHELL_SUBTITLES | SHELL_NEWGAME);
        shell.field_0x218 |= (subtitles ? SHELL_SUBTITLES : 0) | (crosshairChosen ? SHELL_NEWGAME : 0);
    }

    // The guns picked last (weapons/Loadout.h): the loadout screen starts with them.
    ar.Begin("loadout");
    ar.Int("first", shell.m_loadout[0], 0, 0, newguns::kSlots - 1);
    ar.Int("second", shell.m_loadout[1], 0, 0, newguns::kSlots - 1);
    ar.End();

    // The match and its players, not who plays: that's whoever has a
    // controller then.
    ar.Begin("multiplayer");
    ar.Int("weaponSet", shell.m_mpWeaponSet, 1, 1, 11);
    ar.Int("map", shell.m_mpStage, 1, 1, 8);
    ar.Int("minutes", shell.m_mpTimeLimit, 0, 0, 1000);
    ar.Int("kills", shell.field_0x1428, 10, 0, 10000);
    ar.Flag("friendlyFire", shell.field_0x1434, true);
    ar.Int("music", shell.m_mpMusicTrack, 1, 0, 8);
    if (ar.Reading()) {
        shell.m_mpTimeLimitOn = shell.m_mpTimeLimit > 0;
        shell.field_0x1430 = shell.field_0x1428 > 0;
    }
    ar.List("players", 4, 4);
    for (int i = 0; i < 4; i++) {
        CShellPlayerConfig& player = shell.m_players[i];
        char name[16];
        sprintf(name, "PLAYER %d", i + 1);
        ar.Item(i);
        ar.Text("name", player.m_name, sizeof(player.m_name), name);
        ar.Int("team", player.m_team, i, 0, 3);
        ar.Int("character", player.m_character, i, 0, 19);
        ar.Flag("invertLook", player.m_invertLook, false);
        ar.Flag("crosshair", player.m_crosshair, true);
        ar.Flag("cookGrenades", player.m_cookGrenades, false);
        ar.Flag("rumble", player.m_rumble, true);
        ar.Flag("radar", player.m_radar, true);
        ar.Int("layout", player.m_controllerConfig, 1, 0, 9);
        ar.Int("health", shell.field_0x143C[i], 100, 1, 1000);
        ar.End();
    }
    ar.End();
    ar.End();
}

void CheckpointFields(save::Archive& ar, void* context) {
    Checkpoint& checkpoint = *(Checkpoint*)context;
    CampaignFields(ar, &checkpoint.shell);
    levelstate::Fields(ar, checkpoint.level);
}

void LevelFields(save::Archive& ar, void* context) {
    Checkpoint& checkpoint = *(Checkpoint*)context;
    checkpoint.there = levelstate::Fields(ar, checkpoint.level);
}

// FRONTLINE_SAVE_CHECK=1 (development), after each autosave: reads it back
// over a shell full of 0xA5, and names every byte of the original's save block
// that didn't come back. What isn't saved on purpose is in kNotSaved.
void CheckSaved() {
    static const bool on = [] {
        const char* v = getenv("FRONTLINE_SAVE_CHECK");
        return v != NULL && atoi(v) != 0;
    }();
    if (!on) {
        return;
    }
#define RANGE(field) {offsetof(CShellMenu, field), sizeof(((CShellMenu*)0)->field), #field}
    static const struct {
        size_t at, size;
        const char* name;
    } kNotSaved[] = {
        RANGE(field_0x2),        RANGE(field_0x3),        RANGE(m_objectivesDone), RANGE(field_0xF),
        RANGE(field_0x10),       RANGE(unk_0x11),         RANGE(unk_0x2B),         RANGE(m_levelStats),
        RANGE(unk_0x219),        RANGE(field_0x21C),      RANGE(unk_0x257),        RANGE(unk_0x140D),
        RANGE(m_mpEnabled),      RANGE(m_mpNumPlayers),   RANGE(m_mpMission),      RANGE(m_mpControllerPort),
        RANGE(m_mpStats),        RANGE(m_activeWindows),  RANGE(m_crc),
        RANGE(m_careerStats.m_time),     RANGE(m_careerStats.m_minutes),    RANGE(m_careerStats.m_accuracy),
        RANGE(m_careerStats.m_bestWeapon), RANGE(m_careerStats.m_rating), RANGE(m_careerStats.unk_0xF3),
    };
#undef RANGE
    alignas(16) static u8 bytes[sizeof(CShellMenu)];
    memset(bytes, 0xA5, sizeof(bytes));
    CShellMenu& back = *(CShellMenu*)bytes;
    back.field_0x218 = 0;  // (its two lowest bits mean nothing)
    const save::Status options = save::ReadSettings(OptionFields, &back);
    const save::Status campaign = save::Read(save::kAutosave, CampaignFields, &back);
    int different = 0;
    const u8* was = (const u8*)&g_Shell;
    for (size_t i = 0; i < SHELL_CRC_SIZE; i++) {
        bool skip = false;
        for (const auto& range : kNotSaved) {
            skip = skip || (i >= range.at && i < range.at + range.size);
        }
        // Padding, and a name's bytes past its end.
        for (int m = 0; m < 6 && !skip; m++) {
            for (int s = 0; s < 4 && !skip; s++) {
                const size_t at = offsetof(CShellMenu, m_finishedLevels) + (m * 4 + s) * sizeof(SFinishedLevel);
                skip = i >= at + offsetof(SFinishedLevel, unk_0xB9) && i < at + sizeof(SFinishedLevel);
            }
        }
        for (int p = 0; p < 4 && !skip; p++) {
            const size_t at = offsetof(CShellMenu, m_players) + p * sizeof(CShellPlayerConfig);
            const size_t name = at + offsetof(CShellPlayerConfig, m_name);
            skip = (i >= name + strlen(g_Shell.m_players[p].m_name) && i < name + sizeof(g_Shell.m_players[p].m_name)) ||
                   (i >= at + offsetof(CShellPlayerConfig, unk_0x19) && i < at + sizeof(CShellPlayerConfig));
        }
        if (!skip && was[i] != bytes[i]) {
            different++;
            fprintf(stderr, "[save check] byte %#zx: %#x saved, %#x came back\n", i, was[i], bytes[i]);
        }
    }
    fprintf(stderr, "[save check] options %d, campaign %d, %d byte(s) different\n", options, campaign, different);
}

// The save list's line on the campaign as it is.
save::Summary About(const char* name) {
    save::Summary summary = {};
    snprintf(summary.name, sizeof(summary.name), "%s", name);
    summary.mission = g_Shell.field_0xC;
    summary.stage = g_Shell.field_0xD;
    summary.difficulty = g_Shell.m_difficulty;
    return summary;
}

// A stage the level editor (or FRONTLINE_WARP) started isn't the campaign's.
// Tests, with a folder of their own, save it all the same.
bool OnlyTrying() { return NativeWarped() && getenv("FRONTLINE_SAVES") == NULL; }

void Autosave() {
    if (OnlyTrying()) {
        return;
    }
    const save::Status status = save::WriteAutosave(About("Autosave"), CampaignFields, &g_Shell);
    if (status != save::kOk && status != save::kOff) {
        Notify("Autosave failed. Your progress was not saved.");
    }
    CheckSaved();
}

}  // namespace

void SaveOptions() {
    const save::Status status = save::WriteSettings(OptionFields, &g_Shell);
    if (status != save::kOk && status != save::kOff) {
        Notify("Your options could not be saved.");
    }
}

void ShotStats(save::Archive& ar, SLevelStats& stats) {
    ar.Int("shotsFired", stats.m_shotsFired, 0, 0, kCount);
    ar.Int("hits", stats.m_hits, 0, 0, kCount);
    ar.Int("hitsTaken", stats.m_hitsTaken, 0, 0, kCount);
    ar.Int("unknown0xC", stats.m_unk0xC, 0, 0, kCount);
    ar.Int("enemiesKilled", stats.m_enemiesKilled, 0, 0, kCount);
    static const char* const kLocations[NUM_SHOT_LOCATIONS] = {"head",     "leftArm", "rightArm", "torso",
                                                               "leftLeg",  "rightLeg", "groin"};
    ar.Begin("hitLocations");
    for (int i = 0; i < NUM_SHOT_LOCATIONS; i++) {
        ar.Int(kLocations[i], stats.m_shotLocations[i], 0, 0, kCount);
    }
    ar.End();
    Weapons(ar, "weaponKills", stats.m_weaponKills);
}

void Boot() {
    // (Whatever can't be read keeps the shell's.)
    if (save::Loaded(save::ReadSettings(OptionFields, &g_Shell))) {
        g_Shell.ResetAudio();
    }
    const save::Status status = save::Read(save::kAutosave, CampaignFields, &g_Shell);
    if (status == save::kNewer) {
        Notify("The autosave is from a newer version of the game.");
    } else if (status == save::kDamaged || status == save::kFailed) {
        Notify("The autosave could not be read.");
    }
}

save::Status AutosaveLevel(levelstate::State& level) {
    if (OnlyTrying()) {
        return save::kOff;
    }
    // The list shows the stage it's in, not the one after.
    save::Summary summary = About("Autosave");
    summary.mission = level.mission;
    summary.stage = level.stage;
    Checkpoint checkpoint = {g_Shell, level, true};
    return save::WriteAutosave(summary, CheckpointFields, &checkpoint);
}

save::Status ReadLevel(levelstate::State& level) {
    Checkpoint checkpoint = {g_Shell, level, false};
    const save::Status status = save::Read(save::kAutosave, LevelFields, &checkpoint);
    return save::Loaded(status) && !checkpoint.there ? save::kMissing : status;
}

void AutosaveSoon() {
    s_autosave = true;
}

save::Status Save(char (&id)[save::kIdSize], const char* name) {
    return save::Write(id, About(name), CampaignFields, &g_Shell);
}

save::Status Load(const char* id) {
    const save::Status status = save::Read(id, CampaignFields, &g_Shell);
    if (save::Loaded(status)) {
        // Going on from the autosave is no other campaign.
        save::CampaignChanged(strcmp(id, save::kAutosave) != 0);
        s_autosave = false;
    }
    return status;
}

void Notify(const char* text) {
    snprintf(s_notice.text, sizeof(s_notice.text), "%s", text);
    s_notice.left = 6 * 60;
}

// (Its stars count too: "BALLOWAX" gives them for every stage, and saves may lack the rest.)
bool Finished(int mission, int stage) {
    if (mission < 1 || mission > kNumMissions || stage < 1 || stage > kStages[mission]) {
        return false;
    }
    int stars[6 * 4] = {};
    g_Shell.GetAllLevelsStarStatus(stars);
    return g_Shell.m_finishedLevels[mission - 1][stage - 1].m_finished != 0 || stars[(mission - 1) * 4 + stage - 1] > 0;
}

const char* StageTitle(int mission, int stage) {
    static const char* const kTitles[kNumMissions + 1][4] = {
        {},
        {"Seaside Stowaway", "Special Cargo", "Eye of the Storm", "A Chance Meeting"},
        {"Rough Landing", "The Golden Lion", "Operation Repunzel"},
        {"Nijmegen Bridge", "Yard by Yard", "Arnhem Knights"},
        {"On Track", "Riding Out the Storm", "Derailed!"},
        {"Clipping Their Wings", "Enemy Mine", "Under the Radar", "Stealing the Show"},
        {"Your Finest Hour", "Into the Breach"},
    };
    if (mission < 1 || mission > kNumMissions || stage < 1 || stage > kStages[mission]) {
        return "Unknown stage";
    }
    return kTitles[mission][stage - 1];
}

void Update(int screen, float frames) {
    if (s_notice.left > 0.0f) {
        s_notice.left -= frames;
    }
    if (screen != s_screen) {
        s_screen = screen;
        SaveOptions();
    }
    if (s_autosave) {
        s_autosave = false;
        Autosave();
    }
}

void LeavingShell() {
    if (s_autosave) {
        s_autosave = false;
        Autosave();
    }
    SaveOptions();
}

void DrawNotice(CFont* font) {
    if (s_notice.left <= 0.0f || font == NULL) {
        return;
    }
    const CColor was = font->GetColor();
    font->SetColor(CColor(0x80, 0x80, 0x80, 0x80));
    // The top edge: the menus have their button hints at the bottom.
    font->DrawTextCentered(4.0f * g_screen.m_heightScale, s_notice.text);
    font->SetColor(was);
}

}  // namespace savegame
