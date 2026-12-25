// HDR (hdr.h): the curve that fits it to the screen, and the test card.

#include "hdr.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace frontline::render {

float Light(float coded) {
    return coded <= 0.04045f ? coded / 12.92f : std::pow((coded + 0.055f) / 1.055f, 2.4f);
}

float Coded(float light) {
    return light <= 0.0031308f ? light * 12.92f : 1.055f * std::pow(light, 1.0f / 2.4f) - 0.055f;
}

float RollOff(float times, float headroom) {
    const float room = headroom - 1.0f;
    if (times <= 1.0f) {
        return times;
    }
    return room > 1e-3f ? 1.0f + room * (1.0f - std::exp((1.0f - times) / room)) : 1.0f;
}

static std::atomic<bool> g_compare;

void SetHdrCompare(bool on) { g_compare.store(on, std::memory_order_relaxed); }
bool HdrCompare() { return g_compare.load(std::memory_order_relaxed); }

HdrShow HdrShown() {
    static const HdrShow show = [] {
        const char* hdr = std::getenv("FRONTLINE_HDR");
        return hdr == nullptr                    ? kHdrAll
               : std::strcmp(hdr, "split") == 0 ? kHdrSplit
               : std::strcmp(hdr, "show") == 0  ? kHdrOver
               : std::strcmp(hdr, "alternate") == 0 ? kHdrAlternate
                                                 : kHdrAll;
    }();
    return HdrCompare() ? kHdrSplit : show;
}

bool HdrCard() {
    static const bool card = [] {
        const char* on = std::getenv("FRONTLINE_HDR_CARD");
        return on != nullptr && std::atoi(on) != 0;
    }();
    return card;
}

extern const char kHdrShaderSource[] = R"msl(
#include <metal_stdlib>
using namespace metal;

// (hdr.cpp's.)
static float HdrLight(float coded) {
    return coded <= 0.04045 ? coded / 12.92 : pow((coded + 0.055) / 1.055, 2.4);
}
static float HdrCoded(float light) {
    return light <= 0.0031308 ? light * 12.92 : 1.055 * pow(light, 1.0 / 2.4) - 0.055;
}
static float HdrRollOff(float times, float headroom) {
    const float room = headroom - 1.0;
    return times <= 1.0 ? times : room > 1e-3 ? 1.0 + room * (1.0 - exp((1.0 - times) / room)) : 1.0;
}

// A color of the picture's as the screen shows it. Its brightest channel is fitted and
// the others go with it, so it stays the color it is; without headroom that's the
// color it would be without HDR.
static float3 HdrFitted(float3 c, float headroom) {
    const float most = max3(c.r, c.g, c.b);
    return most <= 1.0 ? c : c * (HdrCoded(HdrRollOff(HdrLight(most), headroom)) / most);
}
)msl";

extern const char kHdrDisplaySource[] = R"msl(
struct HdrUniforms {
    float headroom;
    uint show, card;
    float shape;
};

// The test card, over the picture's upper half. Its first row has squares 1.25 to 8
// times as bright as the white around them, just as they are: those past what the screen
// can do look the same as the one before, or don't show at all. The second has the same
// as the game's are shown, which should all differ. Under them is what must look as
// without HDR: grays from black to white, and some colors.
constant float kCardTimes[8] = {1.25, 1.5, 2.0, 2.5, 3.0, 4.0, 6.0, 8.0};
constant uint kCardWords[8] = {0x1A25, 0x1A5F, 0x2FFF, 0x2A5F, 0x3FFF, 0x4FFF, 0x6FFF, 0x8FFF};  // (A: the point)

// Digits, three wide and five high, from the top left.
static bool CardDigit(uint digit, int2 at) {
    constexpr uint kDigits[11] = {0x7B6F, 0x2C97, 0x73E7, 0x73CF, 0x5BC9, 0x79CF, 0x79EF, 0x7249, 0x7BEF, 0x7BCF, 0x0002};
    return digit < 11 && all(at >= 0) && at.x < 3 && at.y < 5 && (kDigits[digit] >> (14 - (at.y * 3 + at.x)) & 1) != 0;
}

static bool HdrCardAt(float2 uv, constant HdrUniforms& u, thread float3& color) {
    if (uv.y >= 0.5) {
        return false;
    }
    const float y = uv.y * 2.0;
    color = float3(0.0);
    if (y < 0.7) {
        const bool fitted = y >= 0.35;
        const float down = fract(y / 0.35), across = uv.x * 8.0;
        const uint which = min(uint(across), 7u);
        const float2 in = float2(fract(across), down);
        const float tall = u.shape * 2.0 / 8.0 / 0.35;  // (a cell's width over its height)
        const float2 off = float2((in.x - 0.5) * tall, in.y - 0.42);
        if (in.x > 0.03 && in.x < 0.97 && down < 0.78) {
            const float light = kCardTimes[which], shown = fitted ? HdrRollOff(light, u.headroom) : light;
            color = float3(all(abs(off) < 0.2) ? HdrCoded(shown) : 1.0);
        } else if (down >= 0.8) {
            const float size = 0.026;
            const int2 at = int2(floor(float2((in.x - 0.5) * tall / size + 7.0, (down - 0.83) / size)));
            const int letter = at.x / 4;
            if (at.x >= 0 && letter < 4 && at.x % 4 < 3 && CardDigit(kCardWords[which] >> (12 - letter * 4) & 0xF, int2(at.x % 4, at.y))) {
                color = float3(0.7);
            }
        }
    } else if (y < 0.85) {
        color = float3(y < 0.775 ? uv.x : floor(uv.x * 17.0) / 16.0);
    } else {
        constexpr float3 kColors[8] = {float3(1, 0, 0), float3(0, 1, 0), float3(0, 0, 1), float3(1, 1, 0),
                                       float3(0.76, 0.58, 0.5), float3(0.35, 0.42, 0.25), float3(0.38, 0.48, 0.62), float3(0.5)};
        color = kColors[min(uint(uv.x * 8.0), 7u)];
    }
    return true;
}

// How far over white, in false colors: blue just over it, then green (twice), yellow
// (three times) and red (four and more).
static float3 HdrOverShown(float3 c) {
    const float most = max3(c.r, c.g, c.b);
    if (most <= 1.0 + 1.0 / 512.0) {
        return float3(dot(c, float3(0.3, 0.6, 0.1)) * 0.5);
    }
    const float far = clamp(HdrLight(most) - 1.0, 0.0, 3.0);
    return far < 1.0 ? mix(float3(0.1, 0.2, 1.0), float3(0.0, 0.9, 0.2), far)
         : far < 2.0 ? mix(float3(0.0, 0.9, 0.2), float3(1.0, 0.9, 0.0), far - 1.0)
                     : mix(float3(1.0, 0.9, 0.0), float3(1.0, 0.1, 0.0), far - 2.0);
}

static float3 HdrShown(float3 c, float2 uv, constant HdrUniforms& u) {
    float3 card;
    if (u.card != 0 && HdrCardAt(uv, u, card)) {
        return card;
    }
    if (u.show == 2) {
        return HdrOverShown(c);
    }
    return HdrFitted(c, u.show == 1 && uv.x < 0.5 ? 1.0 : u.headroom);
}
)msl";

}  // namespace frontline::render
