// People from the game's own files that Ultimate Trial doesn't show, for the mod "Gameplay Extras": how they are drawn, and
// the man from the market with the sack on his back, who stands behind the crates in Laina's shop. He lends money, see bank.cpp.

#include <algorithm>

#include "game.h"
#include "ut.h"

using namespace game;

#define set_up_solid func_8008796C
#define find_floor func_8003E30C
extern "C" recomp_func_t set_up_solid; // (graphics context), light and fog for the solid things

namespace {
constexpr int limbs = 15, limb_chest = 7, limb_head = 14;

uint32_t in(uint32_t object, uint32_t address) { return object + (address & 0xFFFFFF); }

Matrix turned(int x, int y, int z) { // around x first, then y, then z
    auto sc = [](int a, float& s, float& c) { s = std::sin((float)a * 3.14159265f / 32768.0f), c = std::cos((float)a * 3.14159265f / 32768.0f); };
    float sx, cx, sy, cy, sz, cz;
    sc(x, sx, cx), sc(y, sy, cy), sc(z, sz, cz);
    Matrix a{ { 1, 0, 0 }, { 0, cx, sx }, { 0, -sx, cx }, {} }, b{ { cy, 0, -sy }, { 0, 1, 0 }, { sy, 0, cy }, {} }, c{ { cz, sz, 0 }, { -sz, cz, 0 }, { 0, 0, 1 }, {} };
    return c * b * a;
}

uint32_t entry_of(uint8_t* rdram, const Person& p, int limb) {
    return in(p.body, word(rdram, in(p.body, word(rdram, p.body + p.skeleton)) + limb * 4));
}

void pose(uint8_t* rdram, const Person& p, int frame, int limb, const Matrix& parent, Matrix* out) {
    uint32_t motion = p.moves + p.motion, numbers = in(p.moves, word(rdram, motion + 4)), which = in(p.moves, word(rdram, motion + 8));
    int still = MEM_HU(0, at(motion + 12)); // numbers from there on have one for each frame
    auto number = [&](int i) {
        int n = MEM_HU(0, at(which + i * 2));
        return (int)MEM_H(0, at(numbers + (n >= still ? n + frame : n) * 2));
    };
    uint32_t entry = entry_of(rdram, p, limb);
    Matrix m = turned(number(3 + limb * 3), number(4 + limb * 3), number(5 + limb * 3));
    m.move = limb == 0 ? Vec{ (float)number(0), (float)number(1), (float)number(2) }
                       : Vec{ (float)MEM_H(0, at(entry)), (float)MEM_H(2, at(entry)), (float)MEM_H(4, at(entry)) };
    out[limb] = parent * m;
    int child = MEM_BU(6, at(entry)), next = MEM_BU(7, at(entry));
    if (child < limbs) pose(rdram, p, frame, child, out[limb], out);
    if (next < limbs) pose(rdram, p, frame, next, parent, out);
}
} // namespace

void game::draw_person(uint8_t* rdram, const recomp_context* ctx, uint32_t play, Person& p, bool here, Vec place, int yaw, int step) {
    bool appears = !p.shown;
    p.shown = false;
    if (!here) return;
    if (p.body == 0) p.body = load_object(rdram, ctx, p.object);
    if (p.moves == 0) p.moves = p.motions == p.object ? p.body : load_object(rdram, ctx, p.motions);
    if (p.body == 0 || p.moves == 0) return;
    Call(rdram, ctx).args(at(word(rdram, play))).run(set_up_solid);
    List list(rdram, play, 0x2C0);
    if (!list.room(0x2000)) return;

    Matrix poses[limbs];
    Vec ahead = facing(yaw), side = cross({ 0, 1, 0 }, ahead);
    pose(rdram, p, step % std::max((int)MEM_H(0, at(p.moves + p.motion)), 1), 0, { side * 0.01f, { 0, 0.01f, 0 }, ahead * 0.01f, place }, poses);
    uint32_t matrices = list.take(limbs * 64), first = list.take(16), second = list.take(16);
    for (int i = 0; i < limbs; i++) {
        write_matrix(rdram, matrices + i * 64, poses[i]);
        ut::name_matrix(matrices + i * 64, p.name + i, appears);
    }
    auto color = [&](uint32_t to, uint32_t value) {
        MEM_W(0, at(to)) = (int32_t)0xFB000000;
        MEM_W(4, at(to)) = (int32_t)value;
        MEM_W(8, at(to)) = (int32_t)0xDF000000;
        MEM_W(12, at(to)) = 0;
    };
    color(first, p.first_color);
    color(second, p.second_color);
    list.high_memory(true);
    list.add(0xDB060018, p.body);
    list.add(0xDB060020, first);
    list.add(0xDB060024, second);
    if (p.eyes != 0) list.add(0xDB060028, p.body + p.eyes);
    list.add(0xDB060034, matrices);
    for (int i = 0; i < limbs; i++) {
        uint32_t drawn = word(rdram, entry_of(rdram, p, i) + 8);
        if (i == limb_head && p.head != 0) drawn = 0x06000000 + p.head;
        if (drawn == 0) continue;
        list.add(0xDA380003, matrices + i * 64);
        list.add(0xDE000000, drawn);
        if (i == limb_chest && p.sack != 0) list.add(0xDE000000, 0x06000000 + p.sack);
    }
    list.add(0xE7000000, 0);
    list.high_memory(false);
    list.done();
    p.shown = true;
}

// ---- the man with the sack ----

namespace {
constexpr int scene_shop = 0x1D, looks = 0x4000; // out from between the crates
constexpr Vec place{ -237, 2, -541 };
int step = 0, yaw = looks;
} // namespace

Vec game::shark_place() { return place; }

// He turns to Link when they come near
void game::shark_stand(Vec link) {
    step++;
    Vec person = link - place;
    bool near = std::sqrt(person.x * person.x + person.z * person.z) < 190;
    int to = near ? (int)std::lround(std::atan2(person.x, person.z) * 32768.0f / 3.14159265f) : looks;
    yaw = (int16_t)(yaw + std::clamp((int)(int16_t)(to - yaw), -0x600, 0x600));
}

void game::shark_draw(uint8_t* rdram, const recomp_context* ctx, uint32_t play) {
    constexpr uint32_t thinks = 0x4DE0;
    static Person man{ 0x111, 0xF0, 0xC5, thinks, 0x1A0, 0xFFFFFF00, 0x3737FF00, 0x52E0, 0, 0x5BC8 };
    draw_person(rdram, ctx, play, man, ut::loans_on && MEM_H(0, at(play + play_scene)) == scene_shop, place, yaw, step / 2);
}
