#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>
#include <filesystem>

#include "game_info.h"

namespace tml {
    // lays every file out at its vrom address, the game's GameEntry decompression routine
    std::vector<uint8_t> decompress_rom(std::span<const uint8_t> compressed_rom);
    // A ROM file as the game sees it, by vrom start, decompressed if needed. recomp::get_rom() is the ROM as loaded,
    // still compressed. Empty if there's no such file.
    std::vector<uint8_t> rom_file(std::span<const uint8_t> rom, uint32_t vrom_start);

    // loads the title music and appends its silent stand-in sequence to the ROM, see src/game/title_music.cpp
    void add_title_music();
    // adds the title music to a chunk of the game's audio (left and right floats at output_rate) while the title
    // sequence plays, called from the audio thread
    void mix_title_music(float* out, size_t frame_count, uint32_t output_rate);

    enum class RomPatchResult {
        NotBase,
        Patched,
        MissingPatch,
        BadPatch,
    };

    // if rom_path is the rom the bundled patch (game::patch_file) expects, writes the patched rom to out_path
    RomPatchResult patch_base_rom(const std::filesystem::path& rom_path, const std::filesystem::path& out_path);

    // imports a supported ROM into the app data directory. Empty result means success.
    std::string import_rom(const std::filesystem::path& path, std::u8string& game_id);

    // shown when the ROM picker is cancelled
    inline constexpr const char* no_rom_selected = game::no_rom_selected;
}; // namespace tml
