#pragma once

// How Link's skeleton moved since the last frame of the game, for the frames drawn in between.
// The renderer would move each part of the body in a straight line from where it was. That's fine for small steps, but in one frame
// Link can turn all the way around, or go from standing into running, and then arms and legs get shorter on the way. So for
// each limb the renderer gets the joints it hangs on (HostTurn in rt64_transform_group.h) and turns those. The same file is in all
// of the ports.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>

#include "hle/rt64_transform_group.h"

namespace link_turns {
constexpr int limb_count = 22, hand_limb = 16; // PLAYER_LIMB_..., the hand is the left one
constexpr uint32_t map_size = 0x800000 >> 3;
// What each limb hangs on, the first one is 1
constexpr int hangs_on[limb_count] = { 0, 0, 1, 2, 3, 4, 5, 3, 7, 8, 2, 10, 11, 10, 10, 14, 15, 10, 17, 18, 10, 10 };

struct Pose {
    float m[4][3]{}; // the axes and the place
    uint32_t frame = 0;
};

inline Pose upright(const float* matrix, uint32_t frame) { // without what makes it bigger or smaller
    Pose pose;
    pose.frame = frame;
    for (int row = 0; row < 4; row++) {
        const float* from = matrix + row * 4;
        float length = row == 3 ? 1.0f : std::max(std::sqrt(from[0] * from[0] + from[1] * from[1] + from[2] * from[2]), 1e-9f);
        for (int i = 0; i < 3; i++) pose.m[row][i] = from[i] / length;
    }
    return pose;
}
// Seen from the limb it hangs on
inline void relative(const Pose& limb, const Pose& from, float out[4][3]) {
    for (int row = 0; row < 4; row++) {
        for (int k = 0; k < 3; k++) {
            out[row][k] = 0;
            for (int i = 0; i < 3; i++) out[row][k] += (limb.m[row][i] - (row == 3 ? from.m[3][i] : 0.0f)) * from.m[k][i];
        }
    }
}

struct Body {
    uint16_t number = 0; // the joints for the matrices from here on

    // The first limb, everything else hangs on it. frame counts the frames of the game.
    void root(const float* matrix, uint32_t frame) {
        number = 0;
        std::fill(std::begin(numbers), std::end(numbers), (uint16_t)0);
        other = body_frame == frame; // someone else, like the one in the pause menu
        if (other) return;
        bool follows = body_frame == frame - 1;
        log();
        std::copy(std::begin(now), std::end(now), std::begin(last));
        body_frame = frame;
        now[1] = upright(matrix, frame);
        angle = follows ? turned() : 0.0f;
        turning = angle;
        number = joints_of(1);
    }

    // What another limb hangs on, for those that aren't drawn
    void joint(int index, const float* matrix) {
        if (!other && index > 1 && index < limb_count && now[index].frame != body_frame) now[index] = upright(matrix, body_frame);
    }

    // The matrix of another limb, null if it's known already
    void limb(int index, const float* matrix) {
        number = 0;
        if (other || index < 1 || index >= limb_count) return;
        if (matrix != nullptr && index > 1) now[index] = upright(matrix, body_frame);
        number = joints_of(index);
    }

private:
    Pose last[limb_count], now[limb_count];
    uint16_t numbers[limb_count]{};
    uint32_t body_frame = 0;
    float angle = 0, turning = 0; // around the y axis
    uint16_t used = 0;
    bool other = false;

    // How far the body turned around the y axis. The rest of its way is short.
    float turned() const {
        auto t = [&](int i, int k) { float sum = 0; for (int row = 0; row < 3; row++) sum += last[1].m[row][i] * now[1].m[row][k]; return sum; };
        constexpr float pi = 3.14159265f;
        float c = t(0, 0) + t(2, 2), s = t(2, 0) - t(0, 2);
        if (std::sqrt(c * c + s * s) <= 1.0f) return 0; // head over heels, the shortest way is right
        float result = std::atan2(s, c);
        // A spin goes on the same way when it's more than half a turn. Not after a single quick turn: a small step back
        // would be a whole circle.
        if (std::abs(turning) > 1.2f && std::abs(result) > 1.6f && result * turning < 0) {
            float around = result + (turning > 0 ? 2 * pi : -2 * pi);
            if (std::abs(around - turning) < 1.2f) result = around;
        }
        return result;
    }

    uint16_t joints_of(int index) {
        if (numbers[index] != 0) return numbers[index];
        int chain[RT64::HostTurn::MaxJoints], count = 0;
        for (int limb = index; limb != 0; limb = hangs_on[limb]) {
            if (count == RT64::HostTurn::MaxJoints || now[limb].frame != body_frame || last[limb].frame != body_frame - 1) return 0;
            chain[count++] = limb;
        }
        used = (uint16_t)(used % (RT64::HostTurnCount - 1) + 1);
        RT64::HostTurn& turn = RT64::hostTurns[used];
        turn.angle = angle;
        turn.jointCount = count;
        for (int i = 0; i < count; i++) {
            int limb = chain[count - 1 - i];
            RT64::HostTurn::Joint& joint = turn.joints[i];
            joint.hold = false;
            if (i == 0) {
                std::copy(&last[limb].m[0][0], &last[limb].m[0][0] + 12, &joint.prev[0][0]);
                std::copy(&now[limb].m[0][0], &now[limb].m[0][0] + 12, &joint.cur[0][0]);
                continue;
            }
            relative(last[limb], last[hangs_on[limb]], joint.prev);
            relative(now[limb], now[hangs_on[limb]], joint.cur);
            if (limb == hand_limb) {
                // At the start of a spin attack the hand turns by exactly half, and each way around would look like the sword
                // turns in it. So it's held as it is now.
                float trace = 0;
                for (int row = 0; row < 3; row++) for (int k = 0; k < 3; k++) trace += joint.prev[row][k] * joint.cur[row][k];
                joint.hold = trace < -0.2f; // more than 127 degrees
            }
        }
        return numbers[index] = used;
    }

    // LINK_TURNS=1 writes the skeleton of each frame to the log
    void log() const {
        static const bool on = getenv("LINK_TURNS") != nullptr;
        if (!on || body_frame == 0) return;
        char line[4096];
        int length = snprintf(line, sizeof(line), "SKELETON %u %.4f", body_frame, angle);
        for (int i = 0; i < (limb_count - 1) * 12; i++) {
            const Pose& pose = now[1 + i / 12];
            length += snprintf(line + length, sizeof(line) - length, " %.4f", pose.frame == body_frame ? pose.m[i / 3 % 4][i % 3] : 0.0f);
        }
        fprintf(stderr, "%s\n", line);
    }
};

inline std::unique_ptr<uint16_t[]> map; // the joints of each matrix, by its address
inline void start() {
    if (map != nullptr) return;
    map = std::make_unique<uint16_t[]>(map_size);
    RT64::hostTransformTurns = map.get();
}
} // namespace link_turns
