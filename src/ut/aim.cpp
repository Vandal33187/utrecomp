// Aiming with the mouse. The hook is in tools/recomp/ut.toml.
//
// Everything aimed or looked at in first person goes through one function of the player, which adds the stick to the
// view's angles and keeps them within its limits. The mouse is added right before it, so it moves the view by an angle
// instead of a speed and the limits stay the same.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>

#include "recomp.h"

#include "ut.h"

using Clock = std::chrono::steady_clock;

static std::atomic<float> yaw = 0.0f, pitch = 0.0f; // not used yet, in degrees
static std::atomic<Clock::rep> last_aimed = 0;

bool ut::is_aiming(int within) {
    // the game does this 20 times a second
    return Clock::now().time_since_epoch() - Clock::duration(last_aimed.load()) < std::chrono::milliseconds(within);
}

void ut::aim(float right, float down) {
    yaw += right;
    pitch += down;
}

void ut::reset_aim() {
    yaw = 0.0f;
    pitch = 0.0f;
}

extern "C" void ut_aim(uint8_t* rdram, gpr player) {
    last_aimed = Clock::now().time_since_epoch().count();
    auto add = [&](int offset, std::atomic<float>& angle, float sign) {
        // keep what's too little for the game's angles, and stay below the half turn where they wrap around
        float left = angle.exchange(0.0f) * 65536.0f / 360.0f;
        int units = (int)std::clamp(left, -8000.0f, 8000.0f);
        if (std::abs(left) < 8000.0f) {
            angle += (left - units) * 360.0f / 65536.0f;
        }
        MEM_H(offset, player) = (int16_t)(MEM_H(offset, player) + (int)(units * sign));
    };
    add(0x44, pitch, 1.0f);
    add(0x46, yaw, -1.0f);
}
