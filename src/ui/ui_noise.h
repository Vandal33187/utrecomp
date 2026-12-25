#pragma once

#include <cmath>
#include <cstdint>

#include "ui_easing.h"

namespace noise {
    // 0 to 1, stable per lattice point
    inline float hash(int x, int y, uint32_t seed) {
        uint32_t h = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(y) * 668265263u + seed * 2246822519u;
        h = (h ^ (h >> 13)) * 1274126177u;
        h ^= h >> 16;
        return (h & 0xFFFFFF) / static_cast<float>(0x1000000);
    }

    // value noise, 0 to 1. cols/rows make it tile
    inline float value(float x, float y, uint32_t seed, int cols = 0, int rows = 0) {
        int x0 = static_cast<int>(std::floor(x));
        int y0 = static_cast<int>(std::floor(y));
        float fx = easing::smoothstep(x - x0);
        float fy = easing::smoothstep(y - y0);
        auto at = [&](int ix, int iy) {
            if (cols > 0) {
                ix = ((ix % cols) + cols) % cols;
                iy = ((iy % rows) + rows) % rows;
            }
            return hash(ix, iy, seed);
        };
        float a = at(x0, y0) + (at(x0 + 1, y0) - at(x0, y0)) * fx;
        float b = at(x0, y0 + 1) + (at(x0 + 1, y0 + 1) - at(x0, y0 + 1)) * fx;
        return a + (b - a) * fy;
    }
} // namespace noise
