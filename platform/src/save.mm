// The save files (frontline/save.h): one JSON file per save in the folder the
// app gives (SetSaveFolder), and settings.json.
//
// - A write goes to <file>.tmp, is flushed to the disk, and takes the file's
//   place in one step; what was there becomes <file>.bak. A crash at any point
//   leaves the old save or the new one. A damaged file never replaces a good
//   .bak.
// - A file that can't be read (cut off, not ours) is read from its .bak.
// - A file from a newer version of the game is never written over: the player
//   can't, and the game moves it aside before its own saves.
//
// The fields run on the calling thread, since they touch the game; the disk
// work is done aside (os::RunAside), so the game's other threads (sound) go on.

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

#import <Foundation/Foundation.h>

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "frontline/platform.h"
#include "frontline/save.h"
#include "os/os_internal.h"
#undef BOOL

namespace frontline::save {
namespace {

constexpr const char* kSaveFormat = "frontline-save";
constexpr const char* kSettingsFormat = "frontline-settings";
constexpr const char* kSettingsFile = "settings";
constexpr const char* kManualPrefix = "save-";
constexpr const char* kExtension = ".json";
constexpr off_t kMaxFileSize = 8 << 20;  // a save is some 20 KB

// Platform state: it outlives the game's reboots.
std::string g_folder;
SaveChangeCallback g_changed;
std::atomic<bool> g_campaignChanged;

void Log(const std::string& text) { std::fprintf(stderr, "frontline: saves: %s\n", text.c_str()); }

void UseFolder(const char* folder) {
    g_folder = folder;
    if (g_folder.empty()) {
        return;
    }
    @autoreleasepool {
        NSError* error = nil;
        if (![NSFileManager.defaultManager createDirectoryAtPath:@(folder)
                                     withIntermediateDirectories:YES
                                                      attributes:nil
                                                           error:&error]) {
            Log("can't make " + g_folder + ": " + error.localizedDescription.UTF8String);
        }
    }
}

// FRONTLINE_SAVES=<folder> stands in for the app's.
const std::string& Folder() {
    static bool checked;
    if (!checked) {
        checked = true;
        if (const char* env = std::getenv("FRONTLINE_SAVES")) {
            UseFolder(env);
        }
    }
    return g_folder;
}

std::string PathOf(const std::string& id) { return Folder() + "/" + id + kExtension; }

// An id is part of a file name, so only what ours are made of.
bool ValidId(const char* id) {
    const size_t length = std::strlen(id);
    if (length == 0 || length >= (size_t)kIdSize) {
        return false;
    }
    for (const char* p = id; *p != 0; p++) {
        if (!(*p >= 'a' && *p <= 'z') && !(*p >= '0' && *p <= '9') && *p != '-') {
            return false;
        }
    }
    return true;
}

bool IsManual(const std::string& id) { return id.rfind(kManualPrefix, 0) == 0; }

bool Exists(const std::string& path) {
    struct stat st;
    return lstat(path.c_str(), &st) == 0;
}

std::string NewManualId() {
    std::string id;
    do {
        char text[kIdSize];
        std::snprintf(text, sizeof(text), "%s%08x", kManualPrefix, arc4random());
        id = text;
    } while (Exists(PathOf(id)) || Exists(PathOf(id) + ".bak"));
    return id;
}

// ---- Archives

// The game's text is Latin-1; JSON is UTF-8.
NSString* FromGame(const char* text) {
    return [[NSString alloc] initWithBytes:text length:std::strlen(text) encoding:NSISOLatin1StringEncoding] ?: @"";
}

void ToGame(NSString* text, char* out, size_t size) {
    if (size == 0) {
        return;
    }
    // Plain ones for the typographic characters Latin-1 lacks (dates have a
    // narrow no-break space before AM and PM).
    static NSDictionary<NSString*, NSString*>* const plain = @{
        @"\u202F" : @" ", @"\u2018" : @"'", @"\u2019" : @"'", @"\u201C" : @"\"", @"\u201D" : @"\"",
        @"\u2013" : @"-", @"\u2014" : @"-", @"\u2026" : @"...",
    };
    for (NSString* fancy in plain) {
        text = [text stringByReplacingOccurrencesOfString:fancy withString:plain[fancy]];
    }
    NSData* data = [text dataUsingEncoding:NSISOLatin1StringEncoding allowLossyConversion:YES];
    size_t length = 0;
    const char* bytes = (const char*)data.bytes;
    for (NSUInteger i = 0; i < data.length && length + 1 < size; i++) {
        // No control characters: names are drawn, and a NUL would end one early.
        const unsigned char c = (unsigned char)bytes[i];
        out[length++] = c < 0x20 || (c >= 0x7F && c < 0xA0) ? ' ' : (char)c;
    }
    out[length] = 0;
}

NSNumber* AsNumber(id value) {
    if (![value isKindOfClass:NSNumber.class] || CFGetTypeID((__bridge CFTypeRef)value) == CFBooleanGetTypeID()) {
        return nil;
    }
    return value;
}

bool AsInteger(id value, long long min, long long max, long long* out) {
    NSNumber* number = AsNumber(value);
    if (number == nil) {
        return false;
    }
    if (CFNumberIsFloatType((__bridge CFNumberRef)number)) {
        const double v = number.doubleValue;
        // (Past 2^53 a double isn't exact, nor surely in a long long's range.)
        if (!std::isfinite(v) || v != std::floor(v) || std::fabs(v) > 9007199254740992.0) {
            return false;
        }
        *out = (long long)v;
    } else {
        *out = number.longLongValue;
        if ([number compare:@(*out)] != NSOrderedSame) {
            return false;  // more than a long long holds
        }
    }
    return *out >= min && *out <= max;
}

class Writer final : public Archive {
public:
    explicit Writer(NSMutableDictionary* root) { m_at.push_back(root); }

    bool Reading() const override { return false; }
    int Version() const override { return kVersion; }
    void Number(const char* key, long long& value, long long fallback, long long min, long long max) override {
        Put(key, @(value));
    }
    void Real(const char* key, float& value, float fallback, float min, float max) override {
        Put(key, @(std::isfinite(value) ? value : fallback));  // JSON has no NaN
    }
    void Bool(const char* key, bool& value, bool fallback) override { Put(key, value ? @YES : @NO); }
    void Text(const char* key, char* value, size_t size, const char* fallback) override {
        Put(key, FromGame(std::string(value, strnlen(value, size)).c_str()));
    }
    bool Begin(const char* key) override {
        NSMutableDictionary* section = [NSMutableDictionary dictionary];
        Put(key, section);
        m_at.push_back(section);
        return true;
    }
    void End() override {
        if (m_at.size() > 1) {
            m_at.pop_back();
        }
    }
    int List(const char* key, int count, int max) override {
        count = std::clamp(count, 0, max);
        NSMutableArray* list = [NSMutableArray array];
        for (int i = 0; i < count; i++) {
            [list addObject:[NSMutableDictionary dictionary]];
        }
        Put(key, list);
        m_at.push_back(list);
        return count;
    }
    void Item(int index) override {
        NSArray* list = [m_at.back() isKindOfClass:NSArray.class] ? m_at.back() : nil;
        m_at.push_back(index >= 0 && index < (int)list.count ? list[index] : [NSMutableDictionary dictionary]);
    }

private:
    void Put(const char* key, id value) {
        if ([m_at.back() isKindOfClass:NSMutableDictionary.class]) {
            ((NSMutableDictionary*)m_at.back())[@(key)] = value;
        }
    }
    std::vector<id> m_at;  // the sections the archive is in, the root first
};

class Reader final : public Archive {
public:
    Reader(NSDictionary* root, int version) : m_version(version) { m_at.push_back(root); }

    // Values the file had, but not as they should be.
    int Repairs() const { return m_repairs; }
    const std::string& FirstRepair() const { return m_firstRepair; }

    bool Reading() const override { return true; }
    int Version() const override { return m_version; }
    void Number(const char* key, long long& value, long long fallback, long long min, long long max) override {
        id found = Get(key);
        long long v;
        if (AsInteger(found, min, max, &v)) {
            value = v;
        } else {
            value = fallback;
            Repaired(key, found);
        }
    }
    void Real(const char* key, float& value, float fallback, float min, float max) override {
        id found = Get(key);
        NSNumber* number = AsNumber(found);
        const double v = number.doubleValue;
        if (number != nil && std::isfinite(v) && v >= min && v <= max) {
            value = (float)v;
        } else {
            value = fallback;
            Repaired(key, found);
        }
    }
    void Bool(const char* key, bool& value, bool fallback) override {
        id found = Get(key);
        if ([found isKindOfClass:NSNumber.class] && AsNumber(found) == nil) {
            value = [found boolValue];
        } else {
            value = fallback;
            Repaired(key, found);
        }
    }
    void Text(const char* key, char* value, size_t size, const char* fallback) override {
        id found = Get(key);
        if ([found isKindOfClass:NSString.class]) {
            ToGame(found, value, size);
        } else {
            std::snprintf(value, size, "%s", fallback);
            Repaired(key, found);
        }
    }
    bool Begin(const char* key) override {
        id found = Get(key);
        const bool has = [found isKindOfClass:NSDictionary.class];
        if (!has) {
            Repaired(key, found);
        }
        m_at.push_back(has ? found : @{});
        return has;
    }
    void End() override {
        if (m_at.size() > 1) {
            m_at.pop_back();
        }
    }
    int List(const char* key, int count, int max) override {
        id found = Get(key);
        const bool has = [found isKindOfClass:NSArray.class];
        if (!has) {
            Repaired(key, found);
        }
        NSArray* list = has ? found : @[];
        m_at.push_back(list);
        return (int)std::min<NSUInteger>(list.count, (NSUInteger)std::max(max, 0));
    }
    void Item(int index) override {
        NSArray* list = [m_at.back() isKindOfClass:NSArray.class] ? m_at.back() : nil;
        id item = index >= 0 && index < (int)list.count ? list[index] : nil;
        m_at.push_back([item isKindOfClass:NSDictionary.class] ? item : @{});
    }

private:
    id Get(const char* key) {
        return [m_at.back() isKindOfClass:NSDictionary.class] ? ((NSDictionary*)m_at.back())[@(key)] : nil;
    }
    // A missing value is only an older save.
    void Repaired(const char* key, id found) {
        if (found != nil && m_repairs++ == 0) {
            m_firstRepair = key;
        }
    }
    std::vector<id> m_at;
    int m_version;
    int m_repairs = 0;
    std::string m_firstRepair;
};

// ---- Files

// The file's bytes, or nil: `status` says whether it's missing or unreadable.
NSData* ReadBytes(const std::string& path, Status* status) {
    __block NSData* data = nil;
    __block int error = 0;
    os::RunAside(^{
        const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
        struct stat st;
        if (fd < 0) {
            error = errno;
            return;
        }
        if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size > kMaxFileSize) {
            error = EFBIG;
        } else {
            NSMutableData* bytes = [NSMutableData dataWithLength:(NSUInteger)st.st_size];
            size_t at = 0;
            while (at < bytes.length) {
                const ssize_t n = read(fd, (char*)bytes.mutableBytes + at, bytes.length - at);
                if (n < 0 && errno == EINTR) {
                    continue;
                }
                if (n <= 0) {
                    error = n < 0 ? errno : EIO;
                    break;
                }
                at += (size_t)n;
            }
            data = error == 0 ? bytes : nil;
        }
        close(fd);
    });
    if (data == nil) {
        *status = error == ENOENT ? kMissing : error == EFBIG ? kDamaged : kFailed;
        if (*status == kFailed) {
            Log("can't read " + path + ": " + std::strerror(error));
        }
    }
    return data;
}

// One file as a JSON object of ours, or nil with why not.
NSDictionary* Parse(const std::string& path, const char* format, Status* status) {
    NSData* data = ReadBytes(path, status);
    if (data == nil) {
        return nil;
    }
    id root = data.length > 0 ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil;
    long long version = 0;
    if (![root isKindOfClass:NSDictionary.class] || ![@(format) isEqual:root[@"format"]] ||
        !AsInteger(root[@"version"], 1, INT_MAX, &version)) {
        *status = kDamaged;
        return nil;
    }
    if (version > kVersion) {
        *status = kNewer;
        return nil;
    }
    *status = kOk;
    return root;
}

// A save, from its .bak if the file itself is gone or damaged.
NSDictionary* ParseSave(const std::string& path, const char* format, Status* status) {
    NSDictionary* root = Parse(path, format, status);
    if (root != nil || *status == kNewer) {
        return root;
    }
    Status copy;
    root = Parse(path + ".bak", format, &copy);
    if (root != nil) {
        Log(path + (*status == kMissing ? " is gone" : " is damaged") + ": using the copy before it");
        *status = kRecovered;
    } else if (*status == kMissing && copy != kMissing) {
        *status = copy;
    }
    return root;
}

// Flushes `path` (a file or a folder) to the disk.
bool Flush(int fd) { return fcntl(fd, F_FULLFSYNC) == 0 || fsync(fd) == 0; }

void FlushFolder() {
    const int fd = open(Folder().c_str(), O_RDONLY | O_CLOEXEC);
    if (fd >= 0) {
        Flush(fd);
        close(fd);
    }
}

// Puts `data` at `path`; with `keepOld`, what was there becomes the .bak.
bool Replace(const std::string& path, NSData* data, bool keepOld) {
    __block int error = 0;
    os::RunAside(^{
        const std::string temp = path + ".tmp";
        const std::string backup = path + ".bak";
        const int fd = open(temp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
        if (fd < 0) {
            error = errno;
            return;
        }
        size_t at = 0;
        while (at < data.length && error == 0) {
            const ssize_t n = write(fd, (const char*)data.bytes + at, data.length - at);
            if (n < 0 && errno != EINTR) {
                error = errno;
            } else if (n > 0) {
                at += (size_t)n;
            }
        }
        if (error == 0 && !Flush(fd)) {
            error = errno;
        }
        if (close(fd) != 0 && error == 0) {
            error = errno;
        }
        if (error == 0) {
            if (keepOld && renamex_np(temp.c_str(), path.c_str(), RENAME_SWAP) == 0) {
                // The old file is now the temporary one.
                if (rename(temp.c_str(), backup.c_str()) != 0) {
                    unlink(temp.c_str());
                }
            } else {
                // Nothing to keep, or a disk that can't swap: the old file is
                // the .bak for a moment before the new one is in place, which
                // reading falls back to.
                if (keepOld) {
                    rename(path.c_str(), backup.c_str());
                }
                if (rename(temp.c_str(), path.c_str()) != 0) {
                    error = errno;
                }
            }
        }
        if (error != 0) {
            unlink(temp.c_str());
        } else {
            FlushFolder();
        }
    });
    if (error != 0) {
        Log("can't write " + path + ": " + std::strerror(error));
        return false;
    }
    return true;
}

void Changed(const std::string& path, bool removed) {
    if (g_changed != nullptr) {
        g_changed(path.c_str(), removed);
    }
}

// Moves a newer version's file (and its .bak) out of the way of a save the
// game makes itself, to where the player still finds it.
bool MoveAside(const std::string& path, const std::string& aside) {
    __block bool moved = false;
    os::RunAside(^{
        moved = rename(path.c_str(), aside.c_str()) == 0;
        if (moved) {
            rename((path + ".bak").c_str(), (aside + ".bak").c_str());
        }
    });
    if (!moved) {
        Log("can't move " + path + " to " + aside);
        return false;
    }
    Log(path + " is from a newer version of the game: kept as " + aside);
    Changed(aside, false);
    return true;
}

Status Store(const std::string& path, NSDictionary* root, const char* format) {
    // (dataWithJSONObject throws on what isn't JSON.)
    NSData* data = [NSJSONSerialization isValidJSONObject:root]
                       ? [NSJSONSerialization dataWithJSONObject:root
                                                         options:NSJSONWritingPrettyPrinted | NSJSONWritingSortedKeys
                                                           error:nil]
                       : nil;
    if (data == nil) {
        Log("can't write " + path + ": not JSON");
        return kFailed;
    }
    Status old;
    Parse(path, format, &old);
    if (old == kNewer || old == kFailed) {
        return old;  // (not over a file that's there but couldn't be read just now)
    }
    if (!Replace(path, data, old == kOk)) {
        return kFailed;
    }
    Changed(path, false);
    return kOk;
}

NSMutableDictionary* NewRoot(const char* format, Fields fields, void* context) {
    NSMutableDictionary* root = [NSMutableDictionary dictionary];
    Writer writer(root);
    fields(writer, context);
    root[@"format"] = @(format);
    root[@"version"] = @(kVersion);
    return root;
}

NSISO8601DateFormatter* Dates() {
    static NSISO8601DateFormatter* formatter = [NSISO8601DateFormatter new];
    return formatter;
}

Status StoreSave(const std::string& path, const Summary& summary, Fields fields, void* context) {
    NSMutableDictionary* root = NewRoot(kSaveFormat, fields, context);
    root[@"name"] = FromGame(std::string(summary.name, strnlen(summary.name, sizeof(summary.name))).c_str());
    root[@"stage"] = [NSString stringWithFormat:@"%d_%d", summary.mission, summary.stage];
    root[@"difficulty"] = @(summary.difficulty);
    root[@"saved"] = [Dates() stringFromDate:[NSDate date]];
    return Store(path, root, kSaveFormat);
}

Status Load(const std::string& path, const char* format, Fields fields, void* context) {
    Status status;
    NSDictionary* root = ParseSave(path, format, &status);
    if (root == nil) {
        return status;
    }
    long long version = 1;
    AsInteger(root[@"version"], 1, kVersion, &version);
    Reader reader(root, (int)version);
    fields(reader, context);
    if (reader.Repairs() > 0) {
        Log(path + ": " + std::to_string(reader.Repairs()) + " value(s) weren't usable (\"" + reader.FirstRepair() +
            "\" first)");
    }
    return status;
}

Info Describe(const std::string& id) {
    Info info = {};
    std::snprintf(info.id, sizeof(info.id), "%s", id.c_str());
    // The summary of a newer version's save is shown if it's still readable.
    NSDictionary* root = ParseSave(PathOf(id), kSaveFormat, &info.status);
    if (info.status == kNewer) {
        Status status;
        NSData* data = ReadBytes(PathOf(id), &status);
        root = data != nil ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil;
    }
    if (root == nil) {
        return info;
    }
    if ([root[@"name"] isKindOfClass:NSString.class]) {
        ToGame(root[@"name"], info.summary.name, sizeof(info.summary.name));
    }
    if ([root[@"stage"] isKindOfClass:NSString.class]) {
        int mission, stage;
        if (std::sscanf([root[@"stage"] UTF8String], "%d_%d", &mission, &stage) == 2) {
            info.summary.mission = mission;
            info.summary.stage = stage;
        }
    }
    long long difficulty;
    if (AsInteger(root[@"difficulty"], 1, 3, &difficulty)) {
        info.summary.difficulty = (int)difficulty;
    }
    if ([root[@"saved"] isKindOfClass:NSString.class]) {
        if (NSDate* date = [Dates() dateFromString:root[@"saved"]]) {
            info.time = (long long)date.timeIntervalSince1970;
            ToGame([NSDateFormatter localizedStringFromDate:date
                                                  dateStyle:NSDateFormatterMediumStyle
                                                  timeStyle:NSDateFormatterShortStyle],
                   info.when, sizeof(info.when));
        }
    }
    info.hasLevel = [root[@"level"] isKindOfClass:NSDictionary.class];
    return info;
}

// The ids in the folder, a save with only its .bak left among them.
std::vector<std::string> Ids() {
    __block std::vector<std::string> ids;
    os::RunAside(^{
        DIR* dir = opendir(Folder().c_str());
        if (dir == nullptr) {
            return;
        }
        while (const dirent* entry = readdir(dir)) {
            std::string name = entry->d_name;
            for (const char* ending : {".bak", kExtension}) {
                const size_t n = std::strlen(ending);
                if (name.size() > n && name.compare(name.size() - n, n, ending) == 0) {
                    name.resize(name.size() - n);
                    if (ending == kExtension && ValidId(name.c_str())) {
                        ids.push_back(name);
                    }
                }
            }
        }
        closedir(dir);
    });
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    return ids;
}

}  // namespace

bool On() { return !Folder().empty(); }

int List(Info* out, int max) {
    if (!On()) {
        return 0;
    }
    @autoreleasepool {
        std::vector<Info> saves;
        for (const std::string& id : Ids()) {
            if (id == kAutosave || id == kPreviousAutosave || IsManual(id)) {
                saves.push_back(Describe(id));
            }
        }
        auto rank = [](const Info& i) {
            return std::strcmp(i.id, kAutosave) == 0 ? 0 : std::strcmp(i.id, kPreviousAutosave) == 0 ? 1 : 2;
        };
        std::stable_sort(saves.begin(), saves.end(), [&](const Info& a, const Info& b) {
            return rank(a) != rank(b) ? rank(a) < rank(b) : a.time > b.time;
        });
        for (int i = 0; i < max && i < (int)saves.size(); i++) {
            out[i] = saves[i];
        }
        return (int)saves.size();
    }
}

Status Write(char (&id)[kIdSize], const Summary& summary, Fields fields, void* context) {
    if (!On()) {
        return kOff;
    }
    @autoreleasepool {
        const std::string to = id[0] != 0 ? id : NewManualId();
        if (!ValidId(to.c_str()) || !IsManual(to)) {
            Log("\"" + to + "\" isn't a manual save");
            return kFailed;
        }
        const Status status = StoreSave(PathOf(to), summary, fields, context);
        if (status == kOk) {
            std::snprintf(id, sizeof(id), "%s", to.c_str());
        }
        return status;
    }
}

Status Read(const char* id, Fields fields, void* context) {
    if (!On()) {
        return kOff;
    }
    if (!ValidId(id)) {
        return kMissing;
    }
    @autoreleasepool {
        return Load(PathOf(id), kSaveFormat, fields, context);
    }
}

Status Delete(const char* id) {
    if (!On()) {
        return kOff;
    }
    const std::string name = id;
    if (!ValidId(id) || !(name == kAutosave || name == kPreviousAutosave || IsManual(name))) {
        return kMissing;
    }
    const std::string path = PathOf(name);
    __block int error = 0;
    __block bool found = false;
    os::RunAside(^{
        // The .bak first: left alone, it would bring the save back.
        for (const char* ending : {".bak", ".tmp", ""}) {
            if (unlink((path + ending).c_str()) == 0) {
                found = true;
            } else if (errno != ENOENT) {
                error = errno;
                return;
            }
        }
        FlushFolder();
    });
    if (error != 0) {
        Log("can't delete " + path + ": " + std::strerror(error));
        return kFailed;
    }
    if (!found) {
        return kMissing;
    }
    Changed(path, true);
    return kOk;
}

Status WriteAutosave(const Summary& summary, Fields fields, void* context) {
    if (!On()) {
        return kOff;
    }
    @autoreleasepool {
        const std::string path = PathOf(kAutosave);
        const std::string previous = PathOf(kPreviousAutosave);
        Status status;
        NSDictionary* old = ParseSave(path, kSaveFormat, &status);
        if (status == kNewer && !MoveAside(path, PathOf(NewManualId()))) {
            return kFailed;
        }
        if (g_campaignChanged && old != nil) {
            Status there;
            Parse(previous, kSaveFormat, &there);
            if (there == kNewer && !MoveAside(previous, PathOf(NewManualId()))) {
                return kFailed;
            }
            if (Store(previous, old, kSaveFormat) != kOk) {
                return kFailed;  // rather that than lose the old campaign
            }
        }
        status = StoreSave(path, summary, fields, context);
        if (status == kOk) {
            g_campaignChanged = false;
        }
        return status;
    }
}

void CampaignChanged(bool changed) { g_campaignChanged = changed; }

Status WriteSettings(Fields fields, void* context) {
    if (!On()) {
        return kOff;
    }
    @autoreleasepool {
        const std::string path = PathOf(kSettingsFile);
        Status status;
        NSDictionary* old = Parse(path, kSettingsFormat, &status);
        if (status == kNewer && !MoveAside(path, PathOf("settings-newer"))) {
            return kFailed;
        }
        NSDictionary* root = NewRoot(kSettingsFormat, fields, context);
        if ([root isEqual:old]) {
            return kOk;  // the game asks often; nothing changed
        }
        return Store(path, root, kSettingsFormat);
    }
}

Status ReadSettings(Fields fields, void* context) {
    if (!On()) {
        return kOff;
    }
    @autoreleasepool {
        return Load(PathOf(kSettingsFile), kSettingsFormat, fields, context);
    }
}

}  // namespace frontline::save

void frontline::SetSaveFolder(const char* folder) {
    save::Folder();
    if (std::getenv("FRONTLINE_SAVES") == nullptr) {
        save::UseFolder(folder != nullptr ? folder : "");
    }
}

void frontline::SetSaveChangeCallback(SaveChangeCallback callback) { save::g_changed = callback; }
