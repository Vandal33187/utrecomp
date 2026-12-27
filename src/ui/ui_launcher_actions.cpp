#include "ui_launcher_view.h"
#include "../ut/menu.h"
#include "../ut/settings.h"

// What the front end choices do.

namespace launcher_view {

    // action is ":name"
    void do_action(const std::string& action) {
        std::string a = action.substr(action.empty() ? 0 : 1);
        if (a == "accept") {
            // from keyboard or controller, picks whatever's selected
            if (fe.sel >= 0 && fe.sel < static_cast<int>(fe.sels.size())) {
                do_action(":" + fe.sels[fe.sel].action);
            }
        } else if (a == "rom") {
            ut::post(ut::choose_rom);
        } else if (a == "play") {
            ut::post(ut::start_game);
        } else if (a == "settings") {
            recompui::open_settings();
        } else if (a == "mods") {
            recompui::open_overlay(ut::tab_mods);
        } else if (a == "quit") {
            ut::post(ut::quit);
        }
    }
} // namespace launcher_view
