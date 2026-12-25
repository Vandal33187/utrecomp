#pragma once

#include <cstdint>
#include <string_view>

// The game's names, patch, ROM layout and art. Its GameEntry is in src/main/game_tml.cpp.
namespace game {
    constexpr std::u8string_view program_id = u8"TMLRecompiled";
    constexpr std::string_view program_name = "The Missing Link: Recompiled";

    constexpr const char* patch_file = "tml.bps";
    constexpr uint32_t dmadata_rom = 0x12F70;
    constexpr const char* file_art = "frontend/files/";

    constexpr const char* missing_patch = "The Missing Link patch (tml.bps) is missing from the game's assets.";
    constexpr const char* bad_patch = "Failed to apply The Missing Link patch to this ROM.";
    constexpr const char* wrong_rom = "This ROM is not the correct game.\nSelect an NTSC 1.0 Ocarina of Time ROM.";
    constexpr const char* other_version =
        "This is a different version of The Missing Link.\nSelect an NTSC 1.0 Ocarina of Time ROM instead.";
    constexpr const char* no_rom_selected =
        "No ROM was selected.\nThe Missing Link needs an NTSC 1.0 Ocarina of Time ROM to play. Choose Select ROM to "
        "pick one.";

    constexpr float hud_rupee_dp = 32.0f;
    constexpr const char* ui_theme = "pause/theme.rcss";
    constexpr const char* settings_board = "pause/slab.png";
    constexpr const char* prompt_art = "pause/prompt.png";
    constexpr const char* slot_art = "hud/slot_";

    constexpr uint32_t rand_state = 0x801344C0;
} // namespace game
