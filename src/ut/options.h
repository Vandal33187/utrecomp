#pragma once

#include <functional>
#include <string>
#include <vector>

// The options of the menus. The launcher's settings (src/ui/ui_settings_rows.cpp) and the overlay (src/ui/ui_overlay.cpp)
// both show these.
namespace ut {
    struct Option {
        enum Kind { Choice, Slider, Text } kind = Choice;
        std::string label, about;
        std::vector<std::string> choices;
        int min = 0, max = 100, step = 1;
        std::string unit;
        std::function<int()> get;
        std::function<void(int)> set;
        std::function<std::string(int)> show; // a slider's value, without it the number and the unit
        std::function<std::string()> get_text;
        std::function<void(const std::string&)> set_text;
        std::function<bool()> visible;
        bool controls = false; // for the Controls page of the launcher's settings
    };

    // for the menus' thread only
    const std::vector<Option>& general_options();
    const std::vector<Option>& graphics_options();
    const std::vector<Option>& sound_options();
    // the options of a mod, in the state it's in now
    std::vector<Option> mod_options(size_t mod);

    void reset_general(bool controls); // the ones that are for controls, or the others
    void reset_graphics();
    void reset_sound();
} // namespace ut
