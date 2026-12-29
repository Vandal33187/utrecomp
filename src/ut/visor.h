#pragma once

#include <vector>

#include "game.h"

namespace game {
struct Triangle {
    Vec a, b, c, up;
};
// objects.cpp
void watch_objects(uint32_t play, Vec place, float reach);
void objects_near(std::vector<Triangle>& out, Vec place, float reach);
}
