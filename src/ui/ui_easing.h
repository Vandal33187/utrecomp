#pragma once

#include <algorithm>
#include <cmath>

// t is clamped to 0..1
namespace easing {
    inline float quad_in(float t) {
        t = std::clamp(t, 0.0f, 1.0f);
        return t * t;
    }

    inline float quad_out(float t) {
        t = std::clamp(t, 0.0f, 1.0f);
        return 1.0f - (1.0f - t) * (1.0f - t);
    }

    inline float cubic_out(float t) {
        t = std::clamp(t, 0.0f, 1.0f);
        return 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
    }

    // Fraction of the way to a target covered in dt with time constant tau, framerate independent
    inline float follow(float tau, float dt) {
        return 1.0f - std::exp(-dt / tau);
    }

    inline void approach(float& value, float target, float tau, float dt) {
        value += (target - value) * follow(tau, dt);
    }

    inline float smoothstep(float t) {
        t = std::clamp(t, 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }
} // namespace easing

// Open/close timing for the pause menu, settings and dialogs
namespace menu_motion {
    constexpr float open_time = 0.18f;
    constexpr float close_time = 0.12f;
} // namespace menu_motion
