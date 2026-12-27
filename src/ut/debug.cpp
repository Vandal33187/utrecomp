#include <atomic>
#include <cstdio>

#include "recomp.h"

#include "ap.h"
#include "areas.inl"
#include "debug.h"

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
