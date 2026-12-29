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
static std::atomic<Clock::rep> last_aimed = 0, last_walked = 0;
static std::atomic<float> walk_x = 0.0f, walk_y = 0.0f;
static bool aimed = false; // in this frame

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
    aimed = true;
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

bool ut::walks_aiming(int within) {
    return move_aim && Clock::now().time_since_epoch() - Clock::duration(last_walked.load()) < std::chrono::milliseconds(within);
}

void ut::aim_walk(float x, float y) {
    walk_x = x;
    walk_y = y;
}

// At the end of what Link does in first person on foot, where the game stops him and turns him to the view
extern "C" void ut_aim_move(uint8_t* rdram, gpr player) {
    constexpr int link_speed = 0x83C, link_direction = 0x840, link_yaw = 0xB6, link_ground = 0x88;
    constexpr gpr registers = (gpr)(int32_t)0x8014A8C0u;
    constexpr int running = 0x6E; // how fast Link runs with what he wears on his feet, 600 is 6
    constexpr float step = 1.0f;
    static float speed = 0.0f;
    static int16_t direction = 0;
    bool now = aimed;
    aimed = false;
    // In water he only stands on the ground with the iron boots on
    if (!ut::move_aim || !now || !(MEM_HU(link_ground, player) & 1)) {
        speed = 0.0f;
        return;
    }
    last_walked = Clock::now().time_since_epoch().count();
    float x = walk_x, y = walk_y, length = std::min(std::sqrt(x * x + y * y), 1.0f);
    if (length > 0.05f) {
        direction = (int16_t)(int)std::lround(std::atan2(-x, y) * 32768.0f / 3.14159265f);
    }
    float fastest = std::clamp(MEM_H(running, (gpr)MEM_W(0, registers)) / 120.0f, 1.0f, 5.0f);
    speed = std::clamp(length > 0.05f ? length * fastest : 0.0f, speed - step, speed + step);
    if (speed <= 0.0f) return;
    MEM_H(link_direction, player) = (int16_t)(MEM_H(link_yaw, player) + direction);
    union { float f; int32_t i; } value{ speed };
    MEM_W(link_speed, player) = value.i;
}
