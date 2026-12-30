// The game's text (frontline/letters.h): laid out by Core Text, with its
// kerning and ligatures, and drawn as quads of letters kept in a texture.
//
// - A line's layout is kept by its text and weight, for a size of 1.
// - A letter's picture is kept by its size in the render's pixels, how narrow it
//   is and where between two pixels it starts (in quarters). So it's drawn on
//   whole pixels, as sharp as the render is. A line always stands on a whole one.
// - They're coverage only. The quads give the color, and go in the same pass as
//   the images, in the order they're drawn in (flat.mm).

#import <CoreGraphics/CoreGraphics.h>
#import <CoreText/CoreText.h>
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "frontline/letters.h"
#include "frontline/platform.h"
#include "frontline/scene.h"
#include "flat.h"
#include "frame.h"
#include "letters.h"
#include "os/os_internal.h"
#include "overlay.h"
#include "scene_gpu.h"
#include "textures.h"
#undef BOOL

namespace frontline::render {
namespace {

constexpr const char* kFile = "../fonts/EBGaramond-VariableFont_wght.ttf";
constexpr int kRegular = 400, kMedium = 500;
constexpr float kSmall = 26;  // em, in the render's pixels: smaller text is medium
constexpr float kBlurred = 1;
constexpr CGFloat kUnits = 1000;  // the size lines are laid out at
constexpr uint32_t kPage = 2048;
constexpr int kSteps = 4;  // places between two pixels

// (Kept as long as the run: Core Foundation's, so nothing of it is the game's.)
CTFontRef g_fonts[2];  // regular and medium, at kUnits
float g_capHeight, g_xHeight;

CTFontRef FontOf(int weight) { return g_fonts[weight == kMedium]; }

void LoadFonts() {
    const std::string path = overlay::ContentReadPath(kFile);
    @autoreleasepool {
        NSArray* descriptors =
            path.empty() ? nil
                         : CFBridgingRelease(CTFontManagerCreateFontDescriptorsFromURL(
                               (__bridge CFURLRef)[NSURL fileURLWithPath:@(path.c_str())]));
        if (descriptors.count == 0) {
            std::fprintf(stderr, "frontline: text: no font at %s: the disc's are used\n",
                         path.empty() ? kFile : path.c_str());
            return;
        }
        for (int i = 0; i < 2; i++) {
            // Figures as high as capitals, and the weight ('wght').
            NSDictionary* attributes = @{
                (id)kCTFontVariationAttribute : @{@(0x77676874) : @(i == 0 ? kRegular : kMedium)},
                (id)kCTFontFeatureSettingsAttribute : @[ @{
                    (id)kCTFontFeatureTypeIdentifierKey : @(kNumberCaseType),
                    (id)kCTFontFeatureSelectorIdentifierKey : @(kUpperCaseNumbersSelector),
                } ],
            };
            CTFontDescriptorRef descriptor = CTFontDescriptorCreateCopyWithAttributes(
                (__bridge CTFontDescriptorRef)descriptors[0], (__bridge CFDictionaryRef)attributes);
            g_fonts[i] = CTFontCreateWithFontDescriptor(descriptor, kUnits, nullptr);
            CFRelease(descriptor);
        }
        g_capHeight = (float)(CTFontGetCapHeight(g_fonts[0]) / kUnits);
        g_xHeight = (float)(CTFontGetXHeight(g_fonts[0]) / kUnits);
    }
}

bool Ready() {
    if (Mode1999()) {
        return false;
    }
    static bool loaded;  // (the game thread's)
    if (!loaded) {
        loaded = true;
        os::RunAside(^{
            LoadFonts();
        });
    }
    return g_fonts[0] != nullptr;
}

// A line, for a size of 1.
struct Line {
    struct Letter {
        CGGlyph glyph;
        float x;
    };
    std::vector<Letter> letters;
    float width = 0;  // without the spaces at its ends
};
std::unordered_map<std::string, Line> g_lines;  // by the weight's digit and the text
constexpr size_t kMostLines = 4096;

const Line& LineOf(const char* text, int weight) {
    std::string key(1, weight == kMedium ? 'm' : 'r');
    key += text;
    if (const auto at = g_lines.find(key); at != g_lines.end()) {
        return at->second;
    }
    if (g_lines.size() >= kMostLines) {
        g_lines.clear();
    }
    Line line;
    // Latin-1 is Unicode's first 256; what isn't a character in it is left out.
    std::vector<UniChar> characters;
    for (const unsigned char* c = reinterpret_cast<const unsigned char*>(text); *c != 0; c++) {
        if (*c >= 0x20 && (*c < 0x7F || *c >= 0xA0)) {
            characters.push_back(*c);
        }
    }
    @autoreleasepool {
        NSString* string = [NSString stringWithCharacters:characters.data() length:characters.size()];
        NSAttributedString* attributed =
            [[NSAttributedString alloc] initWithString:string
                                            attributes:@{(id)kCTFontAttributeName : (__bridge id)FontOf(weight)}];
        CTLineRef laid = CTLineCreateWithAttributedString((__bridge CFAttributedStringRef)attributed);
        const CFIndex first = (CFIndex)(std::find_if(characters.begin(), characters.end(),
                                                     [](UniChar c) { return c != ' ' && c != 0xA0; }) -
                                        characters.begin());
        line.width = (float)((CTLineGetTypographicBounds(laid, nullptr, nullptr, nullptr) -
                              CTLineGetTrailingWhitespaceWidth(laid) -
                              CTLineGetOffsetForStringIndex(laid, first, nullptr)) /
                             kUnits);
        line.width = std::max(line.width, 0.0f);
        for (id object in (__bridge NSArray*)CTLineGetGlyphRuns(laid)) {
            CTRunRef run = (__bridge CTRunRef)object;
            const size_t count = (size_t)CTRunGetGlyphCount(run);
            std::vector<CGGlyph> glyphs(count);
            std::vector<CGPoint> places(count);
            CTRunGetGlyphs(run, CFRangeMake(0, 0), glyphs.data());
            CTRunGetPositions(run, CFRangeMake(0, 0), places.data());
            for (size_t i = 0; i < count; i++) {
                line.letters.push_back({glyphs[i], (float)(places[i].x / kUnits)});
            }
        }
        CFRelease(laid);
    }
    return g_lines.emplace(std::move(key), std::move(line)).first->second;
}

// The letters' pictures, row after row on pages. Never taken off one before the
// reboot between levels: what a frame still being drawn shows can't change.
struct Page {
    id<MTLTexture> texture;
    uint32_t x = 0, y = 0, rowHeight = 0;
};
std::vector<Page> g_pages;
struct Picture {
    int page = -1;                 // -1: nothing to see (a space)
    uint32_t x, y, width, height;  // on it
    int left, top;                 // from the letter's own place, the picture's pixels, y down
};
std::unordered_map<uint64_t, Picture> g_pictures;

// Room on a page for a picture, with a clear pixel around it.
Page& RoomFor(uint32_t width, uint32_t height) {
    if (!g_pages.empty()) {
        Page& page = g_pages.back();
        if (page.x + width > kPage) {
            page.x = 0;
            page.y += page.rowHeight;
            page.rowHeight = 0;
        }
        if (page.y + height <= kPage) {
            return page;
        }
    }
    MTLTextureDescriptor* desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR8Unorm
                                                                                    width:kPage
                                                                                   height:kPage
                                                                                mipmapped:NO];
    desc.usage = MTLTextureUsageShaderRead;
    // White, as solid as it's covered.
    desc.swizzle = MTLTextureSwizzleChannelsMake(MTLTextureSwizzleOne, MTLTextureSwizzleOne, MTLTextureSwizzleOne,
                                                 MTLTextureSwizzleRed);
    Page page;
    page.texture = [Device() newTextureWithDescriptor:desc];
    page.texture.label = @"letters";
    g_pages.push_back(page);
    return g_pages.back();
}

// One pass of a box over `from`'s rows, into `to` with rows and columns swapped.
void Blur(const std::vector<uint8_t>& from, std::vector<uint8_t>& to, uint32_t width, uint32_t height, int reach) {
    for (uint32_t y = 0; y < height; y++) {
        const uint8_t* row = from.data() + (size_t)y * width;
        int sum = 0;
        for (int x = 0; x < reach && x < (int)width; x++) {
            sum += row[x];
        }
        for (int x = 0; x < (int)width; x++) {
            sum += x + reach < (int)width ? row[x + reach] : 0;
            sum -= x - reach - 1 >= 0 ? row[x - reach - 1] : 0;
            to[(size_t)x * height + y] = (uint8_t)(sum / (2 * reach + 1));
        }
    }
}

struct Wanted {
    float pixels;  // the em
    float narrow;
    int weight;
    bool shadow;
};

const Picture& PictureOf(CGGlyph glyph, const Wanted& how, int step) {
    // (Sizes in quarters of a pixel, and widths in hundredths, are near enough.)
    const uint32_t size = (uint32_t)std::lround(how.pixels * 4), wide = (uint32_t)std::lround(how.narrow * 100);
    const uint64_t key = (uint64_t)glyph | (uint64_t)size << 16 | (uint64_t)wide << 32 | (uint64_t)step << 40 |
                         (uint64_t)(how.weight == kMedium) << 44 | (uint64_t)how.shadow << 45;
    if (const auto at = g_pictures.find(key); at != g_pictures.end()) {
        return at->second;
    }
    Picture picture;
    const CGFloat scale = size / 4.0 / kUnits, scaleX = scale * wide / 100.0, shift = (CGFloat)step / kSteps;
    CGRect box;
    CTFontGetBoundingRectsForGlyphs(FontOf(how.weight), kCTFontOrientationDefault, &glyph, &box, 1);
    if (box.size.width > 0 && box.size.height > 0) {
        const int reach = how.shadow ? std::max(1, (int)std::lround(how.pixels * 0.045f)) : 0;
        const int edge = 1 + 2 * reach;
        const int left = (int)std::floor(box.origin.x * scaleX + shift) - edge;
        const int right = (int)std::ceil((box.origin.x + box.size.width) * scaleX + shift) + edge;
        const int bottom = (int)std::floor(box.origin.y * scale) - edge;  // y up
        const int top = (int)std::ceil((box.origin.y + box.size.height) * scale) + edge;
        const uint32_t width = (uint32_t)(right - left), height = (uint32_t)(top - bottom);
        if (width <= kPage && height <= kPage) {
            std::vector<uint8_t> covered((size_t)width * height);
            CGContextRef context =
                CGBitmapContextCreate(covered.data(), width, height, 8, width, nullptr, (CGBitmapInfo)kCGImageAlphaOnly);
            CGContextSetShouldAntialias(context, true);
            CGContextSetAllowsFontSubpixelPositioning(context, true);
            CGContextSetShouldSubpixelPositionFonts(context, true);
            CGContextSetAllowsFontSubpixelQuantization(context, false);
            CGContextSetShouldSubpixelQuantizeFonts(context, false);
            CGContextTranslateCTM(context, -left + shift, -bottom);
            CGContextScaleCTM(context, scaleX, scale);
            const CGPoint origin = CGPointZero;
            CTFontDrawGlyphs(FontOf(how.weight), &glyph, &origin, 1, context);
            CGContextRelease(context);
            if (how.shadow) {
                std::vector<uint8_t> across(covered.size());
                for (int pass = 0; pass < 2; pass++) {
                    Blur(covered, across, width, height, reach);
                    Blur(across, covered, height, width, reach);
                }
                for (uint8_t& c : covered) {
                    c = (uint8_t)std::min(255, c * 2);  // (thin strokes blur to little)
                }
            }
            Page& page = RoomFor(width, height);
            picture = {(int)g_pages.size() - 1, page.x, page.y, width, height, left, -top};
            [page.texture replaceRegion:MTLRegionMake2D(page.x, page.y, width, height)
                            mipmapLevel:0
                              withBytes:covered.data()
                            bytesPerRow:width];
            page.x += width;
            page.rowHeight = std::max(page.rowHeight, height);
        }
    }
    return g_pictures.emplace(key, picture).first->second;
}

// Every letter of a line, `down` pixels lower than it stands.
void DrawLetters(const Line& line, const Wanted& how, float x, int baseline, float scale, unsigned rgba) {
    int page = -1;
    for (const Line::Letter& letter : line.letters) {
        const float at = x + letter.x * how.pixels * how.narrow;
        float whole = std::floor(at);
        int step = (int)std::lround((at - whole) * kSteps);
        if (step == kSteps) {
            whole += 1;
            step = 0;
        }
        const Picture& picture = PictureOf(letter.glyph, how, step);
        if (picture.page < 0) {
            continue;
        }
        if (picture.page != page) {
            page = picture.page;
            FlatMaterialIs(MaterialOf(g_pages[(size_t)page].texture, StickerSampler()), NATIVE_BRIGHT_TWICE);
        }
        const float x0 = (whole + (float)picture.left) / scale, y0 = (float)(baseline + picture.top) / scale;
        const float x1 = x0 + (float)picture.width / scale, y1 = y0 + (float)picture.height / scale;
        const float s0 = (float)picture.x / kPage, s1 = (float)(picture.x + picture.width) / kPage;
        const float t0 = (float)picture.y / kPage, t1 = (float)(picture.y + picture.height) / kPage;
        NativeCorner* corner = NativeFlatShape(4, 0);
        NativeCornerSet(corner++, x0, y0, 0, rgba, s0, t0);
        NativeCornerSet(corner++, x1, y0, 0, rgba, s1, t0);
        NativeCornerSet(corner++, x1, y1, 0, rgba, s1, t1);
        NativeCornerSet(corner++, x0, y1, 0, rgba, s0, t1);
    }
}

}  // namespace

void ResetLetters() {
    g_pictures.clear();
    g_pages.clear();
}

}  // namespace frontline::render

using namespace frontline;
using namespace frontline::render;

extern "C" int NativeLettersReady(void) { return Ready(); }

extern "C" NativeLetters NativeLettersLike(float capital, float small, int typewriter) {
    NativeLetters look = {0, 1, kRegular, typewriter};
    if (Ready() && capital > kBlurred) {
        // (A letter's box on the disc has a blurred edge above and below.)
        const float larger = (small / capital) / (g_xHeight / g_capHeight);
        look.em = (capital - kBlurred) / g_capHeight * std::clamp(std::sqrt(larger), 1.0f, 1.2f);
        if (typewriter) {
            look.em *= 1.12f;  // (they were bold, too)
        }
        look.weight = look.em * RenderScale() < kSmall ? kMedium : kRegular;
    }
    return look;
}

extern "C" NativeLetters NativeLettersOf(float em) {
    return {em, 1, em * RenderScale() < kSmall ? kMedium : kRegular, 1};
}

extern "C" NativeLetters NativeLettersFit(NativeLetters look, const char* text, float room) {
    // A letter or two always has room, and a "1" took next to none.
    if (std::strlen(text) <= 2) {
        return look;
    }
    room = room * (look.scene ? NATIVE_LETTERS_SPARE_SCENE : NATIVE_LETTERS_SPARE) + 1;
    const float natural = NativeLettersWidth(&look, text);
    if (natural > room) {
        const float ratio = room / natural, narrow = std::max(ratio, 0.9f);
        look.narrow *= narrow;
        look.em *= ratio / narrow;
    }
    return look;
}

extern "C" float NativeLettersWidth(const NativeLetters* look, const char* text) {
    return Ready() ? LineOf(text, look->weight).width * look->em * look->narrow : 0;
}

extern "C" void NativeLettersDraw(const NativeLetters* look, const char* text, float x, float y, unsigned rgba) {
    if (!Ready() || (rgba & 0xFF) == 0) {
        return;
    }
    const Line& line = LineOf(text, look->weight);
    const float scale = RenderScale();
    Wanted how = {look->em * scale, look->narrow, look->weight, false};
    const int baseline = (int)std::lround(y * scale);
    const unsigned lightest = std::max({rgba >> 24, rgba >> 16 & 0xFF, rgba >> 8 & 0xFF});
    if (look->scene && lightest > 0x40) {
        how.shadow = true;
        const int down = std::max(1, (int)std::lround(how.pixels * 0.03f));
        // (Half as solid as the text, which is doubled.)
        DrawLetters(line, how, x * scale + (float)down, baseline + down, scale, (rgba & 0xFF) / 2);
        how.shadow = false;
    }
    DrawLetters(line, how, x * scale, baseline, scale, rgba);
}
