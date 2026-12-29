// Stamina, an option of the mod "Gameplay Extras" (assets/gameplay_extras.rtz).
//
// It goes by Dark Souls' rules: swings, rolls, jumps, sprinting and hits on the shield cost some, it comes back quickly
// after a short break and more slowly behind the shield. With any left everything can be done, without none of it. Sprinting
// is new, it's holding A while running. It's shown as a green wheel next to Link that goes away when it's full.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "recomp.h"
#include "librecomp/addresses.hpp"

#include "game.h"
#include "link_model.h"
#include "ut.h"

namespace {
constexpr uint32_t play_camera = 0x790, play_link = 0x1C40, input_held = 0x14, input_pressed = 0x20;
constexpr uint32_t link_id = 0x2, link_pos = 0x24, link_ground = 0x88, link_action_held = 0x154, link_flags = 0x680, link_first_person = 0x6B1, link_speed = 0x83C;
constexpr uint32_t camera_at = 0x50, camera_eye = 0x5C;
constexpr uint32_t save_health = 0x80149DC0;
constexpr uint32_t flag_shield = 0x400000, flag_swims = 0x8000000, flag_carries = 0x800, flag_rides = 0x800000, flag_targets = 0x30000;
constexpr int button_a = 0x8000, button_r = 0x10;

constexpr float full = 100, lowest = -20;
constexpr float per_frame = 2.2f, behind_shield = 0.35f; // 20 frames a second
constexpr int rest = 11; // frames before it comes back
constexpr float cost_swing = 17, cost_heavy = 28, cost_jump_attack = 27, cost_spin = 30, cost_roll = 20, cost_hop = 16, cost_jump = 9, cost_hit = 24,
                cost_sprint = 0.75f, sprint_speed = 1.35f;

struct {
    float now = full, shown = full; // shown: what was just used up goes away more slowly
    int waits = 0, held = 0, rolls = 0;
    bool empty = false, sprints = false;
    float alpha = 0;
} stamina;

gpr at(uint32_t address) { return (gpr)(int32_t)address; }
float real(uint8_t* rdram, uint32_t address) {
    uint32_t bits = (uint32_t)MEM_W(0, at(address));
    float value;
    memcpy(&value, &bits, 4);
    return value;
}

void use(float cost) {
    if (!ut::stamina_on) return;
    stamina.now = std::max(stamina.now - cost, lowest);
    stamina.waits = rest;
    if (stamina.now <= 0) stamina.empty = true;
    if (getenv("UT_LIMBS") != nullptr) fprintf(stderr, "STAMINA -%.1f = %.1f\n", cost, stamina.now);
}
bool is_link(uint8_t* rdram, gpr actor) { return MEM_BU(link_id, actor) == 2; }

struct Vec {
    float x, y, z;
};
Vec cross(Vec a, Vec b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
Vec normal(Vec a) {
    float length = std::max(std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z), 0.0001f);
    return { a.x / length, a.y / length, a.z / length };
}
} // namespace

// True if there's nothing left for a swing, a roll or a jump to the side
extern "C" int ut_stamina_empty(uint8_t* rdram, gpr link) { return ut::stamina_on && stamina.empty && is_link(rdram, link); }

// What's done, by the number of the attack
extern "C" void ut_stamina_swing(uint8_t* rdram, gpr link, int attack) {
    if (!is_link(rdram, link)) return;
    game::dodge_swing(rdram, (uint32_t)link);
    if (game::dodged()) return; // free
    int held = MEM_B(link_action_held + 1, link);
    if (attack == 0x12 || attack == 0x13) return; // landing, it was paid for when jumping
    if (attack == 0x10 || attack == 0x11) use(cost_jump_attack);
    else if (attack >= 0x14 && attack <= 0x17) use(cost_heavy); // the hammer
    else if (attack >= 0x18) use(cost_spin);
    else use(held == 5 ? cost_heavy : cost_swing);
}
extern "C" void ut_stamina_roll(uint8_t* rdram, gpr link) {
    if (!is_link(rdram, link)) return;
    use(cost_roll);
    stamina.rolls = 14; // no sprinting yet
}
extern "C" void ut_stamina_hop(uint8_t* rdram, gpr link) {
    if (!is_link(rdram, link)) return;
    use(cost_hop);
    game::dodge_starts(rdram, (uint32_t)link);
}
extern "C" void ut_stamina_jump(uint8_t* rdram, gpr link, uint32_t sound) {
    if (is_link(rdram, link) && (sound & 0xFFFF) == 0x6805) use(cost_jump);
}
extern "C" void ut_stamina_hit(uint8_t* rdram, gpr link) {
    if (is_link(rdram, link)) use(cost_hit);
}

// Before Link does anything
extern "C" void ut_stamina_update(uint8_t* rdram, gpr link, gpr play) {
    if (!is_link(rdram, link)) return;
    if (!ut::stamina_on) {
        stamina = {};
        return;
    }
    uint32_t flags = (uint32_t)MEM_W(link_flags, link);
    bool ground = MEM_HU(link_ground, link) & 1, holds = MEM_HU(input_held, play) & button_a;
    float speed = std::fabs(real(rdram, (uint32_t)link + link_speed));
    if (MEM_H(0, at(save_health)) <= 0) stamina.now = full, stamina.empty = false;

    stamina.held = holds ? stamina.held + 1 : 0;
    if (stamina.rolls > 0) stamina.rolls--;
    stamina.sprints = stamina.held > 6 && stamina.rolls == 0 && ground && speed > 3.5f && !stamina.empty && MEM_BU(link_first_person, link) == 0 &&
                      (flags & (flag_shield | flag_swims | flag_carries | flag_rides | flag_targets)) == 0;
    if (stamina.sprints) {
        stamina.now -= cost_sprint;
        stamina.waits = rest;
        if (stamina.now <= 0) stamina.empty = true, stamina.held = -1000; // has to be pressed again
    } else if (!holds && stamina.held < 0) {
        stamina.held = 0;
    }
    if (stamina.waits > 0) stamina.waits--;
    else stamina.now = std::min(stamina.now + per_frame * (flags & flag_shield ? behind_shield : 1.0f), full);
    if (stamina.now > 0) stamina.empty = stamina.empty && stamina.now < 12; // a short breather
    stamina.shown = std::max(stamina.now, stamina.shown - 2.5f);
    stamina.alpha = std::clamp(stamina.alpha + (stamina.now < full ? 0.34f : -0.12f), 0.0f, 1.0f);

    // too tired to hold up the shield
    if (stamina.empty) {
        MEM_H(input_held, play) &= ~button_r;
        MEM_H(input_pressed, play) &= ~button_r;
    }
}

// How much faster than usual Link may run
extern "C" float ut_run_speed(uint8_t* rdram, gpr link) {
    if (!is_link(rdram, link)) return 1;
    return (ut::stamina_on && stamina.sprints ? sprint_speed : 1.0f) * game::pinwheel_speed(rdram, (uint32_t)link);
}

// After an actor was drawn, behind Link the wheel is
extern "C" void ut_stamina_draw(uint8_t* rdram, uint32_t play, uint32_t actor) {
    static float last_alpha = 0;
    if (!ut::stamina_on || (uint32_t)MEM_W(0, at(play + play_link)) != actor) return;
    float alpha = stamina.alpha;
    bool appears = last_alpha <= 0;
    last_alpha = alpha;
    uint32_t camera = MEM_W(0, at(play + play_camera));
    if (alpha <= 0 || camera < 0x80000000u) return;

    game::List shared(rdram, play, 0x2D0);
    if (!shared.room(0x200)) return;
    // The wheel has too many corners for the game's list, it's in memory of its own. The last ones may still be drawn.
    constexpr uint32_t own_size = 0x4000, own_count = 4;
    static uint32_t own = 0, turn = 0;
    if (own == 0) {
        void* block = recomp::alloc(rdram, own_size * own_count + 16);
        if (block == nullptr) return;
        own = 0x80000000u + (((uint32_t)((uint8_t*)block - rdram) + 15) & ~15u);
    }
    uint32_t list = own + turn++ % own_count * own_size, end = list + own_size, start = list;
    auto vec = [&](uint32_t from) { return Vec{ real(rdram, from), real(rdram, from + 4), real(rdram, from + 8) }; };
    Vec eye = vec(camera + camera_eye), look = vec(camera + camera_at), link = vec(actor + link_pos);
    Vec ahead = normal({ look.x - eye.x, look.y - eye.y, look.z - eye.z });
    Vec right = normal(cross(ahead, { 0, 1, 0 })), up = cross(right, ahead);
    Vec place{ link.x + right.x * 24, link.y + 52, link.z + right.z * 24 };
    float size = 0.01f;
    if (MEM_BU(0, at(actor + link_first_person)) != 0) { // nobody to be next to
        for (float Vec::*i : { &Vec::x, &Vec::y, &Vec::z }) place.*i = eye.*i + ahead.*i * 100 + right.*i * 32 + up.*i * 8;
    }

    uint32_t matrix = shared.take(64), bottom = end;
    float rows[4][4] = { { right.x * size, right.y * size, right.z * size, 0 }, { up.x * size, up.y * size, up.z * size, 0 },
                         { -ahead.x * size, -ahead.y * size, -ahead.z * size, 0 }, { place.x, place.y, place.z, 1 } };
    for (int i = 0; i < 16; i++) {
        int32_t fixed = (int32_t)std::lround(rows[i / 4][i % 4] * 65536.0f);
        MEM_H(0, at(matrix + i * 2)) = (int16_t)(fixed >> 16);
        MEM_H(32, at(matrix + i * 2)) = (int16_t)fixed;
    }
    ut::name_matrix(matrix, 0x180, appears);

    auto command = [&](uint32_t w0, uint32_t w1) {
        MEM_W(0, at(list)) = (int32_t)w0;
        MEM_W(4, at(list)) = (int32_t)w1;
        list += 8;
    };
    // Part of a ring, clockwise from the top
    auto ring = [&](float inner, float outer, float from, float to, uint32_t color, float strength) {
        if (to - from < 0.002f) return;
        color = (color & ~255u) | (uint32_t)std::lround(strength * alpha * 255);
        int steps = std::max((int)std::ceil((to - from) * 48), 1);
        for (int first = 0; first < steps; first += 14) {
            int count = std::min(steps - first, 14);
            bottom -= (count + 1) * 32;
            for (int i = 0; i <= count; i++) {
                float angle = (from + (to - from) * (float)(first + i) / (float)steps) * 6.2831853f;
                for (int side = 0; side < 2; side++) {
                    uint32_t vertex = bottom + i * 32 + side * 16;
                    float radius = side ? outer : inner;
                    MEM_H(0, at(vertex)) = (int16_t)std::lround(std::sin(angle) * radius);
                    MEM_H(2, at(vertex)) = (int16_t)std::lround(std::cos(angle) * radius);
                    MEM_W(4, at(vertex)) = 0;
                    MEM_W(8, at(vertex)) = 0;
                    MEM_W(12, at(vertex)) = (int32_t)color;
                }
            }
            int vertices = (count + 1) * 2;
            command(0x01000000 | vertices << 12 | vertices << 1, bottom);
            for (int i = 0; i < count; i++) {
                int a = i * 4; // vertex numbers times two
                command(0x06000000 | a << 16 | (a + 2) << 8 | (a + 4), (uint32_t)((a + 2) << 16 | (a + 6) << 8 | (a + 4)));
            }
        }
    };
    command(0xE7000000, 0);
    command(0xE3000A01, 0); // one cycle
    command(0xE200001C, 0x00504240); // see-through, over everything
    command(0xFCFFFFFF, 0xFFFE793C); // only the corners' colors
    command(0xD9000000, 0x00200004);
    command(0xDA380003, matrix);
    float part = std::clamp(stamina.now / full, 0.0f, 1.0f), used = std::clamp(stamina.shown / full, part, 1.0f);
    ring(430, 870, 0, 1, 0x10181000, 0.55f);
    ring(490, 810, part, used, 0xF0503000, 0.9f);
    ring(490, 810, 0, part, stamina.empty ? 0xE8302800 : 0x58D83000, 1.0f);
    ring(650, 760, 0, part, stamina.empty ? 0xFF806000 : 0xB8FF7000, 0.75f);
    command(0xE7000000, 0);
    command(0xDF000000, 0);
    shared.high_memory(true);
    shared.add(0xDE000000, start);
    shared.high_memory(false);
    shared.done();
}
