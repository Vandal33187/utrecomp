#include "ui_settings_view.h"

// Settings rows per category.

namespace settings_view {

    Row choice(const char* label, std::vector<std::string> options, std::function<int()> get,
               std::function<void(int)> set) {
        Row row;
        row.kind = Kind::Choice;
        row.label = label;
        row.options = std::move(options);
        row.get = std::move(get);
        row.set = std::move(set);
        return row;
    }

    Row slider(const char* label, int min, int max, int step, const char* unit, std::function<int()> get,
               std::function<void(int)> set) {
        Row row;
        row.kind = Kind::Slider;
        row.label = label;
        row.min = min;
        row.max = max;
        row.step = step;
        row.unit = unit;
        row.get = std::move(get);
        row.set = std::move(set);
        return row;
    }

    Row header(const char* label) {
        Row row;
        row.kind = Kind::Header;
        row.label = label;
        return row;
    }

    // from the list both menus share
    Row option_row(const ut::Option& option) {
        Row row = option.kind == ut::Option::Slider
                      ? slider(option.label.c_str(), option.min, option.max, option.step, option.unit.c_str(), option.get, option.set)
                      : choice(option.label.c_str(), option.choices, option.get, option.set);
        row.visible = option.visible;
        return row;
    }

    void add_game_rows(Category& cat) {
        cat.name = "Game";
        for (const ut::Option& option : ut::general_options()) {
            if (!option.controls) {
                cat.rows.push_back(option_row(option));
            }
        }
        cat.reset = []() { ut::reset_general(false); };
    }

    void add_graphics_rows(Category& cat) {
        cat.name = "Graphics";
        for (const ut::Option& option : ut::graphics_options()) {
            cat.rows.push_back(option_row(option));
        }
        cat.reset = ut::reset_graphics;
    }

    bool binding_device_is_controller() {
        return recompui::config::binding_device() == recomp::InputDevice::Controller;
    }

    void add_control_rows(Category& cat) {
        cat.name = "Controls";
        Row device = choice(
            "Device", { "Controller", "Keyboard" }, []() { return binding_device_is_controller() ? 0 : 1; },
            [](int i) {
                recompui::config::binding_device() =
                    i == 0 ? recomp::InputDevice::Controller : recomp::InputDevice::Keyboard;
            });
        device.pills = true;
        for (const ut::Option& option : ut::general_options()) {
            if (option.controls) {
                cat.rows.push_back(option_row(option));
            }
        }
        cat.rows.push_back(std::move(device));

        struct Group {
            const char* name;
            std::vector<recomp::GameInput> inputs;
            bool controller_only;
        };
        using I = recomp::GameInput;
        const Group groups[] = {
            { "Movement", { I::Y_AXIS_POS, I::Y_AXIS_NEG, I::X_AXIS_NEG, I::X_AXIS_POS }, false },
            { "Actions", { I::A, I::B, I::Z, I::R, I::L, I::START }, false },
            { "C Buttons", { I::C_LEFT, I::C_DOWN, I::C_RIGHT, I::C_UP }, false },
            { "D-Pad", { I::DPAD_UP, I::DPAD_DOWN, I::DPAD_LEFT, I::DPAD_RIGHT }, false },
            { "Menus", { I::TOGGLE_MENU, I::ACCEPT_MENU, I::APPLY_MENU }, true },
            { "Extra Bindings", { I::EXTRA_1, I::EXTRA_2, I::EXTRA_3, I::EXTRA_4, I::EXTRA_5, I::EXTRA_6, I::EXTRA_7, I::EXTRA_8, I::EXTRA_9, I::EXTRA_0 }, false },
        };
        for (const Group& group : groups) {
            Row head = header(group.name);
            if (group.controller_only) {
                head.visible = []() { return binding_device_is_controller(); };
            }
            cat.rows.push_back(std::move(head));
            for (recomp::GameInput input : group.inputs) {
                Row row;
                row.kind = Kind::Binding;
                row.label = recomp::get_input_name(input);
                row.input = input;
                if (group.controller_only) {
                    row.visible = []() { return binding_device_is_controller(); };
                }
                cat.rows.push_back(std::move(row));
            }
        }
        cat.reset = []() {
            ut::reset_general(true);
            recomp::reset_input_bindings(recompui::config::binding_device());
        };
    }

    void add_sound_rows(Category& cat) {
        cat.name = "Sound";
        for (const ut::Option& option : ut::sound_options()) {
            cat.rows.push_back(option_row(option));
        }
        cat.reset = ut::reset_sound;
    }

    bool row_visible(const Row& row) {
        return !row.visible || row.visible();
    }

    bool row_enabled(const Row& row) {
        return !row.enabled || row.enabled();
    }

    int clamp_option(const Row& row, int index) {
        int count = static_cast<int>(row.options.size());
        return std::clamp(index, 0, std::max(0, count - 1));
    }

    // next allowed option in a direction, wrapping, or the current one if there's none
    int step_option(const Row& row, int from, int dir, bool wrap) {
        int count = static_cast<int>(row.options.size());
        int i = from;
        for (int n = 0; n < count; n++) {
            i += dir;
            if (i < 0 || i >= count) {
                if (!wrap) {
                    return from;
                }
                i = (i + count) % count;
            }
            if (!row.option_ok || row.option_ok(i)) {
                return i;
            }
        }
        return from;
    }

    std::string binding_text(const Row& row, int slot, bool& glyph) {
        glyph = false;
        std::string text = recomp::get_input_binding(row.input, slot, recompui::config::binding_device()).to_string();
        if (text.empty()) {
            return "";
        }
        glyph = true;
        return text;
    }

    // movement rows are just Up, Down, Left and Right under their heading
    std::string binding_name(recomp::GameInput input) {
        using I = recomp::GameInput;
        bool movement =
            input == I::Y_AXIS_POS || input == I::Y_AXIS_NEG || input == I::X_AXIS_NEG || input == I::X_AXIS_POS;
        return (movement ? "Move " : "") + recomp::get_input_name(input);
    }

    bool binding_is_menu_input(const Row& row) {
        return row.input == recomp::GameInput::TOGGLE_MENU || row.input == recomp::GameInput::ACCEPT_MENU;
    }
} // namespace settings_view
