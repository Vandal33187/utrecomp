// The beds in the Stellar Rest Chamber (mod "Gameplay Extras"): nobody bumps into them, and Link has something against each one.
// What he says is asked for at a sign that isn't drawn, see talk.cpp.

#include <string>

#include "game.h"
#include "ut.h"

using namespace game;

namespace {
constexpr int scene_rest = 0x28, sign_bed = 0x5D09;
constexpr uint32_t sign_pushes = 0x180 + 0x12; // of its collider
constexpr float reach = 45;

// The middle. Six are by the entrance, four at the far end, where the floor is higher and the stars hang.
struct Bed {
    float x, z;
    bool far_end;
    float floor() const { return far_end ? -102.0f : -118.0f; }
};
constexpr Bed beds[] = { { 94, -293, true }, { 94, -237, true }, { -221, -287, true }, { -221, -334, true },
                         { 94, -765, false }, { 94, -709, false }, { 94, -651, false }, { -228, -766, false }, { -228, -708, false }, { -228, -652, false } };
int bed = 0;

// The beds are low boxes in the area's collision, Link stepped onto them. Everybody walks through all ten of them now.
// Arrows still hit them.
void solid_beds(uint8_t* rdram, uint32_t play, bool solid) {
    constexpr uint32_t play_collision = 0x7C0;
    constexpr int passable = 0x4000, height = 8, left = -276, left_end = -174, right = 46, right_end = 142;
    uint32_t area = word(rdram, play + play_collision);
    if (area < 0x80000000u) return;
    uint32_t points = word(rdram, area + 0x10), polygons = word(rdram, area + 0x18);
    if (points < 0x80000000u || polygons < 0x80000000u) return;
    for (int i = 0; i < MEM_HU(0x14, at(area)); i++) {
        uint32_t polygon = polygons + i * 16;
        bool is_left = true, is_right = true, on_top = false, is_bed = true;
        for (int k = 0; k < 3; k++) {
            uint32_t point = points + (MEM_HU(2 + k * 2, at(polygon)) & 0x1FFF) * 6;
            int x = MEM_H(0, at(point)), y = MEM_H(2, at(point));
            is_left &= x >= left && x <= left_end;
            is_right &= x >= right && x <= right_end;
            is_bed &= y == -94 || y == -94 - height || y == -110 || y == -110 - height; // the back of the room is lower
            on_top |= y == -94 || y == -110;
        }
        if (!is_bed || !on_top || (!is_left && !is_right)) continue;
        int flags = MEM_HU(2, at(polygon));
        MEM_H(2, at(polygon)) = (int16_t)(solid ? flags & ~passable : flags | passable);
    }
}
} // namespace

std::string game::bed_text() { return beds[bed].far_end ? "Too bright\x02" : "Too noisy\x02"; }

// Before Link does anything
void game::bed_frame(uint8_t* rdram, const recomp_context* ctx, uint32_t play, uint32_t link) {
    if (MEM_H(0, at(play + play_scene)) != scene_rest) return;
    solid_beds(rdram, play, !ut::beds_on);
    if (!ut::beds_on) {
        keep_sign(rdram, ctx, play, sign_bed, false, {}, 0);
        return;
    }
    if (asked(rdram, play)) {
        keep_sign(rdram, ctx, play, sign_bed, true, {}, 0);
        return;
    }
    // The nearest one Link looks at. There's a poster by the entrance, which is to be read from beside a bed.
    Vec me = vec(rdram, link + actor_pos), looks = facing(MEM_H(0, at(link + actor_yaw))), place{}, to{};
    float nearest = reach;
    for (int i = 0; i < (int)std::size(beds); i++) {
        float x = std::max(std::abs(me.x - beds[i].x) - 47, 0.0f), z = std::max(std::abs(me.z - beds[i].z) - 18, 0.0f), far = std::hypot(x, z);
        // near where Link stands, but on the bed
        Vec there{ std::clamp(me.x, beds[i].x - 35, beds[i].x + 35), beds[i].floor(), beds[i].z }, away = me - there;
        float distance = std::hypot(away.x, away.z);
        if (far >= nearest || (distance > 20 && -(away.x * looks.x + away.z * looks.z) < 0.5f * distance)) continue;
        nearest = far, bed = i, place = there, to = away;
    }
    if (uint32_t sign = keep_sign(rdram, ctx, play, sign_bed, nearest < reach, place, 0)) {
        write_real(rdram, sign + actor_pos, place.x);
        write_real(rdram, sign + actor_pos + 4, place.y);
        write_real(rdram, sign + actor_pos + 8, place.z);
        MEM_B(sign_pushes, at(sign)) = MEM_BU(sign_pushes, at(sign)) & ~1; // nothing to bump into
        MEM_H(0, at(sign + actor_yaw)) = (int16_t)std::lround(std::atan2(to.x, to.z) * 32768.0f / 3.14159265f);
    }
}
