#pragma once

#include <string_view>

// The game's name and the art of its menus
namespace game {
    constexpr std::string_view program_name = "Ultimate Trial: Recompiled";

    constexpr const char* logo = "ut/logo.png";
    constexpr const char* logo_shadow = "ut/logo_shadow.png";
    constexpr const char* ui_theme = "pause/theme.rcss";
    constexpr const char* settings_board = "pause/slab.png";
    constexpr const char* prompt_art = "pause/prompt.png";
} // namespace game
