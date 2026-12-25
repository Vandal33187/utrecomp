#pragma once

#include <vector>

#include "recomp_pause.h"
#include "ui_menu_input.h"

// Pause menu state without the visuals: page, cursor, C button picker, save prompt and the item flying to a C
// button. It only reads a copy of the game data and sends commands to change things, see recomp_pause.h.
namespace recompui::pause {
    enum Screen {
        ScreenInventory,
        ScreenMap,
        ScreenSettings,
        ScreenCount,
    };

    enum QuitState {
        QuitNone,
        QuitAsking,
        QuitSaved,
        QuitFading,
    };

    // choices in the B prompt: save and close, save and quit to title
    enum PromptChoice {
        PromptSave,
        PromptSaveQuit,
        PromptCancel,
        PromptCount,
    };

    // The inventory is a grid: TML's 4x2 items in columns 0 to 3, then the collection with the Soul-Charged Sword, Deku
    // Pass, Birth Certificate and heart pieces along row 0 in columns 4 to 7, and Saria's Song and Epona's Song under the
    // middle two.
    constexpr int cols = 8;
    constexpr int rows = 2;
    // game slot for each of the 8 item cells
    constexpr uint8_t item_slots[rows][4] = { { 7, 8, 9, 10 }, { 13, 14, 15, 16 } };
    constexpr int world_map_points = 12;
    // world map point positions on the image, 0 to 1 from top left
    extern const float world_map_point_x[world_map_points];
    extern const float world_map_point_y[world_map_points];

    // equip flight duration, and how long each part of the save prompt stays up
    constexpr float equip_time = 0.28f;
    constexpr float saved_time = 1.2f;
    constexpr float fade_time = 0.5f;

    // settings page action handler, returns whether it was used
    using SettingsHandler = bool (*)(MenuKey key);

    class Model {
    public:
        // opens on the inventory, or the map page if that's where it was left
        void open(const PauseSnapshot& snapshot);

        // A key or button, false if the menu doesn't use it. A held direction (pad, the keyboard repeats by itself) repeats
        // until released.
        bool press(MenuKey key, const PauseSnapshot& snapshot, bool held);
        // time step: held direction, equip flight, save prompt
        void update(float dt, const PauseSnapshot& snapshot);

        // mouse input
        void select_cell(int cell, const PauseSnapshot& snapshot);
        void select_map_point(int point, const PauseSnapshot& snapshot);
        void select_floor(int floor, const PauseSnapshot& snapshot);
        // in a dungeon, switch between its map and the world map
        void switch_map(const PauseSnapshot& snapshot);
        void open_picker(int cell, const PauseSnapshot& snapshot);
        void close_picker();
        void equip_from_picker(int button);
        void go_to_screen(int screen);
        void open_quit();
        void choose(int choice);
        void accept(int choice);
        void cancel_quit();
        void close();

        void release(const MenuRelease& release);

        // what the view reads
        int screen = ScreenInventory;
        int cursor = 0;
        int map_point = -1;
        // map page is on the dungeon map, the default in a dungeon until the world map is picked
        bool dungeon_map = false;
        int floor = -1;
        bool picker = false;
        int picker_cell = -1;
        int quit_state = QuitNone;
        int quit_choice = PromptSave;
        // fade to title progress, 0 to 1
        float quit_fade = 0.0f;
        // item flying to a C button
        bool equipping = false;
        int equip_cell = -1;
        int equip_button = 0;
        // the player closed the menu
        bool closed = false;
        // set while the settings page is waiting for a key to bind
        bool settings_locked = false;

        // for the host: game commands and the settings page
        std::vector<PauseCommand> commands;
        SettingsHandler settings = nullptr;

    private:
        // keep cursor selections after the first open
        bool opened_before = false;
        bool press_inventory(MenuKey key, const PauseSnapshot& snapshot);
        bool press_map(MenuKey key, const PauseSnapshot& snapshot);
        bool press_quit(MenuKey key, const PauseSnapshot& snapshot);
        bool press_settings(MenuKey key);
        void set_screen(int next);
        void next_screen(int step);
        void start_equip(int button, const PauseSnapshot& snapshot);
        void move_cell(MenuKey key, const PauseSnapshot& snapshot);
        void fix_cursor(const PauseSnapshot& snapshot);
        void accept_choice(int choice);

        int preferred_col = 0;
        float quit_timer = 0.0f;
        bool quit_after_save = false;
        float equip_timer = 0.0f;
        int equip_slot = 0;
        MenuRepeater repeater;
    };

    // an item cell with something in it
    bool cell_filled(int cell, const PauseSnapshot& snapshot);
} // namespace recompui::pause
