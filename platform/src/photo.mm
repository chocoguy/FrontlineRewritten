// Photo mode's pictures (frontline/photo.h): <title> <date> at <time>.png in the
// folder the app gives (SetPhotoFolder), made if it's missing.
//
// - The picture is the game's frame at the resolution it renders at, without the
//   window's black bars. With HDR on it's as a screen without shows it
//   (ReadDisplayedFrame). Its colors are tagged as the window's are, sRGB.
// - 1999 mode's is 320 x 224, so each of its pixels is four by four of the file's.
// - Nothing is ever written over: a second one in the same second gets a number.
//
// FRONTLINE_PHOTOS=<folder> stands in for the app's. Without either there's none, so a
// headless run saves nothing unless asked.

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#import <CoreGraphics/CoreGraphics.h>
#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "frontline/photo.h"
#include "frontline/platform.h"
#undef BOOL

namespace {

std::string g_folder;  // the app's

std::mutex g_lock;
int g_result;  // NativePhotoResult's
std::string g_reason;

void Tell(int result, const char* reason) {
    if (result < 0) {
        std::fprintf(stderr, "frontline: photo: %s\n", reason);
    }
    std::lock_guard<std::mutex> hold(g_lock);
    g_result = result;
    g_reason = reason;
}

NSString* Folder() {
    const char* env = std::getenv("FRONTLINE_PHOTOS");
    const char* folder = env != nullptr ? env : g_folder.c_str();
    return *folder != 0 ? [NSString stringWithUTF8String:folder] : nil;
}

NSData* PngOf(const std::vector<uint8_t>& rgba, uint32_t width, uint32_t height) {
    CGColorSpaceRef colors = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGDataProviderRef bytes = CGDataProviderCreateWithData(nullptr, rgba.data(), rgba.size(), nullptr);
    // (Nothing shows through a picture: its alpha is left out.)
    CGImageRef image = CGImageCreate(width, height, 8, 32, (size_t)width * 4, colors,
                                     (CGBitmapInfo)kCGImageAlphaNoneSkipLast, bytes, nullptr, false,
                                     kCGRenderingIntentDefault);
    NSMutableData* png = [NSMutableData data];
    CGImageDestinationRef to =
        CGImageDestinationCreateWithData((__bridge CFMutableDataRef)png, CFSTR("public.png"), 1, nullptr);
    bool made = image != nullptr && to != nullptr;
    if (made) {
        CGImageDestinationAddImage(to, image, nullptr);
        made = CGImageDestinationFinalize(to);
    }
    if (to != nullptr) {
        CFRelease(to);
    }
    CGImageRelease(image);
    CGDataProviderRelease(bytes);
    CGColorSpaceRelease(colors);
    return made ? png : nil;
}

const char* Why(NSError* error) {
    switch (error.code) {
    case NSFileWriteOutOfSpaceError: return "the disk is full";
    case NSFileWriteNoPermissionError: return "no permission to write there";
    case NSFileWriteVolumeReadOnlyError: return "the disk can't be written to";
    default: return "the file couldn't be written";
    }
}

// Each pixel as `times` x `times` of them.
std::vector<uint8_t> Enlarged(const std::vector<uint8_t>& rgba, uint32_t width, uint32_t height, uint32_t times) {
    std::vector<uint8_t> out(rgba.size() * times * times);
    for (uint32_t y = 0; y < height * times; y++) {
        for (uint32_t x = 0; x < width * times; x++) {
            std::memcpy(&out[((size_t)y * width * times + x) * 4], &rgba[((size_t)(y / times) * width + x / times) * 4], 4);
        }
    }
    return out;
}

void Save(const std::vector<uint8_t>& rgba, uint32_t width, uint32_t height, NSString* folder, NSString* name) {
    NSData* png = PngOf(rgba, width, height);
    if (png == nil) {
        Tell(-1, "the picture couldn't be made");
        return;
    }
    NSError* error = nil;
    if (![NSFileManager.defaultManager createDirectoryAtPath:folder
                                 withIntermediateDirectories:YES
                                                  attributes:nil
                                                       error:&error]) {
        Tell(-1, Why(error));
        return;
    }
    for (int n = 1; n < 100; n++) {
        NSString* file = n == 1 ? name : [NSString stringWithFormat:@"%@ (%d)", name, n];
        NSString* path = [[folder stringByAppendingPathComponent:file] stringByAppendingPathExtension:@"png"];
        if ([png writeToFile:path options:NSDataWritingWithoutOverwriting error:&error]) {
            std::fprintf(stderr, "frontline: photo: %u x %u, %s\n", width, height, path.UTF8String);
            Tell(1, "");
            return;
        }
        if (error.code != NSFileWriteFileExistsError) {
            break;
        }
    }
    Tell(-1, Why(error));
}

}  // namespace

void frontline::SetPhotoFolder(const char* folder) { g_folder = folder != nullptr ? folder : ""; }

extern "C" void NativePhotoTake(const char* title) {
    @autoreleasepool {
        NSString* folder = Folder();
        if (folder == nil) {
            Tell(-1, "there's no folder for them");
            return;
        }
        uint32_t width = 0, height = 0;
        std::vector<uint8_t> rgba;
        bool read = frontline::ReadDisplayedFrame(nullptr, &width, &height);
        if (read) {
            rgba.resize((size_t)width * height * 4);
            read = frontline::ReadDisplayedFrame(rgba.data(), &width, &height);
        }
        if (!read) {
            Tell(-1, "there's nothing on the screen");
            return;
        }
        if (frontline::Mode1999()) {
            constexpr uint32_t kTimes = 4;
            rgba = Enlarged(rgba, width, height, kTimes);
            width *= kTimes;
            height *= kTimes;
        }
        NSDateFormatter* format = [[NSDateFormatter alloc] init];
        format.locale = [NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
        format.dateFormat = @"yyyy-MM-dd 'at' HH.mm.ss";
        NSString* stage = [NSString stringWithCString:title encoding:NSISOLatin1StringEncoding];
        stage = [[stage componentsSeparatedByCharactersInSet:[NSCharacterSet characterSetWithCharactersInString:@"/:"]]
            componentsJoinedByString:@"-"];
        NSString* name = [NSString stringWithFormat:@"%@ %@", stage, [format stringFromDate:[NSDate date]]];
        static dispatch_queue_t queue = dispatch_queue_create("frontline.photo", DISPATCH_QUEUE_SERIAL);
        dispatch_async(queue, [rgba = std::move(rgba), width, height, folder, name] {
            @autoreleasepool {
                Save(rgba, width, height, folder, name);
            }
        });
    }
}

extern "C" int NativePhotoResult(char* reason, int size) {
    std::lock_guard<std::mutex> hold(g_lock);
    const int result = g_result;
    g_result = 0;
    std::snprintf(reason, (size_t)size, "%s", g_reason.c_str());
    return result;
}
