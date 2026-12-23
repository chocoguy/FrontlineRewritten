// Checks the save files (frontline/save.h, docs/port/save-plan.md) without the
// game, in a temporary folder:
//   build/ninja/tests/savetest/frontline_savetest
// Run with "--write <folder>", it writes one save over and over until killed:
// the test starts itself that way, to see what a crash leaves.

#include <dirent.h>
#include <signal.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>

#include "frontline/platform.h"
#include "frontline/save.h"

extern char** environ;

using namespace frontline;

namespace {

int g_checks, g_failures;

#define EXPECT(cond)                                              \
    do {                                                          \
        g_checks++;                                               \
        if (!(cond)) {                                            \
            std::printf("  FAIL line %d: %s\n", __LINE__, #cond); \
            g_failures++;                                         \
        }                                                         \
    } while (0)

// Something like what the game saves.
struct Game {
    int mission = 6;
    unsigned char difficulty = 1;
    unsigned kills = 0;
    float health = 100;
    bool subtitles = false;
    unsigned char crosshair = 1;
    char player[12] = "PLAYER 1";
    int ammo[3] = {0, 0, 0};
    int numAmmo = 3;
    bool level = false;
    float x = 0;
    int runs = 0;  // how often the fields ran

    bool operator==(const Game& o) const {
        return mission == o.mission && difficulty == o.difficulty && kills == o.kills && health == o.health &&
               subtitles == o.subtitles && crosshair == o.crosshair && std::strcmp(player, o.player) == 0 &&
               ammo[0] == o.ammo[0] && ammo[1] == o.ammo[1] && ammo[2] == o.ammo[2] && level == o.level && x == o.x;
    }
};

void Fields(save::Archive& ar, void* context) {
    Game& g = *(Game*)context;
    g.runs++;
    ar.Begin("campaign");
    ar.Int("mission", g.mission, 6, 1, 6);
    ar.Int("difficulty", g.difficulty, 1, 1, 3);
    ar.Int("kills", g.kills, 0, 0, 0xFFFFFFFFll);
    ar.Real("health", g.health, 100, 0, 100);
    ar.Bool("subtitles", g.subtitles, false);
    ar.Flag("crosshair", g.crosshair, true);
    ar.Text("player", g.player, sizeof(g.player), "PLAYER 1");
    const int n = ar.List("ammo", g.numAmmo, 3);
    for (int i = 0; i < 3; i++) {
        if (ar.Reading() || i < n) {
            ar.Item(i);
            ar.Int("rounds", g.ammo[i], 0, 0, 999);
            ar.End();
        }
    }
    ar.End();
    ar.End();
    if (ar.Reading() || g.level) {
        g.level = ar.Begin("level");
        ar.Real("x", g.x, 0, -10000, 10000);
        ar.End();
    }
}

Game Played() {
    Game g;
    g.mission = 3;
    g.difficulty = 3;
    g.kills = 4000000000u;
    g.health = 0.1f;
    g.subtitles = true;
    g.crosshair = 0;
    std::strcpy(g.player, "J\xFCrgen \"/\\");  // Latin-1, and what JSON escapes
    g.ammo[0] = 30;
    g.ammo[1] = 7;
    g.ammo[2] = 999;
    return g;
}

save::Summary About(const char* name, int mission, int stage, int difficulty) {
    save::Summary s = {};
    std::snprintf(s.name, sizeof(s.name), "%s", name);
    s.mission = mission;
    s.stage = stage;
    s.difficulty = difficulty;
    return s;
}

std::string g_root, g_folder;

// An empty folder for the next check.
void Fresh(const char* name) {
    std::printf("%s\n", name);
    static int n;
    g_folder = g_root + "/" + std::to_string(++n);
    SetSaveFolder(g_folder.c_str());
}

std::string Path(const char* id) { return g_folder + "/" + id + ".json"; }

bool Exists(const std::string& path) { return access(path.c_str(), F_OK) == 0; }

std::string Slurp(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
}

void Spill(const std::string& path, const std::string& text) {
    std::ofstream(path, std::ios::binary | std::ios::trunc) << text;
}

// `from` in the file at `path`, once, becomes `to`.
void Edit(const std::string& path, const char* from, const char* to) {
    std::string text = Slurp(path);
    const size_t at = text.find(from);
    EXPECT(at != std::string::npos);
    if (at != std::string::npos) {
        Spill(path, text.replace(at, std::strlen(from), to));
    }
}

int Files() {
    int count = 0;
    if (DIR* dir = opendir(g_folder.c_str())) {
        while (const dirent* e = readdir(dir)) {
            count += e->d_name[0] != '.';
        }
        closedir(dir);
    }
    return count;
}

save::Status WriteAuto(const Game& game, const char* name) {
    Game g = game;
    return save::WriteAutosave(About(name, 1, 2, g.difficulty), Fields, &g);
}

int g_written, g_removed;

void RoundTrip() {
    Fresh("round trip");
    SetSaveChangeCallback([](const char*, bool removed) { (removed ? g_removed : g_written)++; });
    Game g = Played();
    char id[save::kIdSize] = "";
    EXPECT(save::Write(id, About("Stra\xDF" "e", 3, 2, 3), Fields, &g) == save::kOk);
    EXPECT(std::strncmp(id, "save-", 5) == 0);
    EXPECT(g_written == 1);
    EXPECT(Files() == 1);
    Game back;
    EXPECT(save::Read(id, Fields, &back) == save::kOk);
    EXPECT(back == g);

    save::Info info[4];
    EXPECT(save::List(info, 4) == 1);
    EXPECT(std::strcmp(info[0].id, id) == 0);
    EXPECT(info[0].status == save::kOk);
    EXPECT(std::strcmp(info[0].summary.name, "Stra\xDF" "e") == 0);
    EXPECT(info[0].summary.mission == 3 && info[0].summary.stage == 2 && info[0].summary.difficulty == 3);
    EXPECT(std::llabs(info[0].time - (long long)time(nullptr)) < 5);
    EXPECT(!info[0].hasLevel);

    // Over the same save, with a level this time.
    g.level = true;
    g.x = -12.625f;
    g.mission = 4;
    EXPECT(save::Write(id, About("Again", 4, 1, 3), Fields, &g) == save::kOk);
    EXPECT(save::List(info, 4) == 1);
    EXPECT(info[0].hasLevel);
    back = Game();
    EXPECT(save::Read(id, Fields, &back) == save::kOk);
    EXPECT(back == g);

    EXPECT(save::Delete(id) == save::kOk);
    EXPECT(g_removed == 1);
    EXPECT(Files() == 0);  // the .bak too
    EXPECT(save::Read(id, Fields, &back) == save::kMissing);
    EXPECT(save::Delete(id) == save::kMissing);
    SetSaveChangeCallback(nullptr);
}

void BadValues() {
    Fresh("missing and unusable values");
    Game g = Played();
    char id[save::kIdSize] = "";
    save::Write(id, About("x", 1, 1, 1), Fields, &g);
    const std::string good = Slurp(Path(id));
    const Game fallback;
    auto read = [&](const char* from, const char* to) {
        Spill(Path(id), good);
        Edit(Path(id), from, to);
        Game back = Played();
        back.x = 5;
        EXPECT(save::Read(id, Fields, &back) == save::kOk);
        return back;
    };
    // Whole sections, then one value at a time; the rest stays.
    EXPECT(read("\"campaign\"", "\"other\"") == fallback);
    EXPECT(read("\"mission\" : 3", "\"mission\" : 7").mission == 6);
    EXPECT(read("\"mission\" : 3", "\"mission\" : 7").difficulty == 3);
    EXPECT(read("\"mission\" : 3", "\"mission\" : -1").mission == 6);
    EXPECT(read("\"mission\" : 3", "\"mission\" : 2.5").mission == 6);
    EXPECT(read("\"mission\" : 3", "\"mission\" : 2.0").mission == 2);
    EXPECT(read("\"mission\" : 3", "\"mission\" : 1e300").mission == 6);
    EXPECT(read("\"mission\" : 3", "\"mission\" : 18446744073709551615").mission == 6);
    EXPECT(read("\"mission\" : 3", "\"mission\" : \"3\"").mission == 6);
    EXPECT(read("\"mission\" : 3", "\"mission\" : true").mission == 6);
    EXPECT(read("\"mission\" : 3", "\"mission\" : null").mission == 6);
    EXPECT(read("\"mission\" : 3", "\"mission\" : [3]").mission == 6);
    EXPECT(read("\"kills\" : 4000000000", "\"kills\" : 4294967296").kills == 0);
    EXPECT(read("\"health\" : 0.1", "\"health\" : 900.1").health == 100);
    EXPECT(read("\"subtitles\" : true", "\"subtitles\" : 1").subtitles == false);
    EXPECT(read("\"crosshair\" : false", "\"crosshair\" : \"no\"").crosshair == 1);
    EXPECT(std::strcmp(read("\"player\" : \"J", "\"player\" : 5, \"was\" : \"J").player, "PLAYER 1") == 0);
    EXPECT(std::strcmp(read("\"player\" : \"J", "\"player\" : \"A far too long name, J").player, "A far too l") == 0);
    EXPECT(std::strlen(read("\"player\" : \"J", "\"player\" : \"\\u0000\\n\\u65e5J").player) < sizeof(g.player));
    EXPECT(read("\"ammo\" : [", "\"ammo\" : [ 1, {}, ").ammo[2] == 30);
    EXPECT(read("\"ammo\" : [", "\"ammo\" : 3, \"was\" : [").ammo[0] == 0);
    // A value that isn't a number is written as its fallback.
    g.health = std::numeric_limits<float>::quiet_NaN();
    EXPECT(save::Write(id, About("x", 1, 1, 1), Fields, &g) == save::kOk);
    Game back;
    EXPECT(save::Read(id, Fields, &back) == save::kOk && back.health == 100);
}

void Damage() {
    Fresh("damaged files");
    Game first = Played(), second = Played();
    first.kills = 1;
    second.kills = 2;
    char id[save::kIdSize] = "";
    save::Write(id, About("first", 1, 1, 1), Fields, &first);
    save::Write(id, About("second", 1, 1, 1), Fields, &second);
    const std::string path = Path(id), good = Slurp(path);
    EXPECT(Exists(path + ".bak"));
    const std::string bad[] = {"", good.substr(0, good.size() / 2), "[]", "{}", std::string(100, '\0'),
                               std::string(9 << 20, ' ')};
    save::Info info;
    for (const std::string& text : bad) {
        Spill(path, text);
        Game back;
        EXPECT(save::Read(id, Fields, &back) == save::kRecovered && back.kills == 1);
        EXPECT(save::List(&info, 1) == 1 && info.status == save::kRecovered);
        EXPECT(std::strcmp(info.summary.name, "first") == 0);
    }
    // Writing over the damaged file doesn't put it in the good copy's place.
    EXPECT(save::Write(id, About("third", 1, 1, 1), Fields, &second) == save::kOk);
    Spill(path, "{");
    Game back;
    EXPECT(save::Read(id, Fields, &back) == save::kRecovered && back.kills == 1);
    // The file gone (a crash between two renames), then both damaged.
    unlink(path.c_str());
    EXPECT(save::Read(id, Fields, &back) == save::kRecovered);
    EXPECT(save::List(&info, 1) == 1);
    Spill(path, "{");
    Spill(path + ".bak", "{");
    const int runs = back.runs;
    EXPECT(save::Read(id, Fields, &back) == save::kDamaged);
    EXPECT(back.runs == runs);  // the game isn't touched
    EXPECT(save::List(&info, 1) == 1 && info.status == save::kDamaged && info.summary.name[0] == 0);
    EXPECT(save::Delete(id) == save::kOk && Files() == 0);
}

void NewerVersion() {
    Fresh("a newer version's files");
    Game g = Played();
    char id[save::kIdSize] = "";
    save::Write(id, About("future", 2, 1, 2), Fields, &g);
    Edit(Path(id), "\"version\" : 1", "\"version\" : 2");
    const std::string newer = Slurp(Path(id));
    Game back;
    EXPECT(save::Read(id, Fields, &back) == save::kNewer && back.runs == 0);
    EXPECT(save::Write(id, About("mine", 1, 1, 1), Fields, &g) == save::kNewer);
    EXPECT(Slurp(Path(id)) == newer);
    save::Info info[4];
    EXPECT(save::List(info, 4) == 1 && info[0].status == save::kNewer);
    EXPECT(std::strcmp(info[0].summary.name, "future") == 0);

    // The game's own files: the newer one is kept beside.
    WriteAuto(g, "auto");
    Edit(Path("autosave"), "\"version\" : 1", "\"version\" : 2");
    EXPECT(WriteAuto(g, "auto 2") == save::kOk);
    EXPECT(save::List(info, 4) == 3);
    EXPECT(std::strcmp(info[0].id, "autosave") == 0 && info[0].status == save::kOk);
    EXPECT(info[1].status == save::kNewer && info[2].status == save::kNewer);
    save::WriteSettings(Fields, &g);
    Edit(Path("settings"), "\"version\" : 1", "\"version\" : 2");
    EXPECT(save::ReadSettings(Fields, &back) == save::kNewer);
    EXPECT(save::WriteSettings(Fields, &g) == save::kOk);
    EXPECT(save::ReadSettings(Fields, &back) == save::kOk && back == g);
    EXPECT(Exists(Path("settings-newer")));
}

void Rotation() {
    Fresh("the previous autosave");
    Game g = Played(), back;
    auto kills = [&](const char* id) {
        back = Game();
        return save::Loaded(save::Read(id, Fields, &back)) ? (int)back.kills : -1;
    };
    save::CampaignChanged();
    g.kills = 1;
    EXPECT(WriteAuto(g, "a") == save::kOk);  // nothing to keep yet
    EXPECT(kills("autosave-previous") == -1);
    g.kills = 2;
    WriteAuto(g, "a");
    EXPECT(kills("autosave") == 2 && kills("autosave-previous") == -1);
    save::CampaignChanged();
    EXPECT(kills("autosave") == 2);  // nothing moves until there's a new one
    g.kills = 10;
    WriteAuto(g, "b");
    EXPECT(kills("autosave") == 10 && kills("autosave-previous") == 2);
    g.kills = 11;
    WriteAuto(g, "b");
    EXPECT(kills("autosave") == 11 && kills("autosave-previous") == 2);
    // Kept from the copy before, if the autosave is damaged.
    Spill(Path("autosave"), "{");
    save::CampaignChanged();
    g.kills = 20;
    WriteAuto(g, "c");
    EXPECT(kills("autosave") == 20 && kills("autosave-previous") == 10);

    // The list: the game's own first, then the newest.
    char ids[3][save::kIdSize] = {};
    for (int i = 0; i < 3; i++) {
        save::Write(ids[i], About("m", 1, 1, 1), Fields, &g);
        std::string text = Slurp(Path(ids[i]));
        const size_t at = text.find("\"saved\" : \"");
        const char* dates[] = {"2026-01-02", "2026-03-01", "2025-12-31"};
        Spill(Path(ids[i]), text.replace(at + 11, 10, dates[i]));
    }
    Spill(g_folder + "/notes.json", "{}");
    Spill(g_folder + "/save-Bad Name.json", "{}");
    save::Info info[8];
    EXPECT(save::List(info, 8) == 5);
    EXPECT(std::strcmp(info[0].id, "autosave") == 0 && std::strcmp(info[1].id, "autosave-previous") == 0);
    EXPECT(std::strcmp(info[2].id, ids[1]) == 0 && std::strcmp(info[3].id, ids[0]) == 0 &&
           std::strcmp(info[4].id, ids[2]) == 0);
    EXPECT(save::List(info, 2) == 5);  // the count is all of them
    EXPECT(save::List(nullptr, 0) == 5);
}

void Settings() {
    Fresh("settings");
    SetSaveChangeCallback([](const char*, bool) { g_written++; });
    Game g = Played(), back;
    g_written = 0;
    EXPECT(save::ReadSettings(Fields, &back) == save::kMissing && back.runs == 0);
    EXPECT(save::WriteSettings(Fields, &g) == save::kOk && g_written == 1);
    EXPECT(save::WriteSettings(Fields, &g) == save::kOk && g_written == 1);  // nothing changed
    g.health = 50.5f;
    EXPECT(save::WriteSettings(Fields, &g) == save::kOk && g_written == 2);
    EXPECT(save::ReadSettings(Fields, &back) == save::kOk && back == g);
    EXPECT(save::List(nullptr, 0) == 0);  // it isn't a save
    SetSaveChangeCallback(nullptr);
}

void Refused() {
    Fresh("what can't be done");
    Game g = Played(), back;
    // Ids are file names: nothing gets out of the folder.
    Spill(g_root + "/outside.json", "{}");
    char bad[save::kIdSize] = "../outside";
    EXPECT(save::Write(bad, About("x", 1, 1, 1), Fields, &g) == save::kFailed);
    EXPECT(save::Read(bad, Fields, &back) == save::kMissing && save::Delete(bad) == save::kMissing);
    EXPECT(save::Delete("settings") == save::kMissing);
    char own[save::kIdSize] = "autosave";
    EXPECT(save::Write(own, About("x", 1, 1, 1), Fields, &g) == save::kFailed);
    EXPECT(Slurp(g_root + "/outside.json") == "{}");

    // A folder that can't be written: the old save stays.
    g.kills = 1;
    save::CampaignChanged();
    WriteAuto(g, "a");
    chmod(g_folder.c_str(), 0555);
    g.kills = 2;
    char id[save::kIdSize] = "";
    EXPECT(save::Write(id, About("x", 1, 1, 1), Fields, &g) == save::kFailed && id[0] == 0);
    EXPECT(WriteAuto(g, "a") == save::kFailed);
    EXPECT(save::Delete("autosave") == save::kFailed);
    save::CampaignChanged();
    EXPECT(WriteAuto(g, "a") == save::kFailed);
    chmod(g_folder.c_str(), 0755);
    EXPECT(save::Read("autosave", Fields, &back) == save::kOk && back.kills == 1);
    // The failed write didn't use up the change of campaign.
    EXPECT(WriteAuto(g, "a") == save::kOk);
    EXPECT(save::Read("autosave-previous", Fields, &back) == save::kOk && back.kills == 1);

    SetSaveFolder(nullptr);
    EXPECT(!save::On());
    EXPECT(save::Write(id, About("x", 1, 1, 1), Fields, &g) == save::kOff);
    EXPECT(WriteAuto(g, "a") == save::kOff && save::List(nullptr, 0) == 0);
    EXPECT(save::WriteSettings(Fields, &g) == save::kOff && save::ReadSettings(Fields, &back) == save::kOff);
}

// The writer: saves numbered up in `kills`, forever.
int WriteForever(const char* folder) {
    SetSaveFolder(folder);
    Game g = Played();
    for (g.kills = 1;; g.kills++) {
        if (WriteAuto(g, "w") != save::kOk) {
            return 1;
        }
    }
}

void Killed(const char* self) {
    Fresh("killed while writing");
    unsigned last = 0;
    int lost = 0, back = 0;
    for (int round = 0; round < 60; round++) {
        const char* argv[] = {self, "--write", g_folder.c_str(), nullptr};
        pid_t pid;
        if (posix_spawn(&pid, self, nullptr, nullptr, (char**)argv, environ) != 0) {
            EXPECT(!"started the writer");
            return;
        }
        usleep(60000 + arc4random_uniform(40000));
        kill(pid, SIGKILL);
        int status;
        waitpid(pid, &status, 0);
        EXPECT(WIFSIGNALED(status));
        if (!Exists(Path("autosave")) && !Exists(Path("autosave") + ".bak")) {
            continue;  // killed before its first save
        }
        Game g;
        const save::Status read = save::Read("autosave", Fields, &g);
        lost += !save::Loaded(read);
        back += read == save::kRecovered;
        last = std::max(last, g.kills);
    }
    EXPECT(lost == 0);
    EXPECT(back == 0);  // the swap leaves no moment without a whole file
    EXPECT(last > 1);
    std::printf("  60 kills, up to %u saves each: %d lost, %d read from the copy before\n", last, lost, back);
}

}  // namespace

int main(int argc, char** argv) {
    unsetenv("FRONTLINE_SAVES");
    if (argc == 3 && std::strcmp(argv[1], "--write") == 0) {
        return WriteForever(argv[2]);
    }
    const char* temp = std::getenv("TMPDIR");
    std::string root = std::string(temp != nullptr ? temp : "/tmp") + "/frontline_savetest.XXXXXX";
    if (mkdtemp(root.data()) == nullptr) {
        std::perror("mkdtemp");
        return 1;
    }
    g_root = root;
    RoundTrip();
    BadValues();
    Damage();
    NewerVersion();
    Rotation();
    Settings();
    Refused();
    Killed(argv[0]);
    // The folder this run made.
    const std::string clean = "rm -rf '" + g_root + "'";
    if (g_root.find("/frontline_savetest.") != std::string::npos) {
        std::system(clean.c_str());
    }
    std::printf("%d checks, %d failed\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
