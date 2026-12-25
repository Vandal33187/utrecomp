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

    // on and off, the choices most options use
    Row toggle(const char* label, std::function<bool()> get, std::function<void(bool)> set) {
        return choice(label, { "On", "Off" }, [get]() { return get() ? 0 : 1; }, [set](int i) { set(i == 0); });
    }

    gfx::GraphicsConfig& graphics() {
        return recompui::config::staged_graphics();
    }

    void add_game_rows(Category& cat) {
        cat.name = "Game";
        cat.rows.push_back(choice(
            "Z-Targeting", { "Switch", "Hold" }, []() { return index_of(tml::get_targeting_mode()); },
            [](int i) { tml::set_targeting_mode(static_cast<tml::TargetingMode>(i)); }));
        cat.rows.push_back(toggle(
            "Autosaving", []() { return tml::get_autosave_mode() == tml::AutosaveMode::On; },
            [](bool on) { tml::set_autosave_mode(on ? tml::AutosaveMode::On : tml::AutosaveMode::Off); }));
        cat.rows.push_back(choice(
            "Camera Inversion", { "None", "Invert X", "Invert Y", "Invert Both" },
            []() { return index_of(tml::get_analog_camera_invert_mode()); },
            [](int i) { tml::set_analog_camera_invert_mode(static_cast<tml::CameraInvertMode>(i)); }));
        // window changes apply at once
        cat.rows.push_back(choice(
            "Window Mode", { "Windowed", "Fullscreen" }, []() { return index_of(graphics().wm_option); },
            [](int i) {
                graphics().wm_option = static_cast<gfx::WindowMode>(i);
                if (recompui::config::graphics_changed()) {
                    recompui::config::apply_graphics();
                }
            }));
        cat.reset = []() {
            tml::reset_game_options();
            graphics() = tml::default_graphics_config();
            recompui::config::apply_graphics();
        };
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
        cat.rows.push_back(slider(
            "Joystick Deadzone", 0, 100, 1, "%", []() { return recomp::get_joystick_deadzone(); },
            [](int v) { recomp::set_joystick_deadzone(v); }));
        cat.rows.push_back(toggle(
            "Background Input", []() { return recomp::get_background_input_mode() == recomp::BackgroundInputMode::On; },
            [](bool on) {
                recomp::set_background_input_mode(on ? recomp::BackgroundInputMode::On
                                                     : recomp::BackgroundInputMode::Off);
            }));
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
            { "Camera", { I::CAMERA_UP, I::CAMERA_DOWN, I::CAMERA_LEFT, I::CAMERA_RIGHT }, false },
            { "Menus", { I::TOGGLE_MENU, I::ACCEPT_MENU, I::APPLY_MENU }, true },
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
            tml::reset_input_options();
            if (binding_device_is_controller()) {
                tml::reset_cont_input_bindings();
            } else {
                tml::reset_kb_input_bindings();
            }
        };
    }

    void add_sound_rows(Category& cat) {
        cat.name = "Sound";
        cat.rows.push_back(slider(
            "Main Volume", 0, 100, 1, "%", []() { return tml::get_main_volume(); },
            [](int v) { tml::set_main_volume(v); }));
        cat.rows.push_back(slider(
            "Music Volume", 0, 100, 1, "%", []() { return tml::get_bgm_volume(); },
            [](int v) { tml::set_bgm_volume(v); }));
        cat.rows.push_back(toggle(
            "Low Health Beeps", []() { return tml::get_low_health_beeps_enabled(); },
            [](bool on) { tml::set_low_health_beeps_enabled(on); }));
        cat.reset = []() { tml::reset_sound_settings(); };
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
