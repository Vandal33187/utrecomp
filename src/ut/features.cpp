// What the settings menu turns on inside the game: the right stick camera, separate volumes and autosave. The hooks are at
// the end of tools/recomp/ut.toml.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <numbers>

#include "recomp.h"

#include "ap.h"
#include "hitch.h"
#include "settings.h"
#include "ut.h"

void ut_debug_frame(uint8_t* rdram, recomp_context* ctx, uint32_t play); // debug.cpp

extern "C" void func_80041770(uint8_t* rdram, recomp_context* ctx); // Camera_BGCheck(camera, from, to)
extern "C" void func_800AF190(uint8_t* rdram, recomp_context* ctx); // Play_SaveSceneFlags(play)
extern "C" void func_8009A740(uint8_t* rdram, recomp_context* ctx); // Sram_WriteSave(sram)

namespace {
constexpr uint32_t save = 0x80149D90;
constexpr uint32_t save_saved_scene = save + 0x54;
constexpr uint32_t save_health = save + 0x30;
constexpr uint32_t save_file = save + 0xA44;
constexpr uint32_t save_game_mode = save + 0xA4C;

constexpr uint32_t play_scene = 0xA4;
constexpr uint32_t play_cutscene = 0x1D68;
constexpr uint32_t play_sram = 0x1F74;
constexpr uint32_t play_game_over = 0x10A48;
constexpr uint32_t play_transition = 0x1244B;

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
    // Rooms with a fixed view have another function for their normal mode
    uint32_t modes = word(rdram, camera_settings + half(rdram, cam + camera_setting) * 8 + 4);
    return half(rdram, modes) == 2;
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
    if (!ut::settings.free_camera || !can_turn(rdram, cam)) {
        camera.active = false;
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
    recomp_context call = *ctx;
    uint32_t stack = ((uint32_t)ctx->r29 - 0x100) & ~7u;
    write(rdram, stack + 0x40, center);
    write(rdram, stack + 0x50, eye);
    call.r29 = at(stack);
    call.r4 = at(cam);
    call.r5 = at(stack + 0x40);
    call.r6 = at(stack + 0x50);
    func_80041770(rdram, &call);
    eye = read(rdram, stack + 0x50);
    write(rdram, cam + camera_eye, eye);
    write(rdram, cam + camera_eye_next, eye);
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

// Every frame that isn't paused
extern "C" void ut_autosave(uint8_t* rdram, recomp_context* ctx, gpr play_address) {
    static int since_save = 0, since_scene = 0, last_scene = -1;
    static bool moved = false;
    uint32_t play = (uint32_t)play_address;
    if (word(rdram, save_game_mode) != 0) { // title screen and file select
        last_scene = -1;
        ut::hitch_area(-1);
        return;
    }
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
    if (word(rdram, save_file) > 2 || half(rdram, save_health) <= 0 || byte(rdram, play + play_cutscene) != 0 ||
        byte(rdram, play + play_transition) != 0 || half(rdram, play + play_game_over) != 0) {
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
    ap::notify("Saved", false);
}
