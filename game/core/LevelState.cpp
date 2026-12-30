// The "level" section of a save (core/LevelState.h).
#include "core/LevelState.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio/Sound.h"
#include "core/GameLoop.h"
#include "core/Main.h"
#include "core/SaveGame.h"
#include "dolphin/os.h"
#include "player/PlayerObject.h"
#include "script/ScriptGameObject.h"
#include "script/ScriptObject.h"
#include "script/ScriptTypes.h"
#include "ui/Pause.h"
#include "ui/UserMessages.h"
#include "weapons/PlayerWeaponObject.h"
#include "weapons/Slots.h"
#include "weapons/Weapon.h"
#include "world/Scene.h"
#include "frontline/hooks.h"
#include "frontline/mods.h"

namespace save = frontline::save;

extern int g_iHighestObjectiveNumber;  // script/BuiltIns.cpp

namespace levelstate {
namespace {

const float kFar = 100000.0f;  // no level reaches this far from its origin
const float kNowhere = 2.0f * kFar;

bool s_resuming;
State s_state;  // what's resumed

bool Asked(const char* name) {
    const char* value = getenv(name);
    return value != NULL && atoi(value) != 0;
}

CPlayerObject* Player() { return g_bInMultiplayerMode ? NULL : g_scene.GetPlayer(0); }

// The player script's data: health, the gun's type, the gun.
int* ScriptData(CPlayerObject* player) {
    BSObject* script = player->m_pScriptObject;
    return script != NULL && script->m_gameObject != NULL ? (int*)script->m_gameObject->GetScriptData() : NULL;
}

int MaxHealth(CPlayerObject* player) {
    BSObject* script = player->m_pScriptObject;
    return script != NULL && script->m_trigger != NULL && script->m_trigger->m_data != NULL
               ? script->m_trigger->m_data->field_0x70
               : 100;
}

// The compartments wanted now, as the last loader named them.
CWorldObject::SCompartmentSet Wanted() {
    CWorldObject::SCompartmentSet set = g_pWorld->m_set;
    // In order, so that two sets of the same ones are alike.
    for (int i = 1; i < 4; i++) {
        for (int j = i; j > 0 && set.m_ids[j] < set.m_ids[j - 1]; j--) {
            const s32 id = set.m_ids[j];
            set.m_ids[j] = set.m_ids[j - 1];
            set.m_ids[j - 1] = id;
        }
    }
    return set;
}

// Every value of a State as a line of text ("level/player/yaw 1.5"), for
// finding the ones that differ. Plain buffers: the C++ library's strings don't
// get on with the game's own allocator.
class Lines final : public save::Archive {
public:
    enum { MAX_LINES = 1024, LINE = 96 };

    char lines[MAX_LINES][LINE];
    int count = 0;

    bool Reading() const override { return false; }
    int Version() const override { return save::kVersion; }
    void Number(const char* key, long long& value, long long, long long, long long) override {
        char text[32];
        snprintf(text, sizeof(text), "%lld", value);
        Add(key, text);
    }
    void Real(const char* key, float& value, float, float, float) override {
        char text[32];
        snprintf(text, sizeof(text), "%.9g", value);  // (every float its own)
        Add(key, text);
    }
    void Bool(const char* key, bool& value, bool) override { Add(key, value ? "yes" : "no"); }
    void Text(const char* key, char* value, size_t, const char*) override { Add(key, value); }
    bool Begin(const char* key) override {
        const size_t length = strlen(m_path);
        snprintf(m_path + length, sizeof(m_path) - length, "%s/", key);
        return true;
    }
    void End() override {
        size_t length = strlen(m_path);
        do {
            length--;
        } while (length > 0 && m_path[length - 1] != '/');
        m_path[length] = 0;
    }
    int List(const char* key, int count, int) override {
        Begin(key);
        return count;
    }
    void Item(int index) override {
        char number[16];
        snprintf(number, sizeof(number), "%d", index);
        Begin(number);
    }

private:
    void Add(const char* key, const char* value) {
        if (count < MAX_LINES) {
            snprintf(lines[count++], LINE, "%s%s %s", m_path, key, value);
        }
    }
    char m_path[LINE] = "";
};

// Logs the values that differ between two States: as saved and as they are,
// either of which may lack a gun or an objective. True if none do.
bool Compare(const char* what, State& saved, State& now) {
    Lines* all = (Lines*)malloc(sizeof(Lines) * 2);
    State* const states[2] = {&saved, &now};
    for (int i = 0; i < 2; i++) {
        Fields(*new (&all[i]) Lines, *states[i]);
    }
    int different[2] = {0, 0};
    for (int side = 0; side < 2; side++) {
        const Lines& mine = all[side];
        const Lines& other = all[1 - side];
        for (int i = 0; i < mine.count; i++) {
            bool found = false;
            for (int j = 0; j < other.count && !found; j++) {
                found = strcmp(mine.lines[i], other.lines[j]) == 0;
            }
            if (!found) {
                different[side]++;
                fprintf(stderr, "[level check] %s: %s %s\n", what, side == 0 ? "saved" : "now  ", mine.lines[i]);
            }
        }
    }
    const int worst = different[0] > different[1] ? different[0] : different[1];
    fprintf(stderr, "[level check] %s: %d values, %d different\n", what, all[0].count, worst);
    free(all);
    return worst == 0;
}

// The guns, health and objectives, which the level's scripts hand out at its
// start.
void RestoreGuns(CPlayerObject* player, const State& state) {
    for (int i = 0; i < newguns::kSlots; i++) {
        CPlayerWeaponObject* slot = player->m_weapons[i];
        if (slot == NULL || slot->m_pWeapon == NULL || !state.guns[i].there) {
            continue;
        }
        CWeapon* weapon = slot->m_pWeapon;
        const int most = weapon->m_pProperties->m_maxAmmo;
        weapon->m_clipAmmo = state.guns[i].clip;
        weapon->m_reserveAmmo = state.guns[i].reserve < most ? state.guns[i].reserve : most;
        // Saved while reloading: an empty clip starts that again by itself.
        weapon->m_bReloading = false;
        weapon->m_shootType = WEAPON_SHOOT_NONE;
        slot->m_selectable = state.guns[i].carried;
    }
    if (state.gun < 0 && player->m_curWeapon >= 0) {
        player->m_weapons[player->m_curWeapon]->m_active = 0;
        player->m_curWeapon = -1;
        if (int* data = ScriptData(player)) {
            data[1] = -1;
            data[2] = 0;
        }
    } else if (state.gun >= 0 && state.gun != player->m_curWeapon) {
        // (One of ours isn't there with its setting off: then any he has.)
        if (!player->CycleWeapon(1, state.gun) && state.gun >= newguns::kFirst && player->m_curWeapon < 0) {
            player->CycleWeapon(1, -1);
        }
    }
}

void RestoreObjectives(const State& state) {
    ClearObjectives();
    for (int i = 0; i < kMaxObjectives; i++) {
        const Objective& objective = state.objectives[i];
        if (objective.message >= 0 && objective.message < umTable.m_count) {
            AddObjective(i + 1, objective.message);
            theObjectiveList.m_entries[i].m_done = objective.done;
        }
    }
    g_iHighestObjectiveNumber = state.highestObjective;
}

}  // namespace

const char* CannotSave() {
    CPlayerObject* player = Player();
    if (player == NULL) {
        return "in multiplayer";
    }
    if (player->m_dead || player->m_deathTime > 0.0f || ScriptData(player) == NULL || ScriptData(player)[0] <= 0) {
        return "dead";
    }
    if (g_uiGameState & GAMESTATE_LEVEL_DONE) {
        return "the stage is over";
    }
    if (player->m_ui.m_letterbox || player->m_hideWeapon) {
        return "in a scene";
    }
    if (player->m_onMG || player->m_mounting) {
        return "at a mounted gun";
    }
    if (player->m_attached || player->m_onPath) {
        return "being carried";
    }
    if (player->m_climbing) {
        return "on a ladder";
    }
    if (!player->m_onGround || player->m_flying || player->m_falling) {
        return "in the air";
    }
    if (player->m_cookTime >= 0.0f || player->m_grenadeHoldTime >= 0.0f) {
        return "holding a live grenade";
    }
    return NULL;
}

void Capture(State& state) {
    CPlayerObject* player = Player();
    state = {};
    state.mission = g_Shell.Get_currentMission();
    state.stage = g_Shell.Get_currentStage();
    state.difficulty = g_Shell.Get_currentDifficulty();
    state.mods = NativeMods();
    state.time = NativeTimeOfDay();
    state.compartments = Wanted();
    state.speechBank = SpeechBank();

    player->GetPosition(state.position);
    state.yaw = player->m_yaw;
    state.pitch = player->m_pitch;
    state.eyeHeight = player->m_eyeHeight;
    state.crouched = player->m_crouched;
    const int* data = ScriptData(player);
    state.health = data != NULL ? data[0] : 1;
    state.gun = player->m_curWeapon;
    for (int i = 0; i < newguns::kSlots; i++) {
        const CPlayerWeaponObject* slot = player->m_weapons[i];
        if (slot != NULL && slot->m_pWeapon != NULL) {
            state.guns[i].there = true;
            state.guns[i].carried = slot->m_selectable;
            state.guns[i].clip = slot->m_pWeapon->m_clipAmmo;
            state.guns[i].reserve = slot->m_pWeapon->m_reserveAmmo;
        }
    }

    for (int i = 0; i < kMaxObjectives; i++) {
        const SObjective& objective = theObjectiveList.m_entries[i];
        state.objectives[i].message = objective.m_text != NULL ? objective.m_message : -1;
        state.objectives[i].done = objective.m_text != NULL && objective.m_done;
    }
    state.highestObjective = g_iHighestObjectiveNumber;
    state.objectivesDone = g_Shell.m_objectivesDone;
    state.stats = g_Shell.m_levelStats;
}

bool Fields(save::Archive& ar, State& state) {
    const bool reading = ar.Reading();
    if (reading) {
        state = {};
    }
    const bool there = ar.Begin("level");
    ar.Int("mission", state.mission, 0, 1, 6);
    ar.Int("stage", state.stage, 0, 1, 4);
    ar.Int("difficulty", state.difficulty, 1, 1, 3);
    ar.Int("timeOfDay", state.time, NATIVE_TIME_ORIGINAL, NATIVE_TIME_ORIGINAL, NATIVE_TIME_DAY);
    ar.Begin("mods");
    for (int i = 0; i < NATIVE_NUM_MODS; i++) {
        bool on = (state.mods >> i & 1) != 0;
        ar.Bool(NativeModKey(i), on, false);
        if (reading) {
            state.mods |= (u32)on << i;
        }
    }
    ar.End();
    // The last loader's set. Without all four the level goes by its first set
    // (Compartments), until the player walks into the next loader.
    if (reading) {
        state.compartments = {{-1, -1, -1, -1}};
    }
    const int compartments = ar.List("compartments", 4, 4);
    for (int i = 0; i < compartments; i++) {
        ar.Item(i);
        ar.Int("number", state.compartments.m_ids[i], -1, 0, 1000);
        ar.End();
    }
    ar.End();
    ar.Int("speechBank", state.speechBank, 0, 0, 99);

    ar.Begin("player");
    ar.Real("x", state.position.x, kNowhere, -kFar, kFar);
    ar.Real("y", state.position.y, kNowhere, -kFar, kFar);
    ar.Real("z", state.position.z, kNowhere, -kFar, kFar);
    ar.Real("yaw", state.yaw, 0.0f, -100.0f, 100.0f);
    ar.Real("pitch", state.pitch, 0.0f, -1.6f, 1.6f);
    ar.Real("eyeHeight", state.eyeHeight, 1.1f, 0.0f, 2.0f);  // 0 crouched
    ar.Flag("crouched", state.crouched, false);
    ar.Int("health", state.health, 100, 1, 1000);
    ar.Int("gun", state.gun, -1, -1, newguns::kSlots - 1);
    ar.End();

    // By weapon number, only the ones the level has.
    ar.Begin("guns");
    for (int i = 0; i < newguns::kSlots; i++) {
        Gun& gun = state.guns[i];
        if (!reading && !gun.there) {
            continue;
        }
        char number[8];
        snprintf(number, sizeof(number), "%d", i);
        gun.there = ar.Begin(number);
        ar.Flag("carried", gun.carried, false);
        ar.Int("clip", gun.clip, 0, 0, 999);
        ar.Int("reserve", gun.reserve, 0, 0, 9999);
        ar.End();
    }
    ar.End();

    ar.Begin("objectives");
    for (int i = 0; i < kMaxObjectives; i++) {
        Objective& objective = state.objectives[i];
        if (!reading && objective.message < 0) {
            continue;
        }
        char number[8];
        snprintf(number, sizeof(number), "%d", i + 1);
        ar.Begin(number);
        ar.Int("message", objective.message, -1, 0, 0xFFFF);
        ar.Flag("done", objective.done, false);
        ar.End();
    }
    ar.Int("highest", state.highestObjective, 0, 0, kMaxObjectives);
    ar.Int("completed", state.objectivesDone, 0, 0, 127);
    ar.End();

    ar.Begin("results");
    ar.Int("frames", state.stats.m_time, 0, 0, 0xFFFFFFFFll);
    savegame::ShotStats(ar, state.stats);
    ar.End();
    ar.End();

    if (!reading) {
        return true;
    }
    return there && state.mission != 0 && state.stage != 0 && fabsf(state.position.x) <= kFar &&
           fabsf(state.position.y) <= kFar && fabsf(state.position.z) <= kFar;
}

bool Resume(int* mission, int* stage, int* difficulty) {
    if (!Asked("FRONTLINE_LEVEL_LOAD")) {
        return false;
    }
    const save::Status status = savegame::ReadLevel(s_state);
    if (!save::Loaded(status)) {
        fprintf(stderr, "frontline: level: the autosave has no level to start in (%d)\n", status);
        return false;
    }
    s_resuming = true;
    NativeHoldLevel(s_state.mods, s_state.time);
    *mission = s_state.mission;
    *stage = s_state.stage;
    *difficulty = s_state.difficulty;
    fprintf(stderr, "frontline: level: starting inside %d_%d\n", s_state.mission, s_state.stage);
    return true;
}

const CWorldObject::SCompartmentSet& Compartments(const CWorldObject::SCompartmentSet& start) {
    if (!s_resuming) {
        return start;
    }
    for (int i = 0; i < 4; i++) {
        const s32 id = s_state.compartments.m_ids[i];
        if (id < 0 || id >= g_pWorld->m_numCompartments) {
            fprintf(stderr, "frontline: level: the save's compartments aren't this level's; using its first ones\n");
            return start;
        }
    }
    return s_state.compartments;
}

void Restore() {
    CPlayerObject* player = Player();
    if (!s_resuming || player == NULL) {
        return;
    }
    s_resuming = false;
    player->NativePlace(s_state.position, s_state.yaw, s_state.pitch, s_state.eyeHeight, s_state.crouched);
    if (int* data = ScriptData(player)) {
        const int most = MaxHealth(player);
        data[0] = s_state.health < most ? s_state.health : most;
    }
    if (s_state.speechBank != 0) {
        UseSpeechBank(s_state.speechBank);
    }
    RestoreGuns(player, s_state);
    slots::Restored();
    RestoreObjectives(s_state);
    g_Shell.m_objectivesDone = s_state.objectivesDone;
    g_Shell.m_levelStats = s_state.stats;

    static State now;
    Capture(now);
    Compare("restored", s_state, now);
}

// FRONTLINE_PLACE=<seconds>:<x>,<y>,<z>,<yaw>[,<pitch>][;<seconds>:...]: puts the player
// there, standing, at those times. (A level started with FRONTLINE_LEVEL_LOAD would too,
// but nothing in one is animated.)
static void PlaceTick(float seconds) {
    static const char* s_next = getenv("FRONTLINE_PLACE");
    float at, x, y, z, yaw, pitch = 0.0f;
    if (s_next == NULL || sscanf(s_next, "%f:%f,%f,%f,%f,%f", &at, &x, &y, &z, &yaw, &pitch) < 5) {
        s_next = NULL;
        return;
    }
    CPlayerObject* player = Player();
    if (seconds < at || player == NULL) {
        return;
    }
    player->NativePlace(CVector3(x, y, z), yaw, pitch, 1.1f, false);
    fprintf(stderr, "frontline: level: the player is at %.1f %.1f %.1f\n", x, y, z);
    s_next = strchr(s_next, ';');
    s_next = s_next != NULL ? s_next + 1 : NULL;
}

static float s_played;  // frames; a level change reboots, which clears it

float Seconds() { return s_played / 60.0f; }

void Tick(float dt) {
    static const char* const s_after = getenv("FRONTLINE_LEVEL_SAVE");
    static const bool s_check = Asked("FRONTLINE_LEVEL_LOAD");
    static bool s_saved, s_checked;
    static const char* s_reason;
    static State now;
    s_played += dt;
    NativeLevelClock(Seconds());
    PlaceTick(Seconds());
    // What the level's scripts have changed since, starting over.
    if (s_check && !s_checked && s_state.mission != 0 && s_played >= 5.0f * 60.0f) {
        s_checked = true;
        Capture(now);
        Compare("5 s later", s_state, now);
    }
    if (s_after == NULL || s_saved || s_played < (float)atof(s_after) * 60.0f) {
        return;
    }
    const char* reason = CannotSave();
    if (reason != NULL) {
        if (reason != s_reason) {
            fprintf(stderr, "frontline: level: can't save yet: %s\n", reason);
            s_reason = reason;
        }
        return;
    }
    s_saved = true;
    Capture(now);
    const s64 start = OSGetTime();
    const save::Status status = savegame::AutosaveLevel(now);
    fprintf(stderr, "frontline: level: saved %d_%d (%d) in %.1f ms\n", now.mission, now.stage, status,
            (double)(OSGetTime() - start) * 1000.0 / OS_TIMER_CLOCK);
}

}  // namespace levelstate
