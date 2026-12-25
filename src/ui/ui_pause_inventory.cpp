#include "ui_pause_view.h"
#include "ui_assets.h"

// Pause menu items and collection: cells, staff and heart.

namespace pause_view {
    // item images
    IconCache icons;

    std::string icon_src(int item) {
        if (item < 0 || item > 0xFF) {
            return "";
        }
        if (item >= 0x5A && item <= 0x65 && icons.hd_song_note) {
            return "?/pause/song_note";
        }
        if (!recompui::hd_item_src(item).empty()) {
            return recompui::hd_item_src(item);
        }
        if (icons.game[item].empty() && static_cast<size_t>(item) < icons.data.size() &&
            !icons.data[item].rgba.empty()) {
            char src[48];
            snprintf(src, sizeof(src), "?/pause/icon_%d_%02X", icons.serial++, item);
            icons.game[item] = src;
            const recompui::PauseIcon& icon = icons.data[item];
            recompui::queue_image_from_bytes_rgba32(src, icon.rgba, icon.width, icon.height);
        }
        return icons.game[item];
    }

    // The game sends its icons every time the menu opens, only changed ones (age gray out, TML's edits) get redrawn
    void load_icons(std::vector<recompui::PauseIcon>&& loaded) {
        loaded.resize(std::max(loaded.size(), icons.data.size()));
        for (size_t i = 0; i < loaded.size() && i < std::size(icons.game); i++) {
            bool same = i < icons.data.size() && icons.data[i].rgba == loaded[i].rgba;
            if (!same && !icons.game[i].empty()) {
                recompui::release_image(icons.game[i]);
                icons.game[i].clear();
            }
        }
        icons.data = std::move(loaded);
    }

    // cell for a spot in the model grid (ui_pause_model.cpp), or -1 for the empty ones under the collection
    int cell_index(int cursor) {
        int col = cursor % pause::cols;
        int row = cursor / pause::cols;
        if (col < 4) {
            return row * 4 + col;
        }
        if (row == 0) {
            return 8 + (col - 4);
        }
        return col == 5 ? 12 : col == 6 ? 13 : -1;
    }

    // kind is "well" for an item slot, or a collection class: "slot", "heart" or "song". Items and key items both sit
    // in wells.
    Rml::Element* make_cell(Rml::ElementDocument* doc, Rml::Element* parent, int left_dp, int top_dp, int width_dp,
                            int height_dp, const char* kind, Cell& cell) {
        Rml::ElementPtr root = doc->CreateElement("div");
        root->SetClass("cell", true);
        root->SetClass(kind, true);
        root->SetProperty("left", std::to_string(left_dp) + "dp");
        root->SetProperty("top", std::to_string(top_dp) + "dp");
        root->SetProperty("width", std::to_string(width_dp) + "dp");
        root->SetProperty("height", std::to_string(height_dp) + "dp");
        std::string k = kind;
        if (k == "well" || k == "slot") {
            Rml::ElementPtr bg = doc->CreateElement("img");
            bg->SetClass("well", true);
            bg->SetAttribute("src", recompui::image_src(k == "well" ? "pause/well.png" : "pause/well_small.png"));
            root->AppendChild(std::move(bg));
        } else if (k == "heart") {
            auto* socket = add_child(doc, root.get(), "img", "heart-socket");
            socket->SetAttribute("src", recompui::pause_heart_socket());
        }
        Rml::ElementPtr icon = doc->CreateElement("img");
        icon->SetClass("icon", true);
        // an img with nothing loaded draws as a white box
        icon->SetProperty("visibility", "hidden");
        cell.icon = root->AppendChild(std::move(icon));
        Rml::ElementPtr count = doc->CreateElement("div");
        count->SetClass("count", true);
        cell.count = root->AppendChild(std::move(count));
        Rml::ElementPtr badge = doc->CreateElement("div");
        badge->SetClass("badge", true);
        cell.badge = root->AppendChild(std::move(badge));
        if (k == "well") {
            Rml::ElementPtr flash = doc->CreateElement("div");
            flash->SetClass("flash", true);
            cell.flash = root->AppendChild(std::move(flash));
        }
        cell.root = parent->AppendChild(std::move(root));
        return cell.root;
    }

    // staff for the selected song: carved lines, a silver bead on the line for each note and its button underneath
    void make_staff(Rml::ElementDocument* doc, Rml::Element* parent) {
        add_child(doc, parent, "img", "staff-art")->SetAttribute("src", recompui::image_src("pause/staff.png"));
        add_child(doc, parent, "img", "clef")->SetAttribute("src", recompui::image_src("pause/clef.png"));
        for (int i = 0; i < staff_notes; i++) {
            Rml::Element* bead = add_child(doc, parent, "img", "bead");
            bead->SetAttribute("src", recompui::image_src("pause/note_bead.png"));
            ui.beads[i] = bead;
            Rml::Element* note = add_child(doc, parent, "div", "staff-note");
            note->SetProperty("left", std::to_string(note_left_dp + i * note_step_dp) + "dp");
            ui.notes[i] = note;
        }
    }

    // song 0 is Saria's, 1 Epona's, -1 leaves the staff empty
    void update_staff(int song) {
        using recomp::GameInput;
        static const GameInput melodies[2][staff_notes] = {
            { GameInput::C_DOWN, GameInput::C_RIGHT, GameInput::C_LEFT, GameInput::C_DOWN, GameInput::C_RIGHT,
              GameInput::C_LEFT },
            { GameInput::C_UP, GameInput::C_LEFT, GameInput::C_RIGHT, GameInput::C_UP, GameInput::C_LEFT,
              GameInput::C_RIGHT },
        };
        for (int i = 0; i < staff_notes; i++) {
            std::string text;
            if (song >= 0) {
                GameInput note = melodies[song][i];
                int pitch = note == GameInput::C_DOWN    ? 1
                            : note == GameInput::C_RIGHT ? 2
                            : note == GameInput::C_LEFT  ? 3
                                                         : 4;
                const char* fallback = pitch == 1 ? "\u25BC" : pitch == 2 ? "\u25B6" : pitch == 3 ? "\u25C0" : "\u25B2";
                text = recompui::bound_glyph(note, fallback);
                // C down on the bottom line, then up a line per button
                int line = 5 - pitch;
                ui.beads[i]->SetProperty("left", std::to_string(note_left_dp + i * note_step_dp) + "dp");
                ui.beads[i]->SetProperty("top", std::to_string(staff_top_dp + line * staff_gap_dp) + "dp");
            }
            ui.beads[i]->SetProperty("visibility", song >= 0 ? "visible" : "hidden");
            set_text(ui.notes[i], ui.note_text[i], text);
        }
    }

    void set_cell(Cell& cell, const std::string& src, const std::string& icon_class, const std::string& count,
                  const std::string& badge) {
        if (src != cell.icon_src) {
            cell.icon_src = src;
            cell.icon->SetAttribute("src", src);
            cell.icon->SetProperty("visibility", src.empty() ? "hidden" : "visible");
        }
        if (icon_class != cell.icon_class) {
            if (!cell.icon_class.empty()) {
                cell.icon->SetClass(cell.icon_class, false);
            }
            if (!icon_class.empty()) {
                cell.icon->SetClass(icon_class, true);
            }
            cell.icon_class = icon_class;
        }
        set_text(cell.count, cell.count_text, count);
        set_text(cell.badge, cell.badge_text, badge);
    }

    // cell contents, and the name of the one under the cursor
    std::string update_cells(const PauseState& s) {
        static const recomp::GameInput c_inputs[3] = { recomp::GameInput::C_LEFT, recomp::GameInput::C_DOWN,
                                                       recomp::GameInput::C_RIGHT };
        int selected = cell_index(s.screen_cursor);
        std::string selected_name;

        for (int row = 0; row < 2; row++) {
            for (int col = 0; col < 4; col++) {
                int slot = item_slots[row][col];
                uint8_t item = s.items[slot];
                std::string src;
                std::string count;
                std::string badge;
                if (item != 0xFF) {
                    src = icon_src(item);
                    // Bombchus, Deku Sticks and Deku Nuts
                    if (slot >= 8 && slot <= 10) {
                        count = std::to_string(s.ammo[slot]);
                    }
                    for (int b = 0; b < 3; b++) {
                        if (s.c_button_slots[b] == slot && s.button_items[b + 1] == item) {
                            badge = recompui::bound_glyph(c_inputs[b], "C");
                        }
                    }
                }
                int index = row * 4 + col;
                set_cell(ui.cells[index], src, "", count, badge);
                // green when full and gray when empty, like the game
                int state = count.empty() ? 0 : s.ammo_state[slot];
                ui.cells[index].count->SetClass("full", state == 1);
                ui.cells[index].count->SetClass("empty", state == 2);
                if (index == selected && item != 0xFF) {
                    selected_name = item_name(item);
                }
            }
        }

        // the Soul-Charged Sword is the bullet bag upgrade at level 2, and only it is shown here
        uint32_t sword = (s.upgrades >> 14) & 7;
        int pieces = std::min(static_cast<int>(s.quest_items >> 28), 4);
        ui.cells[11].root->SetClass("complete", pieces == 4);
        struct Entry {
            int item;
            bool owned;
        } entries[6] = {
            { 0x48, sword >= 2 },
            { 0x70, (s.quest_items & (1u << 22)) != 0 },
            { 0x6F, (s.quest_items & (1u << 21)) != 0 },
            { recompui::pause_heart_mask(pieces), pieces != 0 },
            { 0x62, (s.quest_items & (1u << 14)) != 0 },
            { 0x61, (s.quest_items & (1u << 13)) != 0 },
        };
        for (int i = 0; i < 6; i++) {
            std::string src;
            if (entries[i].owned) {
                src = i >= 4 ? recompui::image_src("pause/song_note.png") : icon_src(entries[i].item);
            }
            set_cell(ui.cells[8 + i], src, "", "", "");
            if (8 + i == selected && entries[i].owned) {
                selected_name = i == 3 ? "Piece of Heart " + std::to_string(pieces) + "/4" : item_name(entries[i].item);
            }
        }
        update_staff(selected == 12 && entries[4].owned ? 0 : selected == 13 && entries[5].owned ? 1 : -1);
        return selected_name;
    }

    // model grid spot for the cell at that index
    int cursor_of_cell(int i) {
        if (i < 8) {
            return (i / 4) * pause::cols + i % 4;
        }
        if (i < 12) {
            return 4 + (i - 8);
        }
        return pause::cols + (i == 12 ? 5 : 6);
    }
} // namespace pause_view
