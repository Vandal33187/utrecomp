#pragma once

// The game's memory and functions, for the hooks of the gameplay mods

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "recomp.h"

namespace game {
constexpr uint32_t save = 0x80149D90;
constexpr uint32_t save_health_capacity = save + 0x2E, save_health = save + 0x30, save_rupees = save + 0x34, save_ammo = save + 0x78,
                   save_scenes = save + 0x9C, save_new_rupees = save + 0xABA; // these are counted into the wallet one by one
constexpr uint32_t play_input_held = 0x14, play_input_pressed = 0x20, play_frame = 0x9C, play_scene = 0xA4, play_camera = 0x790, play_actors = 0x1C20,
                   play_link = 0x1C40, play_colliders = 0x11E8C;
constexpr uint32_t actor_id = 0, actor_category = 2, actor_params = 0x1C, actor_pos = 0x24, actor_damage = 0xB0, actor_yaw = 0xB6, actor_frozen = 0x110,
                   actor_next = 0x124;
constexpr uint32_t link_first_person = 0x6B1, link_speed = 0x83C, link_direction = 0x840, link_parts = 0x90C; // positions of the body's parts

inline gpr at(uint32_t address) { return (gpr)(int32_t)address; }
inline uint32_t word(uint8_t* rdram, uint32_t address) { return (uint32_t)MEM_W(0, at(address)); }
inline float real(uint8_t* rdram, uint32_t address) {
    uint32_t bits = word(rdram, address);
    float value;
    memcpy(&value, &bits, 4);
    return value;
}
inline int32_t bits(float value) {
    int32_t out;
    memcpy(&out, &value, 4);
    return out;
}
inline void write_real(uint8_t* rdram, uint32_t address, float value) { MEM_W(0, at(address)) = bits(value); }

struct Vec {
    float x = 0, y = 0, z = 0;
    Vec operator+(Vec b) const { return { x + b.x, y + b.y, z + b.z }; }
    Vec operator-(Vec b) const { return { x - b.x, y - b.y, z - b.z }; }
    Vec operator*(float s) const { return { x * s, y * s, z * s }; }
};
inline Vec vec(uint8_t* rdram, uint32_t address) { return { real(rdram, address), real(rdram, address + 4), real(rdram, address + 8) }; }
inline float dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec cross(Vec a, Vec b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
inline Vec normal(Vec a) { return a * (1.0f / std::max(std::sqrt(dot(a, a)), 0.0001f)); }
inline Vec facing(int yaw) {
    float angle = (float)yaw * 3.14159265f / 32768.0f;
    return { std::sin(angle), 0, std::cos(angle) };
}

struct Matrix {
    Vec x{ 1, 0, 0 }, y{ 0, 1, 0 }, z{ 0, 0, 1 }, move; // where the axes go
    Vec turn(Vec v) const { return x * v.x + y * v.y + z * v.z; }
    Matrix operator*(const Matrix& b) const { return { turn(b.x), turn(b.y), turn(b.z), turn(b.move) + move }; }
};
inline void write_matrix(uint8_t* rdram, uint32_t to, const Matrix& m) {
    const float rows[4][4] = { { m.x.x, m.x.y, m.x.z, 0 }, { m.y.x, m.y.y, m.y.z, 0 }, { m.z.x, m.z.y, m.z.z, 0 }, { m.move.x, m.move.y, m.move.z, 1 } };
    for (int i = 0; i < 16; i++) {
        int32_t fixed = (int32_t)std::lround(rows[i / 4][i % 4] * 65536.0f);
        MEM_H(0, at(to + i * 2)) = (int16_t)(fixed >> 16);
        MEM_H(32, at(to + i * 2)) = (int16_t)fixed;
    }
}

struct Call { // of a game function, from a hook
    uint8_t* rdram;
    recomp_context c;
    Call(uint8_t* rdram, const recomp_context* ctx) : rdram(rdram), c(*ctx) { c.r29 = ADD32(c.r29, -0x80); }
    Call& args(gpr a0 = 0, gpr a1 = 0, gpr a2 = 0, gpr a3 = 0) {
        c.r4 = a0, c.r5 = a1, c.r6 = a2, c.r7 = a3;
        return *this;
    }
    Call& stack(int offset, int32_t value) {
        MEM_W(offset, c.r29) = value;
        return *this;
    }
    gpr run(recomp_func_t* f) {
        f(rdram, &c);
        return c.r2;
    }
};

// One of the game's display lists. Data goes to the end of its memory.
struct List {
    uint8_t* rdram;
    uint32_t start, now, end;
    // offset: 0x2C0 for solid things, 0x2D0 for see-through ones
    List(uint8_t* rdram, uint32_t play, uint32_t offset) : rdram(rdram), start(word(rdram, play) + offset) {
        now = word(rdram, start);
        end = word(rdram, start + 4);
    }
    bool room(uint32_t size) const { return end > now && end - now >= size; }
    uint32_t take(uint32_t size) { return end = (end - size) & ~15u; }
    void add(uint32_t w0, uint32_t w1) {
        MEM_W(0, at(now)) = (int32_t)w0;
        MEM_W(4, at(now)) = (int32_t)w1;
        now += 8;
    }
    void high_memory(bool on) { // addresses above the N64's 8 MB, an extension of the renderer
        if (on) add(0xE0525464, 0x10000064);
        add(0x6400002C, on);
        if (!on) add(0xE0525464, 0x20000000);
    }
    void done() {
        MEM_W(0, at(start)) = (int32_t)now;
        MEM_W(4, at(start)) = (int32_t)end;
    }
};

// extras.cpp
uint32_t load_object(uint8_t* rdram, const recomp_context* ctx, int id); // from the ROM into memory of its own, 0 if there's none
uint32_t spawn(uint8_t* rdram, const recomp_context* ctx, uint32_t play, int id, Vec pos, int yaw, int params);
void play_sound(uint8_t* rdram, const recomp_context* ctx, uint32_t actor, int sound);
bool dodged(); // after a perfect dodge, while everybody else is slow
void dodge_starts(uint8_t* rdram, uint32_t link);
void dodge_swing(uint8_t* rdram, uint32_t link);
// people.cpp
struct Person { // somebody with 15 limbs from the game's files
    int object;
    uint32_t skeleton;
    int motions; // the object with them
    uint32_t motion;
    int name; // of the matrices
    uint32_t first_color, second_color; // of the clothes
    uint32_t head = 0, eyes = 0, sack = 0; // if it's another head than the skeleton's, its eyes, and what's on the back
    uint32_t body = 0, moves = 0; // where they were loaded to
    bool shown = false;
};
void draw_person(uint8_t* rdram, const recomp_context* ctx, uint32_t play, Person& person, bool here, Vec place, int yaw, int step);
Vec shark_place();
void shark_stand(Vec link);
void shark_draw(uint8_t* rdram, const recomp_context* ctx, uint32_t play);
// visor.cpp
void visor_draw(uint8_t* rdram, uint32_t play);
// darkness.cpp
float brightness(uint8_t* rdram, uint32_t play, Vec place); // of the area, 0 to 1, less than 0 if it is not known
// bed.cpp
void bed_frame(uint8_t* rdram, const recomp_context* ctx, uint32_t play, uint32_t link);
void bed_draw(uint8_t* rdram, uint32_t play);
bool bed_sleeps();
void draw_veil(uint8_t* rdram, uint32_t play, uint32_t color, int name); // extras.cpp, over everything
// hearts.cpp
void hearts_frame(uint8_t* rdram, const recomp_context* ctx, uint32_t play, uint32_t link);
void hearts_draw(uint8_t* rdram, const recomp_context* ctx, uint32_t play, uint32_t link);
void hearts_text(uint8_t* rdram, uint32_t play, int id); // of the bean seller
bool hearts_shown(); // one is being lost
// bank.cpp
uint32_t find_sign(uint8_t* rdram, uint32_t play, int params);
uint32_t keep_sign(uint8_t* rdram, const recomp_context* ctx, uint32_t play, int params, bool wanted, Vec where, int facing_to); // isn't drawn
bool asked(uint8_t* rdram, uint32_t play); // our text is there
int chosen(uint8_t* rdram, const recomp_context* ctx, uint32_t play); // -1 without an answer yet
void end_text(uint8_t* rdram, const recomp_context* ctx, uint32_t play);
void bank_frame(uint8_t* rdram, const recomp_context* ctx, uint32_t play, uint32_t link);
void bank_draw(uint8_t* rdram, const recomp_context* ctx, uint32_t play);
// pinwheel.cpp
void pinwheel_frame(uint8_t* rdram, uint32_t play, uint32_t link);
float pinwheel_speed(uint8_t* rdram, uint32_t link); // how much faster than usual
void pinwheel_draw(uint8_t* rdram, const recomp_context* ctx, uint32_t play, uint32_t link);
} // namespace game
