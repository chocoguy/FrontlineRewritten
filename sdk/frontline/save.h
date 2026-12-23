// Saves (ROADMAP E3, docs/port/save-plan.md): the files, kept by the platform
// (platform/src/save.mm), and how the game describes what goes in them.
//
// A save is one JSON file: a summary for the save list, then the sections the
// game writes. The game describes a section once, in a function that takes an
// Archive; the same function writes it and reads it back, so the two can't
// drift apart:
//
//   static void Fields(Archive& ar, void* context) {
//       Progress& p = *(Progress*)context;
//       ar.Begin("campaign");
//       ar.Int("mission", p.mission, 6, 1, 6);
//       ar.End();
//   }
//
// Reading, a value that's missing, of another type or out of range becomes its
// fallback: many of them index arrays, and anyone can edit the file. So a new
// value only needs a fallback that suits older saves. A change fallbacks can't
// cover raises kVersion and asks Version().
//
// Nothing here is kept in the game's memory: GP1's quick load rewinds that,
// and the in-place reboot between levels clears it.
#ifndef _FRONTLINE_SAVE_H_
#define _FRONTLINE_SAVE_H_

#include <stddef.h>

namespace frontline::save {

constexpr int kVersion = 1;
constexpr int kIdSize = 24;    // with the terminator
constexpr int kNameSize = 33;  // a save's name, with the terminator (the game's Latin-1)

// The saves the game keeps by itself; every other id is a manual save's.
constexpr const char* kAutosave = "autosave";
constexpr const char* kPreviousAutosave = "autosave-previous";

class Archive {
public:
    virtual bool Reading() const = 0;
    // The file's version while reading, else kVersion.
    virtual int Version() const = 0;

    // One value of the section the archive is in.
    virtual void Number(const char* key, long long& value, long long fallback, long long min, long long max) = 0;
    virtual void Real(const char* key, float& value, float fallback, float min, float max) = 0;
    virtual void Bool(const char* key, bool& value, bool fallback) = 0;
    // `size` counts the terminator; longer text is cut.
    virtual void Text(const char* key, char* value, size_t size, const char* fallback) = 0;

    // A section inside this one, until End. Reading: whether the file has it;
    // when it doesn't, everything read inside is its fallback.
    virtual bool Begin(const char* key) = 0;
    virtual void End() = 0;

    // A list of sections: List, then Item(i) ... End for each, then End.
    // Writing, `count` is how many there will be; reading, it returns how many
    // the file has, at most `max`.
    virtual int List(const char* key, int count, int max) = 0;
    virtual void Item(int index) = 0;

    // Any integer or enum field, whatever its size.
    template <typename T>
    void Int(const char* key, T& value, long long fallback, long long min, long long max) {
        long long v = (long long)value;
        Number(key, v, fallback, min, max);
        if (Reading()) {
            value = (T)v;
        }
    }
    // A flag kept in a byte or a word.
    template <typename T>
    void Flag(const char* key, T& value, bool fallback) {
        bool v = value != 0;
        Bool(key, v, fallback);
        if (Reading()) {
            value = (T)(v ? 1 : 0);
        }
    }

protected:
    ~Archive() = default;
};

using Fields = void (*)(Archive& ar, void* context);

enum Status {
    kOk,
    kRecovered,  // read from the copy before, the file itself being damaged
    kMissing,
    kDamaged,  // and so is the copy before, or there's none
    kNewer,    // made by a newer version of the game: left alone
    kFailed,   // the file couldn't be written, read or deleted (the reason is logged)
    kOff,      // the app gave no folder for saves
};
// Whether a read filled the fields in.
inline bool Loaded(Status s) { return s == kOk || s == kRecovered; }

// What the save list shows, without reading the sections.
struct Summary {
    char name[kNameSize];
    int mission, stage;  // the next to play
    int difficulty;      // 1 easy, 2 medium, 3 hard
};

struct Info {
    char id[kIdSize];
    Status status;  // kOk, kRecovered, kDamaged or kNewer
    Summary summary;  // (empty for a damaged save)
    long long time;  // when it was saved: seconds since 1970, 0 unknown
    char when[40];   // that as text, in the player's own date format
    bool hasLevel;   // it has a "level" section, so it starts inside its stage
};

// Whether saves are kept at all.
bool On();

// The saves there are: the autosave, the previous one, then the manual ones,
// newest first. Fills in up to `max` and returns how many there are in all.
int List(Info* out, int max);

// Writes a manual save: a new one if `id` is empty (it gets one), else over
// that one. A save from a newer version isn't written over (kNewer).
Status Write(char (&id)[kIdSize], const Summary& summary, Fields fields, void* context);
// Reads any save. The fields run only if Loaded(status).
Status Read(const char* id, Fields fields, void* context);
Status Delete(const char* id);

// Writes the autosave. The first after CampaignChanged keeps the one it
// replaces as the previous autosave.
Status WriteAutosave(const Summary& summary, Fields fields, void* context);
// The player started a new game or loaded a save (false: the autosave itself,
// so there's nothing to keep). Lasts until the next autosave, across the
// reboots between levels, but not after quitting: the autosave is then still
// the campaign it belongs to.
void CampaignChanged(bool changed = true);

// The options, shared by every save. Written only if they changed.
Status WriteSettings(Fields fields, void* context);
Status ReadSettings(Fields fields, void* context);

}  // namespace frontline::save

#endif
