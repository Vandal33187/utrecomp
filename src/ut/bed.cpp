// The beds in the Stellar Rest Chamber (mod "Gameplay Extras"). Link lies down with the movements from the start of Ocarina of
// Time, which the game still has as actions 38 (asleep), 40 (sits up) and 41 (stands up) for cutscenes, and wakes up with
// full health and magic. The question is asked by a sign that isn't drawn, as in bank.cpp.

#include <string>

#include "game.h"
#include "ut.h"

using namespace game;

#define act_out func_80029510
#define show_held func_80082D70
extern "C" {
recomp_func_t act_out; // (play, 0, action)
recomp_func_t show_held; // (link), what the hands look like
}

namespace {
constexpr int scene_rest = 0x28, sign_bed = 0x5D09;
constexpr int lies = 38, sits_up = 40, stands_up = 41, done = 7;
constexpr uint32_t link_action = 0x448, link_sinks = 0xBC, link_motion_speed = 0x1D4, link_motion_frame = 0x1D0, link_motion_end = 0x1C8, held_action = 0x155, held_item = 0x156;
constexpr uint32_t play_message_mode = 0x103DC;
constexpr uint32_t sign_pushes = 0x180 + 0x12; // of its collider
constexpr float mattress = -94, floor_height = -102;

// The middle, and how far away from the bed there's room to stand. All heads are at the wall.
struct Bed {
    float x, z, room;
    bool right; // head at +x, gets up towards -z
};
constexpr Bed beds[] = { { 94, -293, 44, true }, { 94, -237, 27, true }, { -221, -287, 44, false }, { -221, -334, 27, false } };

enum State { Awake, Asleep, SitsUp, StandsUp } state = Awake;
int bed = 0, frames = 0;
float dark = 0;
Vec last;
bool answered = false;

// The beds are low boxes in the area's collision, Link stepped onto them. Everybody walks through all ten of them now, only
// somebody who sleeps lies on one. Arrows still hit them.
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

void to_state(uint8_t* rdram, const recomp_context* ctx, uint32_t play, State next, int action) {
    state = next;
    frames = 0;
    Call(rdram, ctx).args(at(play), 0, action).run(act_out);
}
} // namespace

bool game::bed_sleeps() { return state != Awake; }

// Before Link does anything
void game::bed_frame(uint8_t* rdram, const recomp_context* ctx, uint32_t play, uint32_t link) {
    bool here = ut::sleep_on && MEM_H(0, at(play + play_scene)) == scene_rest;
    bool in_room = MEM_H(0, at(play + play_scene)) == scene_rest;
    if (in_room) solid_beds(rdram, play, !here || state != Awake || answered);
    if (!here) {
        if (state != Awake) write_real(rdram, link + link_sinks, 0);
        state = Awake;
        dark = 0;
        if (MEM_H(0, at(play + play_scene)) == scene_rest) keep_sign(rdram, ctx, play, sign_bed, false, {}, 0);
        return;
    }
    Vec me = vec(rdram, link + actor_pos);
    if (state == Awake) {
        if (dark > 0) dark = std::max(dark - 0.05f, 0.0f);
        float nearest = 1e9f;
        bool asks = asked(rdram, play);
        for (int i = 0; i < (int)std::size(beds) && !asks; i++) {
            float x = std::max(std::abs(me.x - beds[i].x) - 47, 0.0f), z = std::max(std::abs(me.z - beds[i].z) - 18, 0.0f), far = std::hypot(x, z);
            if (far < nearest) nearest = far, bed = i;
        }
        // near where Link stands, but on the bed
        Vec place{ std::clamp(me.x, beds[bed].x - 35, beds[bed].x + 35), floor_height, beds[bed].z }, to = me - place;
        if (uint32_t sign = keep_sign(rdram, ctx, play, sign_bed, asks || nearest < 45, place, 0)) {
            if (!asks) {
                write_real(rdram, sign + actor_pos, place.x);
                write_real(rdram, sign + actor_pos + 8, place.z);
                MEM_B(sign_pushes, at(sign)) = MEM_BU(sign_pushes, at(sign)) & ~1; // nothing to bump into
                MEM_H(0, at(sign + actor_yaw)) = (int16_t)std::lround(std::atan2(to.x, to.z) * 32768.0f / 3.14159265f);
            }
        }
        if (asks) {
            int choice = chosen(rdram, ctx, play);
            if (choice >= 0) {
                answered = choice == 0;
                end_text(rdram, ctx, play);
            }
            return;
        }
        if (!answered || word(rdram, play + play_message_mode) >> 24 != 0) return;
        answered = false;
        keep_sign(rdram, ctx, play, sign_bed, false, {}, 0);
        if (MEM_B(held_action, at(link)) != 0) { // not with a sword in the hand
            MEM_B(held_action, at(link)) = 0;
            MEM_B(held_item, at(link)) = (int8_t)0xFE;
            Call(rdram, ctx).args(at(link)).run(show_held);
        }
        last = { beds[bed].x, mattress, beds[bed].z };
        for (int i = 0; i < 3; i++) write_real(rdram, link + actor_pos + i * 4, i == 0 ? last.x : i == 1 ? last.y : last.z);
        write_real(rdram, link + link_speed, 0);
        int16_t yaw = beds[bed].right ? (int16_t)0x8000 : 0;
        MEM_H(0, at(link + actor_yaw)) = yaw;
        MEM_H(0, at(link + link_direction)) = yaw;
        solid_beds(rdram, play, true);
        to_state(rdram, ctx, play, Asleep, lies);
        return;
    }

    if (MEM_B(link_action, at(link)) == 0 && frames > 2) { // something else happened
        write_real(rdram, link + link_sinks, 0);
        state = Awake;
        return;
    }
    frames++;
    bool child = word(rdram, save + 4) != 0;
    float sinks = child ? 14.5f : 13.0f; // the bed at Link's house was higher
    if (state == Asleep) {
        if (frames > 45) dark = std::min(dark + 0.04f, 1.0f);
        if (frames == 85) {
            MEM_H(0, at(save_health)) = MEM_H(0, at(save_health_capacity));
            int level = MEM_BU(0, at(save + 0x32));
            if (level > 0) MEM_B(0, at(save + 0x33)) = (int8_t)(std::min(level, 2) * 48);
        }
        if (frames > 105) to_state(rdram, ctx, play, SitsUp, sits_up);
    } else {
        dark = std::max(dark - 0.035f, 0.0f);
        // Link takes a long time to wake up, and there's less room than there was at home
        if (frames > 1) write_real(rdram, link + link_motion_speed, state == SitsUp ? (frames < 40 ? 1.2f : 4.5f) : 1.5f);
        if (state == StandsUp) {
            float part = beds[bed].room / 48.0f;
            for (int i = 0; i < 3; i += 2) {
                float now = i == 0 ? me.x : me.z, before = i == 0 ? last.x : last.z;
                write_real(rdram, link + actor_pos + i * 4, before + (now - before) * part);
            }
            sinks *= std::clamp(1 - frames / 30.0f, 0.0f, 1.0f);
        }
        if (state == SitsUp && frames > 40 && (real(rdram, link + link_motion_frame) >= real(rdram, link + link_motion_end) - 1 || frames > 200)) to_state(rdram, ctx, play, StandsUp, stands_up);
        else if (state == StandsUp && frames > 48) {
            to_state(rdram, ctx, play, Awake, done);
            sinks = 0;
        }
    }
    last = vec(rdram, link + actor_pos);
    write_real(rdram, link + link_sinks, sinks * -100); // in the model's units
}

void game::bed_draw(uint8_t* rdram, uint32_t play) {
    if (dark > 0) draw_veil(rdram, play, (uint32_t)std::lround(dark * 255), 0x183);
}
