// The mod "Gameplay Extras" (assets/gameplay_extras.rtz): perfect dodges. The rest of it is in
// stamina.cpp, bank.cpp, bed.cpp, hearts.cpp, aim.cpp (walking while aiming) and debug.cpp. ut::mods_refresh() puts its options into ut.h.
//
// Perfect dodges: a hop to the side or back is one if an attack reaches the place Link jumped from or is in while the hop
// is new. For a moment enemies then only move in one of three frames, nothing hurts, and a swing goes for the nearest one.

#include <cstdio>
#include <cstdlib>

#include "librecomp/addresses.hpp"

#include "ap.h"
#include "game.h"
#include "ut.h"

using namespace game;

#define load_from_rom func_80001814
#define actor_spawn func_8002D088
#define actor_sound func_8002AAC4
extern "C" {
recomp_func_t load_from_rom; // (to, from, size, file name, line)
recomp_func_t actor_spawn; // (actors, play, id, x, y, z, three angles, params)
recomp_func_t actor_sound; // (actor, sound)
}

uint32_t game::load_object(uint8_t* rdram, const recomp_context* ctx, int id) {
    constexpr uint32_t table = 0x8010CEF8;
    uint32_t from = word(rdram, table + id * 8), size = word(rdram, table + id * 8 + 4) - from;
    void* block = recomp::alloc(rdram, size + 16);
    if (block == nullptr) return 0;
    uint32_t to = 0x80000000u + (((uint32_t)((uint8_t*)block - rdram) + 15) & ~15u);
    constexpr uint32_t memory_size = 0x80000318;
    int32_t known = MEM_W(0, at(memory_size)); // the game doesn't load anything past it
    MEM_W(0, at(memory_size)) = 0x20000000;
    Call(rdram, ctx).args(at(to), at(from), size).stack(0x10, 0).run(load_from_rom);
    MEM_W(0, at(memory_size)) = known;
    return to;
}

uint32_t game::spawn(uint8_t* rdram, const recomp_context* ctx, uint32_t play, int id, Vec pos, int yaw, int params) {
    return (uint32_t)Call(rdram, ctx).args(at(play + play_actors), at(play), id, bits(pos.x)).stack(0x10, bits(pos.y)).stack(0x14, bits(pos.z))
        .stack(0x18, 0).stack(0x1C, (int16_t)yaw).stack(0x20, 0).stack(0x24, params).run(actor_spawn);
}

void game::play_sound(uint8_t* rdram, const recomp_context* ctx, uint32_t actor, int sound) {
    Call(rdram, ctx).args(at(actor), sound).run(actor_sound);
}

// ---- perfect dodges ----

namespace {
constexpr int window = 8, slow_frames = 70; // 20 a second
constexpr uint32_t link_invincible = 0xA7C, link_knocked = 0x8A5, link_hop = 0x853, actor_rises = 0x60, actor_falls = 0x6C;
int hop = 0, slow = 0, lunge = 0;
int safe = 0; // so many frames nothing can hurt him if the dodge was perfect
Vec hop_from;

// How near an attack's shape is to somebody standing there
bool reaches(uint8_t* rdram, uint32_t collider, Vec feet) {
    constexpr float reach = 42, low = -15, high = 75;
    auto near = [&](Vec p, float radius, float height = 0) {
        float x = p.x - feet.x, z = p.z - feet.z, wide = reach + radius;
        return x * x + z * z < wide * wide && p.y + height > feet.y + low && p.y < feet.y + high;
    };
    auto part = [&](uint32_t address) { return Vec{ (float)MEM_H(0, at(address)), (float)MEM_H(2, at(address)), (float)MEM_H(4, at(address)) }; };
    auto between = [&](Vec a, Vec b) { // something long
        for (int i = 0; i <= 8; i++) {
            if (near(a + (b - a) * ((float)i / 8), 0)) return true;
        }
        return false;
    };
    uint32_t count = word(rdram, collider + 0x18), parts = word(rdram, collider + 0x1C);
    switch (MEM_BU(0, at(collider + 0x15))) {
        case 0: // balls
            for (uint32_t i = 0; i < std::min(count, 64u) && parts >= 0x80000000u; i++) {
                uint32_t ball = parts + i * 0x40 + 0x30;
                float radius = MEM_H(6, at(ball));
                Vec middle = part(ball);
                middle.y -= radius;
                if (near(middle, radius, radius * 2)) return true;
            }
            return false;
        case 1: { // a cylinder
            Vec bottom = part(collider + 0x46);
            bottom.y += MEM_H(0, at(collider + 0x44));
            return near(bottom, MEM_H(0, at(collider + 0x40)), MEM_H(0, at(collider + 0x42)));
        }
        case 2: // triangles
            for (uint32_t i = 0; i < std::min(count, 64u) && parts >= 0x80000000u; i++) {
                uint32_t corner = parts + i * 0x5C + 0x28;
                Vec a = vec(rdram, corner), b = vec(rdram, corner + 12), c = vec(rdram, corner + 24);
                if (between(a, b) || between(b, c) || between(c, a)) return true;
            }
            return false;
        default: { // four corners
            Vec a = vec(rdram, collider + 0x40), b = vec(rdram, collider + 0x4C), c = vec(rdram, collider + 0x58), d = vec(rdram, collider + 0x64);
            return between(a, b) || between(c, d) || between(a, c) || between(b, d);
        }
    }
}

template <typename F> void each_enemy(uint8_t* rdram, uint32_t play, F f) {
    for (uint32_t category : { 5, 9 }) { // and bosses
        uint32_t actor = word(rdram, play + play_actors + category * 8 + 0x10);
        for (int i = 0; i < 200 && actor >= 0x80000000u; i++, actor = word(rdram, actor + actor_next)) f(actor);
    }
}
} // namespace

// Until a jump to the side would be back on flat ground, and until a backflip is at its highest
static int safe_frames(uint8_t* rdram, uint32_t link) {
    bool back = MEM_BU(0, at(link + link_hop)) == 2;
    float rises = real(rdram, link + actor_rises), falls = std::min(real(rdram, link + actor_falls), -0.1f), high = 0;
    for (int frames = 1; frames < 40; frames++) {
        rises += falls;
        high += rises;
        if (back ? rises + falls <= 0 : high <= 0) return frames;
    }
    return 40;
}

bool game::dodged() { return slow > 0; }

void game::dodge_starts(uint8_t* rdram, uint32_t link) {
    if (!ut::dodge_on || slow > 0) return;
    hop = window;
    hop_from = vec(rdram, link + actor_pos);
}

void game::dodge_swing(uint8_t* rdram, uint32_t link) {
    if (slow > 0) lunge = 5;
}

// After everything has moved: the attacks of this frame are known, they hit in the next one
static void look_for_attacks(uint8_t* rdram, const recomp_context* ctx, uint32_t play, uint32_t link) {
    constexpr int attacks = 1, by_enemy = 0x10;
    if (hop <= 0) return;
    if (hop == window) safe = safe_frames(rdram, link);
    hop--;
    if (!ut::dodge_on || MEM_H(0, at(save_health)) <= 0) return;
    Vec now = vec(rdram, link + actor_pos);
    int count = std::min((int)MEM_H(0, at(play + play_colliders)), 50);
    for (int i = 0; i < count; i++) {
        uint32_t collider = word(rdram, play + play_colliders + 4 + i * 4);
        if (collider < 0x80000000u || (MEM_BU(0, at(collider + 0x10)) & (attacks | by_enemy)) != (attacks | by_enemy)) continue;
        if (!reaches(rdram, collider, hop_from) && (safe == 0 || !reaches(rdram, collider, now))) continue; // on the ground again it just hits
        hop = 0;
        slow = slow_frames;
        play_sound(rdram, ctx, link, 0x28BE);
        if (getenv("UT_LIMBS") != nullptr) fprintf(stderr, "DODGE perfect, hop %d safe %d\n", MEM_BU(0, at(link + link_hop)), safe);
        return;
    }
}

static void keep_safe(uint8_t* rdram, uint32_t link) {
    static bool kept = false;
    int timer = MEM_B(0, at(link + link_invincible));
    if (safe > 0 && slow > 0) {
        if (timer < safe) MEM_B(0, at(link + link_invincible)) = (int8_t)-(safe + 1);
        MEM_B(0, at(link + link_knocked)) = 0; // a push by an enemy doesn't look at the timer
        kept = true;
    } else if (kept) {
        if (timer < 0) MEM_B(0, at(link + link_invincible)) = 0;
        kept = false;
    }
    if (safe > 0) safe--;
}

static void slow_time(uint8_t* rdram, uint32_t play, uint32_t link) {
    if (slow <= 0) return;
    if (!ut::dodge_on || MEM_H(0, at(save_health)) <= 0 || word(rdram, play + play_frame) < 2) {
        slow = 0;
        return;
    }
    slow--;
    Vec pos = vec(rdram, link + actor_pos), target;
    float nearest = 320;
    int enemies = 0;
    each_enemy(rdram, play, [&](uint32_t enemy) {
        enemies++;
        // one that was just hit has to notice
        if (slow % 3 != 0 && MEM_BU(0, at(enemy + actor_damage)) == 0) MEM_H(0, at(enemy + actor_frozen)) = 1;
        Vec there = vec(rdram, enemy + actor_pos);
        float x = there.x - pos.x, z = there.z - pos.z, distance = std::sqrt(x * x + z * z);
        if (distance < nearest && std::fabs(there.y - pos.y) < 100) nearest = distance, target = there;
    });
    if (enemies == 0) slow = std::min(slow, 5);
    if (lunge > 0) {
        lunge--;
        if (nearest < 320) {
            int yaw = (int)std::lround(std::atan2(target.x - pos.x, target.z - pos.z) * 32768.0f / 3.14159265f);
            MEM_H(0, at(link + actor_yaw)) = (int16_t)yaw;
            MEM_H(0, at(link + link_direction)) = (int16_t)yaw;
            if (nearest > 70) write_real(rdram, link + link_speed, std::min((nearest - 60) * 0.35f, 22.0f));
        }
    }
}

// A color over everything
void game::draw_veil(uint8_t* rdram, uint32_t play, uint32_t color, int name) {
    uint32_t camera = word(rdram, play + play_camera);
    List list(rdram, play, 0x2D0);
    if (camera < 0x80000000u || !list.room(0x200)) return;
    Vec eye = vec(rdram, camera + 0x5C), ahead = normal(vec(rdram, camera + 0x50) - eye), right = normal(cross(ahead, { 0, 1, 0 })), up = cross(right, ahead);
    uint32_t matrix = list.take(64), corners = list.take(64);
    write_matrix(rdram, matrix, { right * 0.02f, up * 0.02f, ahead * -0.02f, eye + ahead * 40 });
    ut::name_matrix(matrix, name, true);
    for (int i = 0; i < 4; i++) {
        uint32_t corner = corners + i * 16;
        MEM_H(0, at(corner)) = i & 1 ? 9000 : -9000;
        MEM_H(2, at(corner)) = i & 2 ? 9000 : -9000;
        MEM_W(4, at(corner)) = 0;
        MEM_W(8, at(corner)) = 0;
        MEM_W(12, at(corner)) = (int32_t)color;
    }
    list.add(0xE7000000, 0);
    list.add(0xE3000A01, 0);
    list.add(0xE200001C, 0x00504240);
    list.add(0xFCFFFFFF, 0xFFFE793C);
    list.add(0xD9000000, 0x00200004);
    list.add(0xDA380003, matrix);
    list.add(0x01004008, corners);
    list.add(0x06000204, 0x00020604);
    list.add(0xE7000000, 0);
    list.done();
}

// ---- hooks ----

// Before Link does anything
extern "C" void ut_extras_update(uint8_t* rdram, const recomp_context* ctx, gpr link, gpr play) {
    if (MEM_BU(actor_category, link) != 2) return;
    pinwheel_frame(rdram, (uint32_t)play, (uint32_t)link);
    keep_safe(rdram, (uint32_t)link);
    slow_time(rdram, (uint32_t)play, (uint32_t)link);
    bank_frame(rdram, ctx, (uint32_t)play, (uint32_t)link);
    bed_frame(rdram, ctx, (uint32_t)play, (uint32_t)link);
    hearts_frame(rdram, ctx, (uint32_t)play, (uint32_t)link);
}

// After an actor was drawn, behind Link everything of ours is
extern "C" void ut_extras_draw(uint8_t* rdram, const recomp_context* ctx, uint32_t play, uint32_t actor) {
    if (word(rdram, play + play_link) != actor) return;
    visor_draw(rdram, play);
    pinwheel_draw(rdram, ctx, play, actor);
    bank_draw(rdram, ctx, play);
    shark_draw(rdram, ctx, play);
    look_for_attacks(rdram, ctx, play, actor);
    bed_draw(rdram, play);
    hearts_draw(rdram, ctx, play, actor);
}
