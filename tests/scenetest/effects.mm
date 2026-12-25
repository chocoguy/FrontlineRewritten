// The effects the GPU draws: their file and their ids.

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <cstdio>
#include <string>

#include "effects_file.h"
#include "render/effect_sheets.h"
#include "render/hdr.h"
#include "render/scene_shader.h"
#include "render/water.h"
#include "scenetest.h"

using namespace frontline;
using namespace frontline::render;

void TestEffects() {
    std::printf("the effects' file\n");
    // As the disc has them.
    EXPECT(EffectId("GrenadeExplosion") == 0x1CD6E4B5 && EffectId("ExpMdFire_Fire1") == 0x25577D51 &&
               EffectId("uboat_burning_fire_1_3") == 0x58CA9194,
           "ids by name");
    const std::string text = R"({
  "format": "frontline-effects", "version": 1,
  "effects": {
    "GrenadeSmoke": {"look": "smoke", "size": 1.25, "share": 0.5, "burst": 0.75, "frames": 4, "tint": [0.4, 0.38, 0.35], "ground": 0.5},
    "ExpMdFire_Smoke1": "GrenadeSmoke",
    "GrenadeExplosion": {"look": "flash", "light": 2, "cover": 0, "over": 3},
    "ExpMdSand_breakup": {"look": "dirt", "spray": 1, "flash": 1.5, "most": 20},
    "picture c518390f14969a8f": {"look": "smoke", "own": 1}
  },
  "flashes": {"rifle": {"guns": [14, 15], "over": 2.5, "core": 0.38, "frames": 3, "vary": 0.25, "world": 0.4, "jet": 0.5, "tint": [1, 0.9, 0.8]}, "other": {}, "wide": {"size": 1.5}}
})";
    effects::File file, again;
    std::string error;
    EXPECT(effects::Parse(text, file, error), "%s", error.c_str());
    const std::string first = effects::Format(file);
    EXPECT(effects::Parse(first, again, error), "%s", error.c_str());
    EXPECT(effects::Format(again) == first, "not the same again:\n%s", first.c_str());
    SetEffectLooks(effects::LooksOf(again));
    const EffectLook* smoke = LookOf(EffectId("ExpMdFire_Smoke1"));
    EXPECT(smoke != nullptr && smoke->kind == EffectKind::kSmoke && smoke->size == 1.25f && smoke->tint[1] == 0.38f &&
               smoke->ground == 0.5f && smoke->share == 0.5f && smoke->burst == 0.75f && smoke->frames == 4.0f && smoke->light == 1.0f,
           "another's look");
    const EffectLook* flash = LookOf(0x1CD6E4B5);
    EXPECT(flash != nullptr && flash->kind == EffectKind::kFlash && flash->light == 2.0f && flash->cover == 0.0f && OverOf(*flash) == 3.0f, "its own");
    EXPECT(OverOf(EffectLook{.kind = EffectKind::kFlash}) == FlashLook().over && OverOf(EffectLook{.kind = EffectKind::kFireball}) > 1.0f &&
               OverOf(EffectLook{.kind = EffectKind::kFlame}) > 1.0f && OverOf(EffectLook{.kind = EffectKind::kSmoke}) == 1.0f,
           "fire is over white by its kind, and smoke isn't");
    EXPECT(LookOf(EffectId("GrenadeShrap")) == nullptr, "one that isn't there is the disc's");
    const EffectLook* sand = LookOf(EffectId("ExpMdSand_breakup"));
    EXPECT(sand != nullptr && sand->kind == EffectKind::kDirt && sand->spray == 1.0f && sand->flash == 1.5f && sand->most == 20.0f,
           "loose earth");
    const EffectLook* placed = LookOf(PictureId(0xc518390f14969a8full));
    EXPECT(placed != nullptr && placed->kind == EffectKind::kSmoke && placed->own == 1.0f, "one known by its picture");
    const std::vector<FlashLook> flashes = effects::FlashesOf(again);
    EXPECT(flashes.size() == 3 && flashes[1].guns == std::vector<int>({14, 15}) && flashes[1].core == 0.38f && flashes[1].frames == 3.0f && flashes[1].vary == 0.25f && flashes[1].world == 0.4f && flashes[1].jet == 0.5f &&
               flashes[1].tint[2] == 0.8f && flashes[1].over == 2.5f && flashes[0].over == FlashLook().over && flashes[1].size == 1.0f && flashes[0].guns.empty() && flashes[2].size == 1.5f,
           "the flashes");
    // The editor's: other looks from the next pass on, and the disc's to compare.
    PreviewEffectLooks({{0x1CD6E4B5, EffectLook{.kind = EffectKind::kSmoke}}});
    EXPECT(LookOf(0x1CD6E4B5)->kind == EffectKind::kFlash, "a preview waits for the next pass");
    TakeEffectLooksPreview();
    EXPECT(LookOf(0x1CD6E4B5)->kind == EffectKind::kSmoke && LookOf(EffectId("ExpMdFire_Smoke1")) == nullptr, "then it's all there is");
    SetEffectsHidden(true);
    TakeEffectLooksPreview();
    EXPECT(LookOf(0x1CD6E4B5) == nullptr, "hidden");
    SetEffectsHidden(false);
    TakeEffectLooksPreview();
    EXPECT(LookOf(0x1CD6E4B5) != nullptr, "and back");
    EXPECT(EffectNames().contains("picture c518390f14969a8f"), "a picture's name is kept");
    SetEffectLooks({});
    EXPECT(LookOf(0x1CD6E4B5) == nullptr, "none: the disc's");
    EXPECT(effects::Parse("{\"effects\": {}}", file, error) && effects::Parse(effects::Format(file), again, error), "empty");
    for (const char* bad : {R"("a": {"size": 1})", R"("a": {"look": "glass"})", R"("a": {"look": 3})",
                            R"("a": {"look": "smoke", "sise": 1})", R"("a": {"look": "smoke", "size": "big"})",
                            R"("a": {"look": "smoke", "size": null})", R"("a": {"look": "smoke", "tint": [1, 2]})",
                            R"("a": "b")", R"("a": "a")", R"("a": 3)"}) {
        error.clear();
        EXPECT(!effects::Parse(std::string(R"({"effects": {)") + bad + "}}", file, error) && !error.empty(), "%s", bad);
    }
    for (const char* bad : {R"("a": 1)", R"("a": {"guns": 6})", R"("a": {"guns": []})", R"("a": {"guns": ["Colt"]})",
                            R"("a": {"cores": 1})", R"("a": {"core": "hot"})"}) {
        error.clear();
        EXPECT(!effects::Parse(std::string(R"({"flashes": {)") + bad + "}}", file, error) && !error.empty(), "%s", bad);
    }
    // The file the game ships with.
    NSString* shipped = [NSString stringWithContentsOfFile:@FRONTLINE_SOURCE "/content/levels/effects.json"
                                                  encoding:NSUTF8StringEncoding
                                                     error:nil];
    EXPECT(shipped != nil && effects::Parse(shipped.UTF8String, file, error), "effects.json: %s", error.c_str());

    std::printf("the effects' shaders\n");
    NSError* problem = nil;
    id<MTLLibrary> library = [MTLCreateSystemDefaultDevice()
        newLibraryWithSource:[NSString stringWithFormat:@"%s%s%s%s%s%s", kHdrShaderSource, kSceneShaderSource, kWaterShaderSource,
                                                        kNoiseShaderSource, kFlashShaderSource, kLookShaderSource]
                     options:nil
                       error:&problem];
    EXPECT(library != nil, "%s", problem.localizedDescription.UTF8String);
    for (NSString* name in @[ @"flash_vertex", @"flash_fragment", @"shot_vertex", @"shot_fragment", @"look_vertex", @"look_fragment", @"look_soft", @"look_soft_ms" ]) {
        EXPECT([library.functionNames containsObject:name], "%s", name.UTF8String);
    }
    library = [MTLCreateSystemDefaultDevice() newLibraryWithSource:[NSString stringWithFormat:@"%s%s", kNoiseShaderSource, kSheetShaderSource]
                                                           options:nil
                                                             error:&problem];
    for (NSString* name in @[ @"sheet_frame", @"thrown_frame" ]) {
        EXPECT([library.functionNames containsObject:name], "%s: %s", name.UTF8String, problem.localizedDescription.UTF8String);
    }
}
