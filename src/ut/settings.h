#pragma once

#include <array>
#include <functional>
#include <string>

#include "ultramodern/config.hpp"

union SDL_Event;

namespace ut {
    enum Action {
        act_a, act_b, act_z, act_start, act_l, act_r, act_cu, act_cd, act_cl, act_cr, act_du, act_dd, act_dl, act_dr,
        act_up, act_down, act_left, act_right,
        act_menu, act_accept, act_reset, // in the menus
        num_actions
    };

    struct Binding {
        enum Type { None, Key, Mouse, Button, AxisUp, AxisDown } type = None;
        int id = 0;
        bool operator==(const Binding&) const = default;
    };

    enum Device { keyboard, controller, num_devices };
    using Bindings = std::array<std::array<std::array<Binding, 2>, num_actions>, num_devices>;

    enum Invert { invert_none, invert_x, invert_y, invert_both };

    struct Settings {
        int volume = 100, music = 100, effects = 100;
        float deadzone = 0.15f;
        int rumble = 100;
        float mouse_sensitivity = 1.0f;
        bool mouse_invert_y = false;
        float gyro_sensitivity = 1.0f; // 0 is off
        int aim_invert = invert_none;
        bool free_camera = false;
        float camera_speed = 1.0f;
        int camera_invert = invert_none;
        bool background_input = false;
        bool autosave = false;
        bool launcher = true;
        Bindings bindings;
    };
    extern Settings settings;

    Bindings default_bindings();
    extern const char* const action_names[num_actions];

    ultramodern::renderer::GraphicsConfig default_graphics();

    // The menus are on RT64's thread, this runs something on the main one
    void post(std::function<void()> task);
    // on the main thread
    void settings_changed();
    void change_graphics(const std::function<void(ultramodern::renderer::GraphicsConfig&)>& change);
    void quit();

    // the start-up launcher, on the main thread
    void start_game();
    void choose_rom();
    // from any thread
    bool rom_ready();
    void game_started(uint8_t* rdram);
    bool game_running();
    bool get_hold_targeting();
    void set_hold_targeting(bool hold);

    // right stick, -1 to 1, when it controls the camera
    void set_camera_stick(float x, float y);
} // namespace ut
