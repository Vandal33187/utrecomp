#include "ui_launcher_view.h"
#include "librecomp/game.hpp"
#include "recomp_input.h"

// Front end screen text.

namespace launcher_view {
    std::vector<Selectable> build_sels;

    namespace {
        // something pickable: the pointer moves the selection onto it and a click picks it
        std::string option(const char* action, const char* label) {
            std::string index = std::to_string(build_sels.size());
            build_sels.push_back({ action });
            return std::string("<div class=\"title-option sel\" fe-click=\"") + action + "\" fe-hover=\"" + index +
                   "\"><div class=\"caption\">" + label + "</div></div>";
        }
    } // namespace

    std::string hints_rml() {
        return prompt_rml(recompui::bound_glyph(recomp::GameInput::ACCEPT_MENU, "Enter"), "Select");
    }

    std::string screen_rml() {
        build_sels.clear();
        std::string out;
        bool ready = fe.screen == Screen::Menu;
        if (!ready) {
            out += "<div class=\"rom-help\">Choose the Ultimate Trial 1.2.3 ROM to play.</div>";
        }
        out += "<div class=\"title-row choices\">";
        out += ready ? option("play", "Play") : option("rom", "Select ROM");
        out += option("settings", "Settings");
        out += option("mods", "Mods");
        out += option("quit", "Quit");
        out += "</div><div class=\"version\">v" + recomp::get_project_version().to_string() + "</div>";
        return out;
    }
} // namespace launcher_view
