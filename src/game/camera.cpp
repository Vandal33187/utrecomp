#include <cmath>
#include <numbers>

#include "recomp.h"
#include "librecomp/helpers.hpp"
#include "gfx.h"

// Tells RT64 when to skip camera interpolation, otherwise a hard cut gets an in-between frame with the camera halfway
// between the two shots. Same approach and thresholds as Zelda64Recomp.

namespace {
    constexpr uint32_t camera_transform_id = 0x10;
    // offsets into View and PlayState
    constexpr uint32_t view_gfx_ctx = 0x4;
    constexpr uint32_t view_fovy = 0x18;
    constexpr uint32_t view_eye = 0x28;
    constexpr uint32_t view_at = 0x34;
    constexpr uint32_t play_scene_id = 0xA4;
    constexpr uint32_t play_view = 0xB8;
    constexpr uint32_t play_cs_ctx = 0x1D64;
    constexpr uint32_t cs_ctx_state = 0x08;
    constexpr uint32_t cs_ctx_cur_frame = 0x10;

    struct Vec3 {
        float x, y, z;

        Vec3 operator+(const Vec3& o) const { return { x + o.x, y + o.y, z + o.z }; }
        Vec3 operator-(const Vec3& o) const { return { x - o.x, y - o.y, z - o.z }; }
        float dist(const Vec3& o) const {
            return std::sqrt((x - o.x) * (x - o.x) + (y - o.y) * (y - o.y) + (z - o.z) * (z - o.z));
        }
    };

    uint32_t view = 0;
    bool camera_cut = false;
    bool camera_skipped = false;
    // set by a patch that moves the camera itself and knows it doesn't cut, see recomp_camera_continuous
    bool camera_continuous = false;

    Vec3 prev_eye{}, prev_at{}, eye_velocity{}, at_velocity{};

    Vec3 read_vec3(uint8_t* rdram, uint32_t addr) {
        return { tml::read_f32(rdram, addr), tml::read_f32(rdram, addr + 4), tml::read_f32(rdram, addr + 8) };
    }

    bool should_interpolate(const Vec3& eye, const Vec3& at) {
        // compare where the camera ended up against where it was heading
        Vec3 predicted_eye = prev_eye + eye_velocity;
        Vec3 predicted_at = prev_at + at_velocity;
        eye_velocity = eye - prev_eye;
        at_velocity = at - prev_at;
        prev_eye = eye;
        prev_at = at;

        float eye_dist = predicted_eye.dist(eye);
        float at_dist = predicted_at.dist(at);
        float velocity_diff = eye_velocity.dist(at_velocity);

        if (velocity_diff <= 3.0f && eye_dist <= 100.0f && at_dist <= 100.0f) {
            return true;
        }
        if (at_dist <= 10.0f && eye_dist <= 300.0f) {
            return true;
        }
        if (eye_dist <= 10.0f && at_dist <= 300.0f) {
            return true;
        }
        if (velocity_diff > 50.0f || at_dist > 50.0f || eye_dist > 300.0f) {
            eye_velocity = {};
            at_velocity = {};
            return false;
        }
        return true;
    }
} // namespace

void tml::mark_camera_cut() {
    camera_cut = true;
}

// Deku Grove's credits shot runs along the edge of the map, and widescreen shows past it on the right. Narrow the view
// there so it's never wider than the original 4:3, cropping some of the top and bottom instead. TML only, after
// tml_view_apply_begin.
extern "C" void tml_narrow_grove_credits_shot(uint8_t* rdram) {
    constexpr int16_t deku_grove = 0x5D;
    constexpr int32_t credits_layer = 4;
    constexpr uint8_t cs_state_run = 2;
    constexpr uint8_t cs_state_run_unstoppable = 4;
    constexpr uint16_t shot_end = 180;
    constexpr float original_aspect = 4.0f / 3.0f;
    // last written value, View_Apply can run more than once a frame with the same fov
    static float narrowed = 0.0f;

    uint32_t play = tml::current_play();
    if (play == 0 || view != play + play_view) {
        return;
    }
    uint8_t cs_state = tml::byte(rdram, play + play_cs_ctx + cs_ctx_state);
    if (static_cast<int16_t>(tml::half(rdram, play + play_scene_id)) != deku_grove ||
        static_cast<int32_t>(tml::word(rdram, tml::ram::save_context + tml::save::scene_layer)) != credits_layer ||
        (cs_state != cs_state_run && cs_state != cs_state_run_unstoppable) ||
        tml::half(rdram, play + play_cs_ctx + cs_ctx_cur_frame) >= shot_end) {
        return;
    }

    float aspect = tml::target_aspect_ratio(original_aspect);
    float fovy = tml::read_f32(rdram, view + view_fovy);
    if (aspect <= original_aspect || fovy == narrowed) {
        return;
    }
    constexpr float pi = std::numbers::pi_v<float>;
    float half = std::atan(std::tan(fovy * (pi / 360.0f)) * original_aspect / aspect);
    narrowed = half * (360.0f / pi);
    tml::write_f32(rdram, view + view_fovy, narrowed);
}

extern "C" void tml_view_apply_begin(uint8_t* rdram, uint32_t view_addr) {
    (void)rdram;
    view = view_addr;
}

// right after View_Apply sets up a perspective view
extern "C" void tml_view_applied(uint8_t* rdram) {
    uint32_t play = tml::current_play();
    if (play == 0) {
        return;
    }
    if (view != play + play_view) {
        return;
    }

    Vec3 eye = read_vec3(rdram, view + view_eye);
    Vec3 at = read_vec3(rdram, view + view_at);
    bool interpolate = (should_interpolate(eye, at) || camera_continuous) && !camera_cut;
    camera_cut = false;
    camera_continuous = false;
    camera_skipped = !interpolate;

    uint32_t component = interpolate ? G_EX_COMPONENT_INTERPOLATE : G_EX_COMPONENT_SKIP;
    GfxCommand cmds[2];
    gEXMatrixGroupSimple(&cmds[0], camera_transform_id, G_EX_NOPUSH, 0x04 /* G_MTX_PROJECTION */, component, component,
                         component, component, G_EX_COMPONENT_INTERPOLATE, G_EX_ORDER_LINEAR, G_EX_EDIT_NONE);

    uint32_t gfx_ctx = tml::word(rdram, view + view_gfx_ctx);
    tml::gfx_append(rdram, gfx_ctx, tml::gfx_poly_opa, cmds, 2);
    tml::gfx_append(rdram, gfx_ctx, tml::gfx_poly_xlu, cmds, 2);
}

extern "C" void recomp_camera_was_skipped(uint8_t* rdram, recomp_context* ctx) {
    _return<s32>(ctx, camera_skipped);
}

// this frame's camera continues from the last one however fast it moves, for patches that place it themselves
extern "C" void recomp_camera_continuous(uint8_t* rdram, recomp_context* ctx) {
    camera_continuous = true;
}
