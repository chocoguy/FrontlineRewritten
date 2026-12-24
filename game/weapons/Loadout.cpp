// The guns there are to pick before a stage, and the ones picked (weapons/Loadout.h).
#include "weapons/Loadout.h"

#include <cstdio>
#include <cstdlib>

#include "frontline/hooks.h"
#include "ui/ShellMenu.h"
#include "weapons/NewGuns.h"
#include "weapons/RewrittenWeapons.h"

namespace loadout {
namespace {

// The player's guns in the screen's order, named as the disc names them.
const struct {
    int type;
    const char* name;
    const char* picture;
} kGuns[] = {
    {14, "M1 Garand", "RifleShell"},
    {15, "Springfield '03", "RifleShell"},
    {newguns::kKar98k, "Kar98k", "RifleShell"},
    {16, "Gewehr 43", "RifleShell"},
    {20, "Thompson", "smgshell"},
    {21, "MP-40", "smgshell"},
    {24, "STG-44", "BARSTGShell"},
    {25, "B.A.R.", "BARSTGShell"},
    {29, "Shotgun", "shotgunshell"},
    {6, "Colt .45", "PistolShell"},
    {7, "Walther P38", "PistolShell"},
    {8, "Silenced Pistol", "PistolShell"},
    {30, "Bazooka", "bazookashell"},
    {32, "Panzerschreck", "bazookashell"},
    {newguns::kCarrotRifle, "Carrot Rifle", "RifleShell"},
};
enum { kNumGuns = sizeof(kGuns) / sizeof(kGuns[0]) };
static_assert(kNumGuns <= kMaxGuns, "no room for them all");

// The stages as they're played: D-Day is mission 6.
const struct {
    int mission, stages;
} kCampaign[] = {{6, 2}, {1, 4}, {2, 3}, {3, 3}, {4, 3}, {5, 4}};

int s_mission, s_stage;  // whose the picked ones are; 0: none
int s_picked[NATIVE_GUN_SLOTS];

// Its stars count too: "BALLOWAX" gives them for every stage, and saves may lack the rest.
bool Finished(int mission, int stage, const int* stars) {
    const int at = (mission - 1) * 4 + stage - 1;
    return g_Shell.m_finishedLevels[mission - 1][stage - 1].m_finished != 0 || stars[at] > 0;
}

const char* NameOf(int gun) {
    static char renamed[kNumGuns][32];
    const bool ours = NativeWeaponNamesOn() && NativeWeaponRename(kGuns[gun].name, renamed[gun], sizeof(renamed[gun]));
    return ours ? renamed[gun] : kGuns[gun].name;
}

int Find(const Choice& choice, int type) {
    for (int i = 0; i < choice.count; i++) {
        if (choice.guns[i].type == type && choice.guns[i].open) {
            return i;
        }
    }
    return -1;
}

// Puts the gun in the first empty place, unless it's in the other.
void Put(int (&places)[NATIVE_GUN_SLOTS], int gun) {
    for (int& place : places) {
        if (place == gun || gun < 0) {
            return;
        }
        if (place < 0) {
            place = gun;
            return;
        }
    }
}

}  // namespace

bool For(int mission, int stage, Choice* choice) {
    static NativeStageGuns s_guns;  // (large)
    if (!NativeGunsIn(mission, stage, &s_guns) || s_guns.story) {
        return false;
    }
    *choice = {};
    choice->mission = mission;
    choice->stage = stage;
    int most[kNumGuns], start[NATIVE_GUN_SLOTS] = {-1, -1};
    for (int i = 0; i < s_guns.numStart; i++) {
        start[i] = s_guns.start[i];
    }
    for (int i = 0; i < kNumGuns; i++) {
        most[i] = s_guns.most[kGuns[i].type];
    }

    // Who unlocks what: the first stage in the campaign, and whether any is finished.
    struct {
        bool open;
        int mission, stage;
    } unlocked[kNumGuns] = {};
    int stars[6 * 4] = {};
    g_Shell.GetAllLevelsStarStatus(stars);
    for (const auto& part : kCampaign) {
        for (int s = 1; s <= part.stages; s++) {
            if (!NativeGunsIn(part.mission, s, &s_guns)) {
                continue;
            }
            const bool finished = Finished(part.mission, s, stars);
            for (int i = 0; i < kNumGuns; i++) {
                for (int u = 0; u < s_guns.numUnlocks; u++) {
                    if (s_guns.unlocks[u] != kGuns[i].type) {
                        continue;
                    }
                    unlocked[i].open = unlocked[i].open || finished;
                    if (unlocked[i].mission == 0) {
                        unlocked[i].mission = part.mission;
                        unlocked[i].stage = s;
                    }
                }
            }
        }
    }

    // The open ones, then the rest by when they come.
    const auto add = [&](int i, bool open) {
        const bool issued = kGuns[i].type == start[0] || kGuns[i].type == start[1];
        choice->guns[choice->count++] = {kGuns[i].type, NameOf(i), kGuns[i].picture, StartRounds(most[i]), issued, open,
                                         unlocked[i].mission, unlocked[i].stage};
    };
    bool open[kNumGuns];
    for (int i = 0; i < kNumGuns; i++) {
        const int type = kGuns[i].type;
        open[i] = unlocked[i].open || type == start[0] || type == start[1] ||
                  (type == newguns::kCarrotRifle && NativeCarrotRifle());
        if (open[i]) {
            add(i, true);
        }
    }
    for (const auto& part : kCampaign) {
        for (int s = 1; s <= part.stages; s++) {
            for (int i = 0; i < kNumGuns; i++) {
                if (!open[i] && unlocked[i].mission == part.mission && unlocked[i].stage == s) {
                    add(i, false);
                }
            }
        }
    }

    for (int i = 0; i < NATIVE_GUN_SLOTS; i++) {
        choice->picked[i] = choice->issued[i] = -1;
    }
    for (int i = 0; i < NATIVE_GUN_SLOTS; i++) {
        Put(choice->issued, Find(*choice, start[i]));
    }
    for (int type : g_Shell.m_loadout) {
        Put(choice->picked, type != 0 ? Find(*choice, type) : -1);
    }
    // Without a last choice, or one that's locked again: the stage's own, then any.
    for (int gun : choice->issued) {
        Put(choice->picked, gun);
    }
    for (int i = 0; i < choice->count && choice->guns[i].open; i++) {
        Put(choice->picked, i);
        Put(choice->issued, i);
    }
    return choice->picked[0] >= 0;
}

void Remember(const int types[NATIVE_GUN_SLOTS]) {
    for (int i = 0; i < NATIVE_GUN_SLOTS; i++) {
        g_Shell.m_loadout[i] = types[i] > 0 ? types[i] : 0;
    }
}

void Pick(int mission, int stage, const int types[NATIVE_GUN_SLOTS]) {
    s_mission = mission;
    s_stage = stage;
    for (int i = 0; i < NATIVE_GUN_SLOTS; i++) {
        s_picked[i] = types[i];
    }
    Remember(types);
}

int Picked(int mission, int stage, int types[NATIVE_GUN_SLOTS]) {
    static const char* const s_test = getenv("FRONTLINE_LOADOUT");
    if (s_test != NULL && s_test[0] != 0) {
        return sscanf(s_test, "%d,%d", &types[0], &types[1]);
    }
    if (mission != s_mission || stage != s_stage) {
        return 0;
    }
    int count = 0;
    for (int type : s_picked) {
        if (type > 0) {
            types[count++] = type;
        }
    }
    return count;
}

}  // namespace loadout
