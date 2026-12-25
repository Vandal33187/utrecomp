#include <cstdint>
#include <cstring>

#include "gfx.h"

// Cutscene camera fix.
//
// SharpOcarina starts every camera shot with its first point repeated and a 1 frame duration on the first segment or
// two. The game's B-spline skips past those one frame after the cut, so the camera jumps on the frame after every
// hard cut. Skip them on the cut frame instead, so the shot starts where it would have been a frame later and moves
// smoothly from there.

namespace {
    // CutsceneCameraPoint
    constexpr uint32_t point_size = 0x10;
    constexpr uint32_t point_continue_flag = 0x0;
    constexpr uint32_t point_next_point_frame = 0x2;

    // Camera
    constexpr uint32_t camera_cur_frame = 0x4;
    constexpr uint32_t camera_keyframe = 0x8;
    constexpr uint32_t camera_at_points = 0x124;
    constexpr uint32_t camera_eye_points = 0x128;

    constexpr int8_t cs_cam_stop = -1;

    bool stops(uint8_t* rdram, uint32_t points, int key) {
        for (int i = 0; i < 3; i++) {
            if (static_cast<int8_t>(tml::byte(rdram, points + (key + i)) * point_size + point_continue_flag) ==
                cs_cam_stop) {
                return true;
            }
        }
        return false;
    }

    uint16_t duration(uint8_t* rdram, uint32_t points, int key) {
        return tml::half(rdram, points + key * point_size + point_next_point_frame);
    }
} // namespace

// called from Camera_Demo1 right before it evaluates the splines
extern "C" void tml_cs_spline_start(uint8_t* rdram, uint32_t camera) {
    uint32_t at_points = tml::word(rdram, camera + camera_at_points);
    uint32_t eye_points = tml::word(rdram, camera + camera_eye_points);
    int key = (int16_t)tml::half(rdram, camera + camera_keyframe);

    // first frame of a shot only
    if (at_points == 0 || eye_points == 0 || key != 0 || tml::read_f32(rdram, camera + camera_cur_frame) != 0.0f) {
        return;
    }

    // new shot, don't let RT64 blend it with the last one
    tml::mark_camera_cut();

    // the eye list has its own timing in vanilla cutscenes, leave those alone
    while (duration(rdram, at_points, key + 1) == 1 && duration(rdram, eye_points, key + 1) == 0 &&
           !stops(rdram, at_points, key + 1) && !stops(rdram, eye_points, key + 1)) {
        key++;
    }

    tml::half(rdram, camera + camera_keyframe) = static_cast<uint16_t>(key);
}
