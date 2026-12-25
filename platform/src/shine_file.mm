// The shine file: see shine_file.h.

#include "shine_file.h"

#import <Foundation/Foundation.h>
#include <os/lock.h>

#include <cstdio>
#include <optional>

#include "overlay.h"

namespace frontline::shine {
namespace {

constexpr const char* kFileName = "shine.json";

os_unfair_lock g_lock = OS_UNFAIR_LOCK_INIT;
std::optional<File> g_preview;  // under it: what the editor wants

File& Drawn() {
    static File file = [] {
        File read;
        std::string error;
        if (!Read(read, error)) {
            std::fprintf(stderr, "frontline: %s\n", error.c_str());
            return File();
        }
        std::fprintf(stderr, "frontline: shine: %zu textures\n", read.textures.size());
        return read;
    }();
    return file;
}

}  // namespace

bool Read(File& file, std::string& error) {
    file = File();
    const std::string path = overlay::ContentReadPath(kFileName);
    if (path.empty()) {
        return true;
    }
    std::string text;
    @autoreleasepool {
        NSData* data = [NSData dataWithContentsOfFile:@(path.c_str())];
        if (data != nil) {
            text.assign(static_cast<const char*>(data.bytes), data.length);
        }
    }
    const bool good = Parse(text, file, error);
    error = good ? "" : path + ": " + error;
    return good;
}

bool Write(const File& file, std::string& error) {
    const std::string path = overlay::ContentWritePath(kFileName);
    if (path.empty()) {
        error = "this build can't save content";
        return false;
    }
    const std::string text = Format(file);
    @autoreleasepool {
        NSError* failure = nil;
        NSData* data = [NSData dataWithBytes:text.data() length:text.size()];
        if (![data writeToFile:@(path.c_str()) options:NSDataWritingAtomic error:&failure]) {
            error = failure != nil ? failure.localizedDescription.UTF8String : "can't write " + path;
            return false;
        }
    }
    return true;
}

const File& Current() { return Drawn(); }

void Preview(const File& file) {
    os_unfair_lock_lock(&g_lock);
    g_preview = file;
    os_unfair_lock_unlock(&g_lock);
}

bool TakePreview(File* before) {
    std::optional<File> now;
    os_unfair_lock_lock(&g_lock);
    now.swap(g_preview);
    os_unfair_lock_unlock(&g_lock);
    if (!now) {
        return false;
    }
    *before = std::move(Drawn());
    Drawn() = std::move(*now);
    return true;
}

}  // namespace frontline::shine
