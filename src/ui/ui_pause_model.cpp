#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "recomp_settings.h"
#include "ui_pause_model.h"

namespace recompui::pause {
    // only the six places TML uses are on the map
    const float world_map_point_x[world_map_points] = { 0.0f, 0.0f, 0.3165f, 0.0f,    0.4514f, 0.6594f,
                                                        0.0f, 0.0f, 0.5765f, 0.5554f, 0.6285f, 0.0f };
    const float world_map_point_y[world_map_points] = { 0.0f, 0.0f, 0.481f, 0.0f,   0.425f, 0.450f,
                                                        0.0f, 0.0f, 0.612f, 0.288f, 0.850f, 0.0f };

    namespace {
        // gSaveContext quest item bits and the sword upgrade
        constexpr uint32_t quest_song_epona = 13;
        constexpr uint32_t quest_song_saria = 14;
        constexpr uint32_t quest_stone_of_agony = 21;
        constexpr uint32_t quest_gerudos_card = 22;
        constexpr uint32_t quest_heart_pieces_shift = 28;
        constexpr uint32_t upgrade_bullet_bag_shift = 14;
        constexpr uint32_t upgrade_mask = 7;
        constexpr uint8_t item_none = 0xFF;
        constexpr uint8_t item_sold_out = 0x2C;
        constexpr uint8_t state_hide = 0;

        bool has_quest_item(const PauseSnapshot& s, uint32_t bit) {
            return (s.quest_items & (1u << bit)) != 0;
        }

        // collection cells in columns 4 to 7: key items and the heart along row 0, songs under the middle two
        bool collection_owned(const PauseSnapshot& s, int col, int row) {
            if (row == 0) {
                if (col == 0) {
                    // the bullet bag upgrade at level 2 is TML's Soul-Charged Sword
                    return ((s.upgrades >> upgrade_bullet_bag_shift) & upgrade_mask) >= 2;
                }
                if (col == 1) {
                    return has_quest_item(s, quest_gerudos_card);
                }
                if (col == 2) {
                    return has_quest_item(s, quest_stone_of_agony);
                }
                return (s.quest_items >> quest_heart_pieces_shift) != 0;
            }
            if (col == 1) {
                return has_quest_item(s, quest_song_saria);
            }
            if (col == 2) {
                return has_quest_item(s, quest_song_epona);
            }
            return false;
        }

        int cell_of(int col, int row) {
            return row * cols + col;
        }

        // where Link is, or else the first visible one
        int first_map_point(const PauseSnapshot& s) {
            int first = -1;
            for (int i = 0; i < world_map_points; i++) {
                if (s.world_map_points[i] == 2) {
                    return i;
                }
                if (first == -1 && s.world_map_points[i] != state_hide) {
                    first = i;
                }
            }
            return first;
        }

        // nearest visible point in the pushed direction, straight ahead weighted over off to the side
        int next_map_point_dir(const PauseSnapshot& s, int point, MenuKey key) {
            int best = point;
            float best_cost = 1e9f;
            for (int p = 0; p < world_map_points; p++) {
                if (p == point || s.world_map_points[p] == state_hide) {
                    continue;
                }
                // the places sit close together across the wide picture
                float dx = (world_map_point_x[p] - world_map_point_x[point]) * 1.42f;
                float dy = world_map_point_y[p] - world_map_point_y[point];
                float along;
                float across;
                if (key == MenuKey::Left || key == MenuKey::Right) {
                    along = key == MenuKey::Right ? dx : -dx;
                    across = std::abs(dy);
                } else {
                    // y goes down the image
                    along = key == MenuKey::Down ? dy : -dy;
                    across = std::abs(dx);
                }
                if (along <= 0.0f) {
                    continue;
                }
                float cost = along + across * 2.0f;
                if (cost < best_cost) {
                    best_cost = cost;
                    best = p;
                }
            }
            return best;
        }

        bool in_dungeon(const PauseSnapshot& s) {
            return s.dungeon.scene >= 0;
        }

        // next visible floor up (-1) or down (1) from floor, or floor itself
        int next_floor(const PauseSnapshot& s, int floor, int step) {
            for (int f = floor + step; f >= 0 && f < dungeon_floors; f += step) {
                if (s.dungeon.floor_shown(f)) {
                    return f;
                }
            }
            return floor;
        }

        // Link's floor, or the highest visible one, -1 for none
        int first_floor(const PauseSnapshot& s) {
            if (s.dungeon.floor_shown(s.dungeon.link_floor)) {
                return s.dungeon.link_floor;
            }
            return next_floor(s, -1, 1);
        }

        bool is_direction(MenuKey key) {
            return key == MenuKey::Up || key == MenuKey::Down || key == MenuKey::Left || key == MenuKey::Right;
        }
    } // namespace

    bool cell_filled(int cell, const PauseSnapshot& s) {
        int col = cell % cols;
        int row = cell / cols;
        if (col < 4) {
            return row < 2 && s.items[item_slots[row][col]] != item_none;
        }
        return collection_owned(s, col - 4, row);
    }

    // Keep the item selection when reopening. Settings reopens on the inventory. The map page opens where Link is, in a
    // dungeon on the dungeon map and his floor.
    void Model::open(const PauseSnapshot& s) {
        if (!opened_before) {
            cursor = 0;
            preferred_col = 0;
        }
        if (!opened_before || screen == ScreenSettings) {
            screen = ScreenInventory;
        }
        fix_cursor(s);
        map_point = first_map_point(s);
        dungeon_map = in_dungeon(s);
        opened_before = true;
        floor = first_floor(s);
        picker = false;
        picker_cell = -1;
        quit_state = QuitNone;
        quit_choice = PromptSave;
        quit_fade = 0.0f;
        equipping = false;
        closed = false;
        commands.clear();
        repeater.release(true, true);
    }

    void Model::fix_cursor(const PauseSnapshot& s) {
        if (cell_filled(cursor, s)) {
            return;
        }
        for (int i = 0; i < cols * rows; i++) {
            if (cell_filled(i, s)) {
                cursor = i;
                return;
            }
        }
    }

    // Closest filled cell. Left and right cross both sides, trying the cell's own row first and then the nearest others.
    // Up and down stay on the items or the collection, in the last column moved to when it's there.
    void Model::move_cell(MenuKey key, const PauseSnapshot& s) {
        int col = cursor % cols;
        int row = cursor / cols;
        int best = -1;

        if (key == MenuKey::Left || key == MenuKey::Right) {
            int step = key == MenuKey::Left ? -1 : 1;
            int best_dist = 99;
            for (int d = 0; d < rows && best < 0; d++) {
                int candidates[2] = { row - d, row + d };
                for (int k = 0; k < (d == 0 ? 1 : 2); k++) {
                    int r = candidates[k];
                    if (r < 0 || r >= rows) {
                        continue;
                    }
                    for (int c = col + step; c >= 0 && c < cols; c += step) {
                        if (cell_filled(cell_of(c, r), s)) {
                            int dist = std::abs(c - col);
                            if (dist < best_dist) {
                                best = cell_of(c, r);
                                best_dist = dist;
                            }
                            break;
                        }
                    }
                }
            }
        } else {
            int target = (preferred_col < 4) == (col < 4) ? preferred_col : col;
            int best_dist = 999;
            int step = key == MenuKey::Up ? -1 : 1;
            for (int r = row + step; r >= 0 && r < rows && best < 0; r += step) {
                for (int c = col < 4 ? 0 : 4; c < (col < 4 ? 4 : cols); c++) {
                    int dist = std::abs(c - target) * 8 + std::abs(c - col);
                    if (cell_filled(cell_of(c, r), s) && dist < best_dist) {
                        best = cell_of(c, r);
                        best_dist = dist;
                    }
                }
            }
        }

        if (best >= 0) {
            cursor = best;
            if (key == MenuKey::Left || key == MenuKey::Right) {
                preferred_col = cursor % cols;
            }
            play_ui_sound(UiSound::Move);
        }
    }

    void Model::set_screen(int next) {
        if (next == screen || next < 0 || next >= ScreenCount) {
            return;
        }
        play_ui_sound(next == (screen + 1) % ScreenCount ? UiSound::ScrollRight : UiSound::ScrollLeft);
        screen = next;
        picker = false;
        repeater.release(true, true);
    }

    // pages wrap
    void Model::next_screen(int step) {
        set_screen((screen + step + ScreenCount) % ScreenCount);
    }

    void Model::start_equip(int button, const PauseSnapshot& s) {
        int col = cursor % cols;
        int row = cursor / cols;
        if (col >= 4 || row >= 2) {
            return;
        }
        uint8_t slot = item_slots[row][col];
        uint8_t item = s.items[slot];
        if (item == item_none || item == item_sold_out) {
            play_ui_sound(UiSound::Error);
            return;
        }
        play_ui_sound(UiSound::Accept);
        equipping = true;
        equip_timer = 0.0f;
        equip_cell = cursor;
        equip_button = button;
        equip_slot = slot;
        picker = false;
    }

    bool Model::press_inventory(MenuKey key, const PauseSnapshot& s) {
        if (picker) {
            // anything but a pick closes it, B only that
            if (key == MenuKey::Back) {
                close_picker();
                play_ui_sound(UiSound::Back);
                return true;
            }
            if (is_direction(key) || key == MenuKey::Page || key == MenuKey::PrevTab || key == MenuKey::NextTab) {
                close_picker();
            }
        }
        switch (key) {
            case MenuKey::Up:
            case MenuKey::Down:
            case MenuKey::Left:
            case MenuKey::Right: move_cell(key, s); return true;
            case MenuKey::CLeft: start_equip(0, s); return true;
            case MenuKey::CDown: start_equip(1, s); return true;
            case MenuKey::CRight: start_equip(2, s); return true;
            default: return false;
        }
    }

    bool Model::press_map(MenuKey key, const PauseSnapshot& s) {
        if (key == MenuKey::Accept && in_dungeon(s)) {
            switch_map(s);
            return true;
        }
        if (dungeon_map) {
            if ((key == MenuKey::Up || key == MenuKey::Down) && floor >= 0) {
                int next = next_floor(s, floor, key == MenuKey::Up ? -1 : 1);
                if (next != floor) {
                    floor = next;
                    play_ui_sound(UiSound::Move);
                }
            }
            return is_direction(key);
        }
        if (!is_direction(key) || map_point < 0) {
            return false;
        }
        int next = next_map_point_dir(s, map_point, key);
        if (next != map_point) {
            map_point = next;
            play_ui_sound(UiSound::Move);
        }
        return true;
    }

    bool Model::press_settings(MenuKey key) {
        if (settings_locked || settings == nullptr) {
            return true;
        }
        if (settings(key)) {
            return true;
        }
        // L on the first category goes back to the map
        if (key == MenuKey::PrevTab) {
            set_screen(ScreenMap);
        }
        return true;
    }

    void Model::accept_choice(int choice) {
        quit_choice = choice;
        if (choice == PromptCancel) {
            cancel_quit();
            return;
        }
        commands.push_back({ PauseCommandKind::Save });
        quit_after_save = choice == PromptSaveQuit;
        quit_state = QuitSaved;
        quit_timer = 0.0f;
    }

    // B asks whether to save, save and quit to title, or neither
    bool Model::press_quit(MenuKey key, const PauseSnapshot&) {
        if (quit_state == QuitAsking) {
            if (key == MenuKey::Left || key == MenuKey::Right) {
                quit_choice = (quit_choice + (key == MenuKey::Right ? 1 : PromptCount - 1)) % PromptCount;
                play_ui_sound(UiSound::Move);
            } else if (key == MenuKey::Accept) {
                accept_choice(quit_choice);
            } else if (key == MenuKey::Back || key == MenuKey::Start) {
                cancel_quit();
            }
        } else if (quit_state == QuitSaved && key == MenuKey::Accept) {
            // skip the wait
            quit_timer = saved_time;
        }
        return true;
    }

    bool Model::press(MenuKey key, const PauseSnapshot& s, bool held) {
        if (equipping || quit_state == QuitFading) {
            return true;
        }
        if (quit_state != QuitNone) {
            return press_quit(key, s);
        }
        // the settings page may be waiting for a key to bind, then it gets all input
        if (screen == ScreenSettings && settings_locked) {
            return true;
        }
        if (key == MenuKey::Start) {
            close();
            return true;
        }
        // Z pages left and R right, like on the N64
        if (screen == ScreenSettings) {
            if (key == MenuKey::Page) {
                next_screen(-1);
                return true;
            }
            if (held && is_direction(key)) {
                repeater.hold(key, std::chrono::steady_clock::now());
            }
            return press_settings(key);
        }
        if (key == MenuKey::Back && !picker) {
            open_quit();
            return true;
        }
        if (key == MenuKey::NextTab) {
            next_screen(1);
            return true;
        }
        if (key == MenuKey::Page || key == MenuKey::PrevTab) {
            next_screen(-1);
            return true;
        }
        bool used = screen == ScreenInventory ? press_inventory(key, s) : press_map(key, s);
        if (used && held && is_direction(key)) {
            repeater.hold(key, std::chrono::steady_clock::now());
        }
        return used;
    }

    void Model::release(const MenuRelease& r) {
        repeater.release(r.horizontal, r.vertical);
    }

    void Model::update(float dt, const PauseSnapshot& s) {
        if (screen == ScreenInventory) {
            fix_cursor(s);
        } else if (screen == ScreenMap) {
            if (map_point < 0 || s.world_map_points[map_point] == state_hide) {
                map_point = first_map_point(s);
            }
            if (!s.dungeon.floor_shown(floor)) {
                floor = first_floor(s);
            }
            dungeon_map = dungeon_map && in_dungeon(s);
        }

        // held direction keeps moving
        if (std::optional<MenuKey> key = repeater.poll(std::chrono::steady_clock::now())) {
            if (screen == ScreenInventory && quit_state == QuitNone && !equipping) {
                press_inventory(*key, s);
            } else if (screen == ScreenMap && quit_state == QuitNone) {
                press_map(*key, s);
            } else if (screen == ScreenSettings && !settings_locked) {
                press_settings(*key);
            }
        }

        if (equipping) {
            equip_timer += dt;
            if (equip_timer >= equip_time) {
                equipping = false;
                commands.push_back({ PauseCommandKind::Equip, static_cast<uint32_t>(equip_slot),
                                     static_cast<uint32_t>(equip_button) });
            }
        }

        if (quit_state == QuitSaved) {
            quit_timer += dt;
            if (quit_timer >= saved_time) {
                quit_timer = 0.0f;
                if (quit_after_save) {
                    quit_state = QuitFading;
                } else {
                    // like the game's, saving closes the menu
                    close();
                }
            }
        } else if (quit_state == QuitFading) {
            quit_timer += dt;
            quit_fade = std::min(quit_timer / fade_time, 1.0f);
            if (quit_timer >= fade_time) {
                quit_state = QuitNone;
                quit_fade = 0.0f;
                commands.push_back({ PauseCommandKind::Quit });
                closed = true;
            }
        }
    }

    void Model::select_cell(int cell, const PauseSnapshot& s) {
        if (screen != ScreenInventory || picker || equipping || quit_state != QuitNone) {
            return;
        }
        if (cell < 0 || cell >= cols * rows || cell == cursor || !cell_filled(cell, s)) {
            return;
        }
        cursor = cell;
        preferred_col = cell % cols;
        play_ui_sound(UiSound::Move);
    }

    void Model::select_map_point(int point, const PauseSnapshot& s) {
        if (screen != ScreenMap || dungeon_map || quit_state != QuitNone) {
            return;
        }
        if (point < 0 || point >= world_map_points || point == map_point || s.world_map_points[point] == state_hide) {
            return;
        }
        map_point = point;
        play_ui_sound(UiSound::Move);
    }

    void Model::select_floor(int next, const PauseSnapshot& s) {
        if (screen != ScreenMap || !dungeon_map || quit_state != QuitNone || next == floor ||
            !s.dungeon.floor_shown(next)) {
            return;
        }
        floor = next;
        play_ui_sound(UiSound::Move);
    }

    void Model::switch_map(const PauseSnapshot& s) {
        if (screen != ScreenMap || quit_state != QuitNone || !in_dungeon(s)) {
            return;
        }
        dungeon_map = !dungeon_map;
        repeater.release(true, true);
        play_ui_sound(UiSound::Page);
    }

    void Model::open_picker(int cell, const PauseSnapshot& s) {
        int col = cell % cols;
        if (screen != ScreenInventory || equipping || quit_state != QuitNone || col >= 4 || cell >= cols * rows ||
            !cell_filled(cell, s)) {
            return;
        }
        cursor = cell;
        preferred_col = col;
        picker = true;
        picker_cell = cell;
        play_ui_sound(UiSound::Accept);
    }

    void Model::close_picker() {
        picker = false;
    }

    void Model::equip_from_picker(int button) {
        if (!picker || equipping) {
            return;
        }
        // the cursor is on the cell the picker was opened for, and the picker checked it had an item when it opened
        cursor = picker_cell;
        equip_slot = item_slots[cursor / cols][cursor % cols];
        equipping = true;
        equip_timer = 0.0f;
        equip_cell = cursor;
        equip_button = button;
        picker = false;
        play_ui_sound(UiSound::Accept);
    }

    void Model::go_to_screen(int next) {
        if (equipping || quit_state != QuitNone) {
            return;
        }
        set_screen(next);
    }

    void Model::open_quit() {
        if (equipping || quit_state != QuitNone || screen == ScreenSettings) {
            return;
        }
        quit_state = QuitAsking;
        quit_choice = PromptSave;
        picker = false;
        repeater.release(true, true);
        play_ui_sound(UiSound::Accept);
    }

    void Model::choose(int choice) {
        if (quit_state == QuitAsking && choice >= 0 && choice < PromptCount && choice != quit_choice) {
            quit_choice = choice;
            play_ui_sound(UiSound::Move);
        }
    }

    void Model::accept(int choice) {
        if (quit_state == QuitAsking && choice >= 0 && choice < PromptCount) {
            accept_choice(choice);
        }
    }

    void Model::cancel_quit() {
        if (quit_state == QuitAsking) {
            quit_state = QuitNone;
            play_ui_sound(UiSound::Back);
        }
    }

    void Model::close() {
        if (equipping || quit_state == QuitFading) {
            return;
        }
        closed = true;
        picker = false;
        quit_state = QuitNone;
        // the game plays the close sound and restores world sound
        commands.push_back({ PauseCommandKind::Close });
    }
} // namespace recompui::pause
