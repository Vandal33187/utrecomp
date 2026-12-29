// What the settings menu turns on inside the game: the right stick camera, separate volumes and autosave. The hooks are at
// the end of tools/recomp/ut.toml.

#include <vector>
#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>
#include <numbers>

#include "recomp.h"
#include "recomp_ui.h"
#include "ultramodern/renderer_context.hpp"

#include "ap.h"
#include "hitch.h"
#include "mods.h"
#include "settings.h"
#include "ut.h"

void ut_debug_frame(uint8_t* rdram, recomp_context* ctx, uint32_t play); // debug.cpp

extern "C" void func_80041558(uint8_t* rdram, recomp_context* ctx); // Camera_BGCheckInfo(camera, from, to): the place, the wall's normal...
extern "C" void func_800AF190(uint8_t* rdram, recomp_context* ctx); // Play_SaveSceneFlags(play)
extern "C" void func_8009A740(uint8_t* rdram, recomp_context* ctx); // Sram_WriteSave(sram)

namespace {
constexpr uint32_t save = 0x80149D90;
constexpr uint32_t save_saved_scene = save + 0x54;
constexpr uint32_t save_health = save + 0x30;
constexpr uint32_t save_file = save + 0xA44;
constexpr uint32_t save_game_mode = save + 0xA4C;
constexpr uint32_t save_cutscene = save + 0x8;
constexpr uint32_t save_magic_state = save + 0xADE;
constexpr uint32_t save_next_cutscene = save + 0xB00;

constexpr uint32_t play_scene = 0xA4;
constexpr uint32_t play_cutscene = 0x1D68;
constexpr uint32_t play_sram = 0x1F74;
constexpr uint32_t play_game_over = 0x10A48;
constexpr uint32_t play_transition = 0x1244B;
constexpr uint32_t play_paused = 0x1093C, play_paused_debug = 0x1093E;
constexpr uint32_t play_transition_trigger = 0x11E41;
constexpr uint32_t play_shooting_gallery = 0x11E88; // more than 1 during the minigame, which has its own item on B
constexpr uint32_t play_player = 0x1C40, player_no_pause = 0xA9C;

gpr at(uint32_t address) { return (gpr)(int32_t)address; }
uint32_t word(uint8_t* rdram, uint32_t address) { return (uint32_t)MEM_W(0, at(address)); }
int half(uint8_t* rdram, uint32_t address) { return MEM_H(0, at(address)); }
int byte(uint8_t* rdram, uint32_t address) { return MEM_BU(0, at(address)); }

struct Vec3 { float x, y, z; };
Vec3 read(uint8_t* rdram, uint32_t address) {
    float f[3];
    for (int i = 0; i < 3; i++) {
        uint32_t w = word(rdram, address + i * 4);
        memcpy(&f[i], &w, 4);
    }
    return { f[0], f[1], f[2] };
}
void write(uint8_t* rdram, uint32_t address, Vec3 v) {
    float f[3] = { v.x, v.y, v.z };
    for (int i = 0; i < 3; i++) {
        uint32_t w;
        memcpy(&w, &f[i], 4);
        MEM_W(0, at(address + i * 4)) = (int32_t)w;
    }
}

// ---- right stick camera ----

constexpr uint32_t camera_at = 0x50, camera_eye = 0x5C, camera_eye_next = 0x74, camera_play = 0x8C;
constexpr uint32_t camera_status = 0x140, camera_setting = 0x142, camera_mode = 0x144, camera_id = 0x164;
constexpr uint32_t camera_settings = 0x80102A6C; // { flags, modes }, modes are { function, ... }

std::atomic<float> stick_x = 0, stick_y = 0;

struct { bool active = false; float yaw = 0, pitch = 0; } camera;

// The camera follows Link with nothing special going on
bool can_turn(uint8_t* rdram, uint32_t cam) {
    uint32_t play = word(rdram, cam + camera_play);
    if (half(rdram, cam + camera_status) != 7 || half(rdram, cam + camera_id) != 0 || byte(rdram, play + play_cutscene) != 0 ||
        word(rdram, save_game_mode) != 0) {
        return false;
    }
    switch (half(rdram, cam + camera_mode)) {
        case 0x0: case 0x5: case 0xD: case 0xE: case 0x10: case 0x11: case 0x12: case 0x13:
            break; // normal, climbing, jumping, hanging, falling, charging, standing still, pushing
        default: return false;
    }
    // 2 is the usual camera and 24 the one under water. Rooms with a fixed view have another for their normal mode
    uint32_t modes = word(rdram, camera_settings + half(rdram, cam + camera_setting) * 8 + 4);
    int function = half(rdram, modes);
    return function == 2 || function == 24;
}

// The ladder in the stronghold ends in a stone box that's barely deeper than Link. The game takes the camera in there with him,
// where it ends up in his head and then behind the stones. Here it goes on up with him outside, as far away as before.
constexpr float shaft_bottom = -264.0f, shaft_front = -2827.0f;
bool stay_out_of_shaft(uint8_t* rdram, uint32_t cam) {
    static Vec3 offset; // from Link to the eye before he went in
    static bool known = false;
    uint32_t play = word(rdram, cam + camera_play), player = word(rdram, play + play_player);
    if (half(rdram, play + play_scene) != 0xB || player == 0) {
        known = false;
        return false;
    }
    Vec3 link = read(rdram, player + 0x24), center = read(rdram, cam + camera_at), eye = read(rdram, cam + camera_eye);
    bool on_ladder = link.x > 3600 && link.x < 3685 && link.z > -2745 && link.z < -2600 && link.y > -340 && link.y < -100;
    if (!on_ladder || center.y <= shaft_bottom) {
        offset = { eye.x - center.x, eye.y - center.y, eye.z - center.z };
        known = link.x > 3500 && link.x < 3785 && std::hypot(offset.x, offset.z) > 100;
        return false;
    }
    if (!known) offset = { 0, -31, -213 };
    offset.y *= 0.8f; // the game's gets level with him there as well
    eye = { center.x + offset.x, center.y + offset.y, center.z + offset.z };
    write(rdram, cam + camera_eye, eye);
    write(rdram, cam + camera_eye_next, eye);
    return true;
}

// The game stops the eye one unit in front of a wall. Pictures, reliefs and beams stick out farther than that and have no
// collision, so the camera got inside of them. This keeps it as far from walls as The Missing Link's camera.
struct Seen { bool blocked; Vec3 place, normal; }; // what the game's check found, the place is one unit in front of it
template <typename Check>
Vec3 keep_clear(Vec3 from, Vec3 eye, float yaw, Check check) {
    constexpr float clearance = 20, glance = 0.35f, closest = 24;
    auto along = [](Vec3 a, Vec3 dir, float by) { return Vec3{ a.x + dir.x * by, a.y + dir.y * by, a.z + dir.z * by }; };
    auto dot = [](Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; };
    struct Wall { float reach, facing; Vec3 normal; }; // how far it is, how much it faces us
    auto wall = [&](Vec3 from, Vec3 dir, float far, Wall& out) {
        Seen seen = check(from, along(from, dir, far));
        if (!seen.blocked || seen.normal.y > 0.5f) return false; // the ground may be close
        Vec3 there = along(seen.place, seen.normal, -1);
        out = { dot({ there.x - from.x, there.y - from.y, there.z - from.z }, dir), -dot(seen.normal, dir), seen.normal };
        return out.facing > 0;
    };
    Vec3 dir = { eye.x - from.x, eye.y - from.y, eye.z - from.z };
    float length = std::hypot(dir.x, dir.y, dir.z);
    if (length < 1) return eye;
    dir = { dir.x / length, dir.y / length, dir.z / length };
    Wall behind;
    if (wall(from, dir, length + clearance, behind)) {
        float allowed = std::min(length, behind.reach - clearance / std::max(behind.facing, glance));
        eye = along(from, dir, std::max(allowed, std::min(closest, behind.reach - 2)));
    }
    // the walls beside it, which the line from Link doesn't touch
    Vec3 pushed = eye;
    bool moved = false;
    for (float side : { 1.0f, -1.0f }) {
        Wall beside;
        if (wall(pushed, { side * std::cos(yaw), 0, side * -std::sin(yaw) }, clearance, beside)) {
            pushed = along(pushed, beside.normal, std::max(clearance - beside.reach, 0.0f) * beside.facing);
            moved = true;
        }
    }
    if (moved) { // never through something else
        if (!check(from, pushed).blocked) eye = pushed;
    }
    return eye;
}
} // namespace

void ut::set_camera_stick(float x, float y) {
    stick_x = x;
    stick_y = y;
}

// after the camera moved for this frame, before the view is made from it
extern "C" void ut_camera(uint8_t* rdram, recomp_context* ctx, gpr camera_address) {
    uint32_t cam = (uint32_t)camera_address;
    if (half(rdram, cam + camera_id) != 0) {
        return;
    }
    static Vec3 turned_eye;
    static bool turned = false; // the player moved the camera below the shaft
    bool shaft = stay_out_of_shaft(rdram, cam);
    turned &= shaft;
    if (!ut::settings.free_camera || !can_turn(rdram, cam)) {
        camera.active = false;
        if (turned) {
            write(rdram, cam + camera_eye, turned_eye);
            write(rdram, cam + camera_eye_next, turned_eye);
        }
        return;
    }
    float x = stick_x, y = stick_y;
    Vec3 center = read(rdram, cam + camera_at), eye = read(rdram, cam + camera_eye);
    Vec3 out{ eye.x - center.x, eye.y - center.y, eye.z - center.z };
    float flat = std::hypot(out.x, out.z), distance = std::hypot(flat, out.y);
    if (!std::isfinite(distance) || distance < 1.0f) {
        return;
    }
    if (!camera.active) {
        if (x == 0 && y == 0) {
            return;
        }
        camera.active = true;
        camera.yaw = std::atan2(out.x, out.z);
        camera.pitch = std::atan2(out.y, flat);
    }
    constexpr float degree = std::numbers::pi_v<float> / 180;
    int invert = ut::settings.camera_invert;
    float speed = ut::settings.camera_speed * degree;
    camera.yaw += (invert & ut::invert_x ? x : -x) * 7 * speed;
    camera.pitch += (invert & ut::invert_y ? y : -y) * 4 * speed;
    camera.yaw = std::remainder(camera.yaw, 2 * std::numbers::pi_v<float>);
    camera.pitch = std::clamp(camera.pitch, -35 * degree, 70 * degree);

    eye = { center.x + distance * std::cos(camera.pitch) * std::sin(camera.yaw), center.y + distance * std::sin(camera.pitch),
            center.z + distance * std::cos(camera.pitch) * std::cos(camera.yaw) };
    // the game's own check for walls, it moves the eye in front of them
    uint32_t stack = ((uint32_t)ctx->r29 - 0x100) & ~7u;
    auto check = [&](Vec3 from, Vec3 to) {
        recomp_context call = *ctx;
        write(rdram, stack + 0x40, from);
        write(rdram, stack + 0x50, to);
        call.r29 = at(stack);
        call.r4 = at(cam);
        call.r5 = at(stack + 0x40);
        call.r6 = at(stack + 0x50);
        func_80041558(rdram, &call);
        bool blocked = (int32_t)call.r2 != 0; // with nothing in the way it still moves the place one unit nearer
        return Seen{ blocked, blocked ? read(rdram, stack + 0x50) : to, read(rdram, stack + 0x5C) };
    };
    Vec3 from = center;
    if (shaft) { // from right outside, or it stops at the stones around him
        from.z = shaft_front - 8;
        eye.z = std::min(eye.z, from.z); // the wall there is open to the side
    }
    if (!shaft) eye = keep_clear(from, eye, camera.yaw, check);
    eye = check(from, eye).place;
    write(rdram, cam + camera_eye, eye);
    write(rdram, cam + camera_eye_next, eye);
    turned = shaft;
    turned_eye = eye;
}

// ---- the map in the pause menu ----

// The opening in this page's frame reaches a little higher than the picture of the map, so the area behind the menu showed through
// in between. The picture's first strip starts higher here, which is black.
extern "C" void ut_map_page(uint8_t* rdram, recomp_context* ctx) {
    constexpr uint32_t map_vertices = 0x10768 + 0x14C, vertex_size = 0x10, first = 188; // play's pause menu
    constexpr int top = 58, raised = 60;
    uint32_t play = (uint32_t)ctx->r4, corner = word(rdram, play + map_vertices) + first * vertex_size;
    if (corner < 0x80000000u || corner >= 0x80800000u) return;
    for (uint32_t at_corner : { corner, corner + vertex_size }) {
        if (half(rdram, at_corner + 2) == top) MEM_H(2, at(at_corner)) = raised;
    }
}

// ---- pictures on walls ----

// The hack draws some posters, carpets and arrows on the walls from both sides, a few units in front of the wall. The
// camera stops one unit in front of it, so it ended up behind them and they covered the screen. Their backs are left
// out here, like those of the other pictures, and the camera looks right through.
static void hide_backs_of_pictures(uint8_t* rdram, uint32_t play) {
    constexpr uint32_t play_rooms = 0x11CE8, room_size = 0x14, room_segment = 0xC; // this room and the last one
    struct Place { int scene, room; std::vector<uint32_t> modes; }; // where the room sets how they're drawn
    static const Place places[] = {
        { 0x18, 0, { 0x1A158, 0x1A1C0, 0x1A228, 0x1AF08 } }, // Bodger's Armory Shop
        { 0x1D, 0, { 0x1CE50, 0x1D9A0, 0x1DA30 } }, // Laina's Fabric Shop, the arrow and a carpet
        { 0x1E, 0, { 0x13818, 0x13888, 0x138F8, 0x13968, 0x139D8 } }, // Misty Bomb Bazaar
        { 0x25, 0, { 0x19BF8, 0x19C68, 0x19D88, 0x1A178 } }, // Forge
        { 0x29, 0, { 0x1F588 } }, // Misty Valley
        { 0x2F, 0, { 0xDDA0, 0xDE08 } }, // Catacombs
        { 0x31, 0, { 0xE528, 0xE928, 0xE9A8 } }, // Goddess Statue
        { 0x35, 0, { 0x7F0F0, 0x7F5F0, 0x7F670 } }, // bar
        { 0x57, 1, { 0x8E30, 0x8EB0 } }, // Gallery
        { 0x57, 4, { 0x30178, 0x30738, 0x30FA0 } }, // Gallery
        { 0x57, 5, { 0x196F0, 0x19758, 0x197D8 } }, // Gallery
    };
    int scene = half(rdram, play + play_scene);
    for (const Place& place : places) {
        if (place.scene != scene) continue;
        for (uint32_t room = play + play_rooms; room < play + play_rooms + 2 * room_size; room += room_size) {
            uint32_t data = word(rdram, room + room_segment);
            if ((int8_t)byte(rdram, room) != place.room || data < 0x80000000 || data >= 0x80700000) continue;
            for (uint32_t mode : place.modes) {
                if (word(rdram, data + mode) == 0xD9000000 && word(rdram, data + mode + 4) == 0x00210005) {
                    MEM_W(0, at(data + mode + 4)) = 0x00210405; // G_CULL_BACK
                }
            }
        }
    }
}

// Cut out pictures on walls, plants and webs that are shown once but set to repeat, so a bit of one edge came out as a
// line on the opposite one: beside the butterflies in the main hall, over grass. They stop at their edges while the mod
// Seam Hunter is on, and so do the tiles it joins.
static void keep_edges_apart(uint8_t* rdram, uint32_t play) {
    constexpr uint32_t play_scene_data = 0xB0, play_rooms = 0x11CE8, room_size = 0x14, room_segment = 0xC;
    struct Tile { int scene, room; uint32_t offset, clamp; };
    static const Tile tiles[] = {
#include "single_tiles.inc"
    };
    int scene = half(rdram, play + play_scene);
    bool on = ut::seam_hunter_on();
    auto fix = [&](uint32_t data, const Tile& tile) {
        if (data < 0x80000000 || data + tile.offset >= 0x807FFFF8) return;
        uint32_t mode = word(rdram, data + tile.offset + 4);
        // G_SETTILE, not mirrored. None of them are clamped in the game itself.
        if (word(rdram, data + tile.offset) >> 24 == 0xF5 && (mode & tile.clamp >> 1) == 0) {
            MEM_W(0, at(data + tile.offset + 4)) = on ? mode | tile.clamp : mode & ~tile.clamp;
        }
    };
    for (const Tile& tile : tiles) {
        if (tile.scene != scene) continue;
        if (tile.room < 0) {
            fix(word(rdram, play + play_scene_data), tile);
            continue;
        }
        for (uint32_t room = play + play_rooms; room < play + play_rooms + 2 * room_size; room += room_size) {
            if ((int8_t)byte(rdram, room) == tile.room) fix(word(rdram, room + room_segment), tile);
        }
    }
}

// ---- the room of Dark Link ----

// The passage behind the way out is a box seen from inside only. The room has no visible walls, so its far side was in
// view from everywhere past the door. It's left out while the door is closed, unless the camera is in the passage.
static void hide_passage(uint8_t* rdram, uint32_t play) {
    constexpr uint32_t play_rooms = 0x11CE8, room_size = 0x14, room_segment = 0xC, play_cameras = 0x790, camera_eye = 0x5C;
    constexpr uint32_t play_doors = 0x1C30 + 10 * 8, actor_home = 0x8, actor_place = 0x24, actor_next = 0x124;
    constexpr int water_trial_2 = 0x3D, last_room = 4, sliding_door = 0x2E;
    constexpr uint32_t call = 0x78, passage = 0x03000F20, draw = 0xDE000000;
    if (half(rdram, play + play_scene) != water_trial_2) return;
    for (uint32_t room = play + play_rooms; room < play + play_rooms + 2 * room_size; room += room_size) {
        uint32_t data = word(rdram, room + room_segment);
        if ((int8_t)byte(rdram, room) != last_room || data < 0x80000000 || data >= 0x80700000) continue;
        uint32_t command = word(rdram, data + call);
        if (word(rdram, data + call + 4) != passage || (command != draw && command != 0)) continue;
        bool closed = false;
        uint32_t door = word(rdram, play + play_doors);
        for (int i = 0; i < 50 && door >= 0x80000000u; i++, door = word(rdram, door + actor_next)) {
            Vec3 home = read(rdram, door + actor_home), place = read(rdram, door + actor_place);
            if (half(rdram, door) == sliding_door && std::abs(home.x + 1134) < 5 && std::abs(place.z + 4767) < 5) {
                closed = std::abs(place.y - home.y) < 1;
            }
        }
        uint32_t camera = word(rdram, play + play_cameras);
        bool outside = camera >= 0x80000000u && read(rdram, camera + camera_eye).x > -1133;
        MEM_W(0, at(data + call)) = closed && outside ? 0 : (int32_t)draw;
    }
}

// ---- records ----

// The first version of the extra item buttons kept what's on them in unused flags, and one of the places was the hours of
// the Adult Trial's record. The game starts with 25 minutes there and only takes better times, so it never has hours.
static void repair_record(uint8_t* rdram) {
    constexpr uint32_t adult_hours = save + 0x950;
    if (word(rdram, adult_hours) != 0) MEM_W(0, at(adult_hours)) = 0;
}

// ---- what's in view ----

// How much wider the picture is than the N64's
static float wideness() {
    constexpr float original = 4.0f / 3.0f;
    if (ultramodern::renderer::get_graphics_config().ar_option != ultramodern::renderer::AspectRatio::Expand) {
        return 1;
    }
    int width = 0, height = 0;
    recompui::get_window_size(width, height);
    return height > 0 ? std::max((float)width / height / original, 1.0f) : 1;
}

// Stands in for the game's own check whether an actor can be seen: (play, actor, projected position, projected w).
// The game's stops at the sides of a 4:3 picture and at a short distance to save time, so doors and enemies popped in
// and out while they were on screen. This one goes by the real width, and up to four times as far.
extern "C" int ut_in_view(uint8_t* rdram, recomp_context* ctx) {
    constexpr uint32_t play_z_far = 0x7B4, actor_distance = 0xF4, actor_size = 0xF8, actor_below = 0xFC;
    constexpr float farther = 4;
    auto real = [&](uint32_t address) { return std::bit_cast<float>(word(rdram, address)); };
    uint32_t play = (uint32_t)ctx->r4, actor = (uint32_t)ctx->r5;
    Vec3 position = read(rdram, (uint32_t)ctx->r6);
    float w = std::bit_cast<float>((uint32_t)ctx->r7);
    float distance = real(actor + actor_distance), size = real(actor + actor_size);
    distance = std::max(distance, std::min(distance * farther, (float)half(rdram, play + play_z_far)));
    if (!(position.z > -size && position.z < distance + size)) {
        return 0;
    }
    float scale = w < 1 ? 1 : 1 / w;
    return (std::abs(position.x) - size) * scale < wideness() && (position.y + real(actor + actor_below)) * scale > -1 &&
           (position.y - size) * scale < 1;
}

// ---- volumes ----

static float player_volume(int player) {
    return (player == 2 ? ut::settings.effects : ut::settings.music) / 100.0f; // 0 music, 1 fanfares, 2 effects, 3 more music
}

// A sequence player only works out its volume when something changed
extern "C" void ut_sequence_player(uint8_t* rdram, gpr player) {
    static float last[4] = { 1, 1, 1, 1 };
    int index = MEM_BU(0x7, player) & 3;
    float now = player_volume(index);
    if (last[index] != now) {
        last[index] = now;
        MEM_B(0, player) = MEM_BU(0, player) | 4;
    }
}

extern "C" float ut_sequence_volume(uint8_t* rdram, gpr player, float volume) {
    return volume * player_volume(MEM_BU(0x7, player) & 3);
}

// ---- targeting ----

// The hack colors the arrows around an enemy by how dangerous it is. Once it's let go they fade out in the color they
// started with, which made them flash yellow, so that one is kept up to date here.
extern "C" void ut_reticle_color(uint8_t* rdram, gpr attention, gpr target, int red, int green, int blue) {
    if (target == 0 || (MEM_BU(0x2, target) != 5 && MEM_BU(0x2, target) != 9)) { // enemies and bosses
        return;
    }
    for (int i = 0; i < 3; i++) {
        gpr arrows = ADD32(attention, 0x50 + i * 0x14);
        MEM_B(0x10, arrows) = red;
        MEM_B(0x11, arrows) = green;
        MEM_B(0x12, arrows) = blue;
    }
}

// The game's own option. It's kept in the first bytes of the save memory, next to the files.
constexpr uint32_t save_targeting = save + 0xAF8;
constexpr uint32_t sram_targeting = 1;
void save_write_ptr(const void* in, uint32_t offset, uint32_t count); // librecomp
static std::atomic<uint8_t*> memory = nullptr;

void ut::game_started(uint8_t* rdram) {
    memory = rdram;
}

bool ut::game_running() {
    return memory != nullptr;
}

bool ut::get_hold_targeting() {
    uint8_t* rdram = memory;
    return rdram != nullptr && MEM_BU(0, at(save_targeting)) != 0;
}

void ut::set_hold_targeting(bool hold) {
    uint8_t* rdram = memory;
    if (rdram == nullptr) {
        return;
    }
    uint8_t value = hold;
    MEM_B(0, at(save_targeting)) = value;
    save_write_ptr(&value, sram_targeting, 1);
}

// ---- autosave ----

// The same as what the game checks before it opens the pause menu, where it's saved normally. The minigames change what's
// on the buttons, that must not get into the file.
bool can_save(uint8_t* rdram, uint32_t play) {
    if (word(rdram, save_file) > 2 || half(rdram, save_health) <= 0) {
        return false;
    }
    if (half(rdram, play + play_paused) != 0 || half(rdram, play + play_paused_debug) != 0 ||
        half(rdram, play + play_game_over) != 0 || byte(rdram, play + play_transition_trigger) != 0 ||
        byte(rdram, play + play_transition) != 0 || byte(rdram, play + play_cutscene) != 0) {
        return false;
    }
    if ((int32_t)word(rdram, save_cutscene) >= 0xFFF0 || (uint16_t)half(rdram, save_next_cutscene) >= 0xFFF0) {
        return false;
    }
    if ((int8_t)byte(rdram, play + play_shooting_gallery) > 1) {
        return false;
    }
    int magic = half(rdram, save_magic_state);
    if (magic == 9 || magic == 10) { // the meter is growing or filling
        return false;
    }
    uint32_t player = word(rdram, play + play_player);
    if (player == 0 || word(rdram, player + player_no_pause) != 0) {
        return false;
    }
    return true;
}

// Every frame that isn't paused
extern "C" void ut_autosave(uint8_t* rdram, recomp_context* ctx, gpr play_address) {
    static int since_save = 0, since_scene = 0, last_scene = -1;
    static bool moved = false;
    uint32_t play = (uint32_t)play_address;
    hide_backs_of_pictures(rdram, play);
    keep_edges_apart(rdram, play);
    if (word(rdram, save_game_mode) != 0) { // title screen and file select
        last_scene = -1;
        ut::hitch_area(-1);
        return;
    }
    repair_record(rdram);
    hide_passage(rdram, play);
    ut_debug_frame(rdram, ctx, play);
    int scene = half(rdram, play + play_scene);
    ut::hitch_area(scene);
    if (scene != last_scene) {
        moved = last_scene != -1;
        if (last_scene == -1) {
            since_save = 0;
        }
        last_scene = scene;
        since_scene = 0;
    }
    since_save++;
    since_scene++;
    static const int interval = getenv("UT_AUTOSAVE") ? atoi(getenv("UT_AUTOSAVE")) * 20 : 120 * 20;
    bool due = since_save >= interval || (moved && since_scene >= 3 * 20 && since_save >= std::min(interval, 20 * 20));
    if (!due || !ut::settings.autosave || since_scene < 3 * 20) {
        return;
    }
    if (!can_save(rdram, play)) {
        return;
    }
    auto call = [&](void (*function)(uint8_t*, recomp_context*), uint32_t argument) {
        recomp_context c = *ctx;
        c.r29 = ctx->r29 - 0x100;
        c.r4 = at(argument);
        function(rdram, &c);
        return (uint32_t)c.r2;
    };
    if (call([](uint8_t* rdram, recomp_context* c) { LOOKUP_FUNC((int32_t)0x80082AE8)(rdram, c); }, play) != 0) {
        return; // Player_InCsMode, talking and the like
    }
    since_save = 0;
    moved = false;
    ut::hitch_note("autosave");
    // what the pause menu does
    call(func_800AF190, play);
    MEM_H(0, at(save_saved_scene)) = scene;
    call(func_8009A740, play + play_sram);
    fprintf(stderr, "autosaved in scene %d\n", scene);
}

extern "C" int hold_b_for_text(void) {
    return ut::settings.hold_b_for_text;
}

extern "C" int show_extra_items(void) {
    return ut::settings.show_extra_items;
}

extern "C" int dpad_mode(void) {
    return ut::settings.dpad;
}

extern "C" int hide_version(void) {
    return ut::settings.hide_version;
}

// Text has changing colors with the Rainbow Tunic, number 3
extern "C" int text_tunic(int tunic) {
    return ut::settings.plain_text && tunic == 3 ? 0 : tunic;
}

// "Put Away" shows at once, see the hook
extern "C" int put_away_now(void) {
    return ut::settings.put_away_now;
}
