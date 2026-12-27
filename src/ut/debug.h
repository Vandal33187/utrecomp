#pragma once

#include <string>
#include <vector>

// What the debug page of the menu does. It happens on the game's next frame that isn't paused.
namespace ut {
    int debug_area_count();
    const char* debug_area_name(int area);
    int debug_entrance_count(int area);
    void debug_warp(int area, int entrance);
    void debug_refill();
    void debug_time(int hour);
    void debug_give(int item); // index into debug_items
    const std::vector<std::string>& debug_items();
    // until the game is closed
    inline bool endless_health = false, endless_magic = false;
} // namespace ut
