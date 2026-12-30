// What the upscaler's checks share.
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

// model.mm: the model against PyTorch, and the encoder.
void TestModel();
void TestEncoder();

// disc.mm: the real disc's textures against tools/extract_textures.py's dump of them, and
// tools/upscale_textures.py's logs (null for none).
void TestDisc(const char* disc, const char* dump, const char* upscaled);
