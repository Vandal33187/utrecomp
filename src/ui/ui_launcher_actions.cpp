#include "ui_launcher_view.h"

// What the front end choices do.

namespace launcher_view {

    void do_action(const std::string& action) {
        // from ":name" or ":name:arg"
        std::string a = action.substr(action.empty() ? 0 : 1);
        std::string arg;
        size_t colon = a.find(':');
        if (colon != std::string::npos) {
            arg = a.substr(colon + 1);
            a = a.substr(0, colon);
        }

        using recompui::UiSound;
        if (a == "hover") {
            int index = std::atoi(arg.c_str());
            if (index != fe.sel && index >= 0 && index < static_cast<int>(fe.sels.size()) && fe.sels[index].enabled) {
                fe.sel = index;
                recompui::play_ui_sound(UiSound::Move);
            }
        } else if (a == "accept") {
            // from keyboard or controller, picks whatever's selected
            if (fe.sel >= 0 && fe.sel < static_cast<int>(fe.sels.size())) {
                const Selectable& picked = fe.sels[fe.sel];
                do_action(picked.enabled ? ":" + picked.action : ":disabled");
            }
        } else if (a == "disabled") {
            recompui::play_ui_sound(UiSound::Error);
        } else if (a == "title") {
            if (rom_valid && fe.scene_seen) {
                recompui::play_ui_sound(UiSound::Accept);
                set_screen(Screen::Menu);
            }
        } else if (a == "rom") {
            recompui::play_ui_sound(UiSound::Accept);
            select_rom();
        } else if (a == "play") {
            recompui::play_ui_sound(UiSound::Accept);
            fe.file = 0;
            set_screen(Screen::Files, 0);
        } else if (a == "settings") {
            recompui::play_ui_sound(UiSound::Accept);
            recompui::open_settings();
        } else if (a == "quit") {
            recompui::play_ui_sound(UiSound::Accept);
            ultramodern::quit();
        } else if (a == "file") {
            int index = std::clamp(std::atoi(arg.c_str()), 0, 2);
            recompui::play_ui_sound(UiSound::Accept);
            if (fe.screen == Screen::CopyTo) {
                recompui::frontend_request(recompui::FrontendRequest::Copy, fe.file, index);
                fe.file = index;
                set_screen(Screen::Files, index);
            } else if (fe.shown.files[index].occupied) {
                fe.file = index;
                set_screen(Screen::FileMenu, 0);
            } else {
                start_name_entry(index);
            }
        } else if (a == "load") {
            fe.load_sent = std::chrono::steady_clock::now();
            recompui::play_ui_sound(UiSound::Accept);
            recompui::frontend_request(recompui::FrontendRequest::Load, fe.file);
        } else if (a == "copy") {
            recompui::play_ui_sound(UiSound::Accept);
            set_screen(Screen::CopyTo, 0);
        } else if (a == "erase") {
            recompui::play_ui_sound(UiSound::Accept);
            set_screen(Screen::EraseConfirm, 0);
        } else if (a == "erase_yes") {
            recompui::play_ui_sound(UiSound::Accept);
            recompui::frontend_request(recompui::FrontendRequest::Erase, fe.file);
            set_screen(Screen::Files, fe.file);
        } else if (a == "back") {
            recompui::play_ui_sound(UiSound::Back);
            if (fe.screen == Screen::EraseConfirm) {
                set_screen(Screen::FileMenu, 2);
            } else {
                set_screen(Screen::Files, fe.file);
            }
        } else if (a == "key") {
            if (!arg.empty() && static_cast<int>(fe.name.size()) < name_length) {
                fe.name += arg[0];
                if (std::isalpha(static_cast<unsigned char>(arg[0]))) {
                    fe.shift = false;
                }
                fe.dirty = true;
                recompui::play_ui_sound(UiSound::Page);
            } else {
                recompui::play_ui_sound(UiSound::Error);
            }
        } else if (a == "space") {
            if (!fe.name.empty() && static_cast<int>(fe.name.size()) < name_length) {
                fe.name += ' ';
                fe.dirty = true;
                recompui::play_ui_sound(UiSound::Page);
            } else {
                recompui::play_ui_sound(UiSound::Error);
            }
        } else if (a == "delete") {
            if (!fe.name.empty()) {
                fe.name.pop_back();
                // back to the start, which gets a capital again
                if (fe.name.empty() && !fe.caps) {
                    fe.shift = true;
                }
                fe.dirty = true;
                recompui::play_ui_sound(UiSound::Page);
            } else {
                recompui::play_ui_sound(UiSound::Error);
            }
        } else if (a == "shift") {
            // with caps lock on, shift turns it off
            fe.shift = !fe.shift && !fe.caps;
            fe.caps = false;
            fe.dirty = true;
            recompui::play_ui_sound(UiSound::Page);
        } else if (a == "caps") {
            fe.caps = !fe.caps;
            fe.shift = false;
            fe.dirty = true;
            recompui::play_ui_sound(UiSound::Page);
        } else if (a == "done") {
            std::string trimmed = fe.name;
            while (!trimmed.empty() && trimmed.back() == ' ') {
                trimmed.pop_back();
            }
            if (!trimmed.empty()) {
                recompui::play_ui_sound(UiSound::Accept);
                send_new_file();
                set_screen(Screen::Files, fe.file);
            } else {
                recompui::play_ui_sound(UiSound::Error);
            }
        } else if (a == "escape") {
            if (fe.screen != Screen::Title) {
                recompui::play_ui_sound(UiSound::Back);
            }
            switch (fe.screen) {
                case Screen::Title: break;
                case Screen::Menu: set_screen(Screen::Title); break;
                case Screen::Files: set_screen(Screen::Menu, 0); break;
                case Screen::FileMenu: set_screen(Screen::Files, fe.file); break;
                case Screen::Name: set_screen(Screen::Files, fe.file); break;
                case Screen::CopyTo: set_screen(Screen::FileMenu, 1); break;
                case Screen::EraseConfirm: set_screen(Screen::FileMenu, 2); break;
            }
        }
    }

    // Patching and checking a ROM takes a while, so it runs on its own thread and leaves the outcome in rom_result for
    // update_frontend to show.
    void check_rom(std::filesystem::path path) {
        std::string message = tml::import_rom(path, supported_games[0].game_id);
        std::lock_guard lock{ rom_result.mutex };
        rom_result.valid = message.empty();
        rom_result.message = std::move(message);
        rom_result.ready = true;
        rom_busy = false;
    }

    void pick_rom(const std::filesystem::path& path) {
        if (rom_busy.exchange(true)) {
            return;
        }
        if (rom_thread.joinable()) {
            rom_thread.join();
        }
        rom_thread = std::thread(check_rom, path);
    }

    void select_rom() {
        if (rom_busy) {
            return;
        }
        // the dialog callback can come from another thread, so it only passes the path along
        tml::open_file_dialog([](bool success, const std::filesystem::path& path) {
            if (success) {
                pick_rom(path);
                return;
            }
            std::lock_guard lock{ rom_result.mutex };
            rom_result.valid = false;
            rom_result.message = tml::no_rom_selected;
            rom_result.ready = true;
        });
    }
} // namespace launcher_view
