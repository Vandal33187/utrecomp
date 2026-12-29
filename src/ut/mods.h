#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "librecomp/mods.hpp"

// Mods in the format of Zelda 64: Recompiled: .nrm files (code) and .rtz files (texture packs) in the "mods" folder next
// to the saves
namespace ut {
    inline const std::string mod_game_id = "ultimate_trial";

    struct Mod {
        recomp::mods::ModDetails details;
        recomp::mods::ConfigSchema options;
        std::vector<recomp::mods::ConfigValueVariant> values;
        bool enabled = false;
        bool automatic = false; // another mod needs it
        bool waiting = false; // turned on or off, but only from the next start
    };

    std::vector<uint8_t> decompress_rom(std::span<const uint8_t> rom);

    void mods_register(); // before the runtime starts
    // on the main thread
    void mods_refresh();
    void mods_enable(const std::string& id, bool on); // code mods change at the next start once the game runs
    void mods_apply_waiting(); // those changes, before the game starts
    void mods_turn_off(const std::string& error); // the ones the runtime's message is about
    void mods_set_option(const std::string& id, const std::string& option, const recomp::mods::ConfigValueVariant& value);
    void mods_move_up(const std::string& id); // the first texture pack wins
    void mods_rescan(); // before the game starts
    void mods_add(); // asks for a file
    void mods_open_folder();
    // from any thread
    bool seam_hunter_on(); // the mod made by tools/seam_hunter.py
    std::shared_ptr<const std::vector<Mod>> mods_list();
    // on the renderer's thread: true if the packs changed since the last time
    bool texture_packs_changed(std::vector<std::filesystem::path>* packs);
} // namespace ut
