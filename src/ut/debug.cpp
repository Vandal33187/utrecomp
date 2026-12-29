#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>

#include "recomp.h"

#include "ap.h"
#include "areas.inl"
#include "debug.h"
#include "mods.h"
#include "recomp_ui.h"
#include "ut.h"

namespace {
constexpr uint32_t save = 0x80149D90;
constexpr uint32_t save_time = save + 0xC, save_health_capacity = save + 0x2E, save_health = save + 0x30;
constexpr uint32_t save_magic_level = save + 0x32, save_magic = save + 0x33;
constexpr uint32_t save_next_cutscene = save + 0xB00;
constexpr uint32_t play_next_entrance = 0x11E46, play_transition_type = 0x11E8A, play_transition_trigger = 0x11E41;
constexpr int trigger_start = 0x14, fade_black = 2;

std::atomic_int wanted_entrance = -1, wanted_time = -1, wanted_item = -1;
std::atomic_bool wanted_refill = false;

gpr at(uint32_t address) { return (gpr)(int32_t)address; }

float real(uint8_t* rdram, uint32_t address) {
    uint32_t word = MEM_W(0, at(address));
    float value;
    memcpy(&value, &word, 4);
    return value;
}

void show_info(uint8_t* rdram, uint32_t play) {
    using clock = std::chrono::steady_clock;
    static clock::time_point since = clock::now();
    static int frames = 0;
    static int rate = 0;
    clock::time_point now = clock::now();
    if (double seconds = std::chrono::duration<double>(now - since).count(); seconds >= 0.5) {
        int total = ut::shown_frames;
        if (total >= frames) rate = (int)((total - frames) / seconds + 0.5);
        frames = total;
        since = now;
    }
    uint32_t link = MEM_W(0, at(play + 0x1C40)), cam = MEM_W(0, at(play + 0x790 + 4 * (MEM_HU(0, at(play + 0x7A0)) & 3)));
    if (link == 0 || cam == 0) return;
    char text[160];
    snprintf(text, sizeof(text), "S%02X R%d %dfps\nL %.0f %.0f %.0f %04X  C %.0f %.0f %.0f", MEM_HU(0, at(play + 0xA4)),
             (int)MEM_B(0, at(play + 0x11CE8)), rate, real(rdram, link + 0x24), real(rdram, link + 0x28), real(rdram, link + 0x2C),
             MEM_HU(0, at(link + 0xB6)), real(rdram, cam + 0x5C), real(rdram, cam + 0x60), real(rdram, cam + 0x64));
    recompui::show_info(text);
}

struct Level { int item, level; };
std::vector<Level> levels;
} // namespace

int ut::debug_area_count() { return std::size(areas); }
const char* ut::debug_area_name(int area) { return areas[area].name; }
int ut::debug_entrance_count(int area) { return (int)areas[area].entrances.size(); }
void ut::debug_warp(int area, int entrance) { wanted_entrance = areas[area].entrances[entrance]; }
void ut::debug_refill() { wanted_refill = true; }
void ut::debug_time(int hour) { wanted_time = hour * 0x10000 / 24; }
void ut::debug_give(int item) { wanted_item = item; }

const std::vector<std::string>& ut::debug_items() {
    static const std::vector<std::string> names = [] {
        std::vector<std::string> out;
        for (int i = 0; i < ap::item_count(); i++) {
            const ap::ItemInfo& info = ap::item_info(i);
            for (int level = 0; level < info.levels; level++) {
                levels.push_back({ i, level });
                std::string name = info.name;
                if (name.starts_with("Progressive ")) name.erase(0, 12);
                out.push_back(info.levels > 1 ? name + " " + std::to_string(level + 1) : name);
            }
        }
        return out;
    }();
    return names;
}

// every frame of the game that isn't paused, outside of the title screen and the file select
void ut_debug_frame(uint8_t* rdram, recomp_context* ctx, uint32_t play) {
    if (ut::info_on) show_info(rdram, play);
    if (int item = wanted_item.exchange(-1); item >= 0 && item < (int)levels.size()) {
        ap::give_item(ctx, play, levels[item].item, levels[item].level);
    }
    bool refill = wanted_refill.exchange(false);
    if ((refill || ut::endless_health) && MEM_H(0, at(save_health)) > 0) {
        MEM_H(0, at(save_health)) = MEM_H(0, at(save_health_capacity));
    }
    if (refill || ut::endless_magic) {
        int level = MEM_BU(0, at(save_magic_level));
        if (level == 1 || level == 2) MEM_B(0, at(save_magic)) = level * 0x30;
    }
    if (int time = wanted_time.exchange(-1); time >= 0) {
        MEM_H(0, at(save_time)) = time;
    }
    if (wanted_entrance >= 0 && MEM_B(0, at(play + play_transition_trigger)) == 0) {
        int entrance = wanted_entrance.exchange(-1);
        fprintf(stderr, "debug: warp to entrance %d\n", entrance);
        MEM_H(0, at(save_next_cutscene)) = 0; // the area as it is without a cutscene
        MEM_H(0, at(play + play_next_entrance)) = entrance;
        MEM_B(0, at(play + play_transition_type)) = fade_black;
        MEM_B(0, at(play + play_transition_trigger)) = trigger_start;
    }
}

// Laina's Fabric Shop: dropping onto the stairs leaves the area in mid-air, and the game then doesn't check for floors
// after a deep fall. Link stops on them instead of falling through.
extern "C" void ut_exit_floor(uint8_t* rdram, uint32_t play, uint32_t link) {
    constexpr uint32_t leaving = 0x20000001;
    if (MEM_HU(0, at(play + 0xA4)) != 0x1D || ((uint32_t)MEM_W(0, at(link + 0x680)) & leaving) != leaving) return;
    float floor = real(rdram, link + 0x80), y = real(rdram, link + 0x28);
    if (y < floor && y > floor - 60.0f) {
        MEM_W(0, at(link + 0x28)) = MEM_W(0, at(link + 0x80));
        MEM_W(0, at(link + 0x60)) = 0;
    }
}
