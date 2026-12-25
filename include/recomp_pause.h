#pragma once

#include <cstdint>
#include <vector>

#include "SDL.h"

#include "recomp_map.h"

// Pause menu. It lives entirely in the UI: the game isn't told it's paused, it just stops updating while the menu
// is open (see src/game/ui_bridge.cpp). The menu gets a copy of the save data and map state, and changes things
// through commands.
namespace recompui {
    // game state, read from memory every frame the menu is open
    struct PauseSnapshot {
        // from gSaveContext
        uint8_t button_items[4] = {}; // B, C left, C down, C right
        uint8_t c_button_slots[3] = {};
        uint8_t items[24] = {};
        int8_t ammo[16] = {};
        // how each slot's count is drawn: 1 full, 2 empty
        uint8_t ammo_state[16] = {};
        uint32_t upgrades = 0;
        uint32_t quest_items = 0;
        // WorldMapPointState for each point: 0 not seen yet, 1 seen, 2 Link is there
        uint8_t world_map_points[12] = {};
        // dungeon Link is in
        DungeonMap dungeon;
    };

    struct PauseIcon {
        uint32_t width = 0;
        uint32_t height = 0;
        std::vector<char> rgba;
    };

    // Game textures read from the ROM at startup: every gItemIcons entry, and TML's world map
    struct PauseImages {
        std::vector<PauseIcon> icons;
        PauseIcon world_map;
    };

    // menu commands for the game
    enum class PauseCommandKind : uint32_t {
        None,
        Equip, // a: the item's slot, b: C left, down or right (0 to 2)
        Save,
        Quit,  // back to the title screen
        Close, // menu was closed
    };

    struct PauseCommand {
        PauseCommandKind kind = PauseCommandKind::None;
        uint32_t a = 0;
        uint32_t b = 0;
    };

    void init_pause();
    void update_pause();

    // menu is open, the game doesn't update meanwhile
    bool pause_menu_open();
    // the game requests the menu on Start, false if it's a bad moment
    bool request_pause_menu();
    // menu is on screen, the HUD shows its buttons at full opacity behind it
    bool pause_menu_visible();

    void set_pause_snapshot(const PauseSnapshot& snapshot);
    void set_pause_images(PauseImages&& images);
    // oldest command the game hasn't taken yet
    bool take_pause_command(PauseCommand& command);

    // called by the UI loop with keyboard and controller events, returns whether the menu used it
    bool pause_event(const SDL_Event& event);
} // namespace recompui
