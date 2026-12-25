// What the scene renderer's checks share.
#pragma once

#include <cstdio>

extern int g_failures;

#define EXPECT(cond, ...)                      \
    do {                                       \
        if (!(cond)) {                         \
            std::printf("  FAIL %s: ", #cond); \
            std::printf(__VA_ARGS__);          \
            std::printf("\n");                 \
            g_failures++;                      \
        }                                      \
    } while (0)

void TestParticles();  // particles.mm
void TestCover();
void TestWater();    // water.mm
void TestEffects();  // effects.mm
void TestStickers();  // stickers.mm
void TestModels();  // models.mm
void TestRays();  // rays.mm
void TestShine();  // shine.mm
void TestHdr();  // hdr.mm
