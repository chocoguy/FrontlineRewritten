// Comparing two pictures (compare.h).

#include "compare.h"

#include <algorithm>
#include <cstdlib>

namespace frontline::render {

Difference Comparer::Compare(const uint8_t* a, const uint8_t* b, uint32_t width, uint32_t height) {
    enum : uint8_t { kIsOff = 1, kInBlock = 2 };
    Difference d = {};
    const uint32_t pixels = width * height;
    m_marks.assign(pixels, 0);
    for (uint32_t i = 0; i < pixels; i++) {
        uint32_t by = 0;
        for (int c = 0; c < 3; c++) {
            by = std::max(by, (uint32_t)std::abs(a[i * 4 + c] - b[i * 4 + c]));
        }
        if (by == 0) {
            continue;
        }
        if (d.differ++ == 0) {
            d.first = i;
        }
        d.over2 += by > 2;
        d.most = std::max(d.most, by);
        if (by > kOff) {
            d.off++;
            m_marks[i] = kIsOff;
        }
    }
    if (d.off < 4) {
        return d;
    }
    for (uint32_t y = 0; y + 1 < height; y++) {
        for (uint32_t x = 0; x + 1 < width; x++) {
            uint8_t* m = &m_marks[y * width + x];
            if ((m[0] & m[1] & m[width] & m[width + 1] & kIsOff) != 0) {
                m[0] |= kInBlock;
                m[1] |= kInBlock;
                m[width] |= kInBlock;
                m[width + 1] |= kInBlock;
            }
        }
    }
    // Blocks that touch, corners included, are one cluster.
    for (uint32_t i = 0; i < pixels; i++) {
        if ((m_marks[i] & kInBlock) == 0) {
            continue;
        }
        uint32_t size = 0, left = width, top = height, right = 0, bottom = 0;
        m_stack.assign(1, i);
        m_marks[i] = 0;
        while (!m_stack.empty()) {
            const uint32_t at = m_stack.back(), x = at % width, y = at / width;
            m_stack.pop_back();
            size++;
            left = std::min(left, x), right = std::max(right, x);
            top = std::min(top, y), bottom = std::max(bottom, y);
            for (uint32_t ny = y > 0 ? y - 1 : 0; ny <= std::min(y + 1, height - 1); ny++) {
                for (uint32_t nx = x > 0 ? x - 1 : 0; nx <= std::min(x + 1, width - 1); nx++) {
                    const uint32_t n = ny * width + nx;
                    if ((m_marks[n] & kInBlock) != 0) {
                        m_marks[n] = 0;
                        m_stack.push_back(n);
                    }
                }
            }
        }
        d.clusters++;
        d.clustered += size;
        if (size > d.largest) {
            d.largest = size;
            d.left = left, d.top = top, d.right = right, d.bottom = bottom;
        }
    }
    return d;
}

}  // namespace frontline::render
