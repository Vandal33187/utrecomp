#pragma once

#include <filesystem>
#include <array>
#include <functional>
#include <string>

#include "ultramodern/config.hpp"

union SDL_Event;

namespace ut {
    enum Action {
        act_a, act_b, act_z, act_start, act_l, act_r, act_cu, act_cd, act_cl, act_cr, act_du, act_dd, act_dl, act_dr,
        act_extra1, act_extra2, act_extra3, act_extra4, act_extra5, // for items and equipment
        act_extra6, act_extra7, act_extra8, act_extra9, act_extra0,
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
        bool launcher = false; // at every start, not only until the ROM is there
        bool update_check = true; // in the launcher
        bool put_away_now = false; // offered without waiting
        bool hold_b_for_text = false;
        bool show_extra_items = true; // on the HUD
        int dpad = 0; // 0 the game's own, 1 items, 2 items and the game's own menus when held
        bool hide_version = false; // of the hack, in the pause menu
        bool plain_text = false; // no changing colors in text with the Rainbow Tunic on
        int hide_hud = 0; // No, Yes, Auto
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
    void write_file(const std::filesystem::path& path, const std::string& text); // whole or not at all
    void change_graphics(const std::function<void(ultramodern::renderer::GraphicsConfig&)>& change);
    void quit();
    std::filesystem::path config_folder(); // the settings and saves
    inline std::string utf8(const std::filesystem::path& path) { // path.string() fails on Windows for names it has no letters for
        std::u8string text = path.u8string();
        return { text.begin(), text.end() };
    }
    std::u8string& rom_id(); // what the runtime calls the game

    // from any thread
    void game_started(uint8_t* rdram);
    bool game_running();
    bool get_hold_targeting();
    void set_hold_targeting(bool hold);

    // right stick, -1 to 1, when it controls the camera
    void set_camera_stick(float x, float y);
} // namespace ut
