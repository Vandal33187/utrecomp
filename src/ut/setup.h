#pragma once

#include <filesystem>
#include <string>
#include <vector>

// Getting the game ready on the first start: the player gives their Ocarina of Time ROM and the hack's patch, or a ROM that's
// patched already, and it's put next to the saves.
namespace ut {
    struct Setup {
        bool launcher = false; // it's up, the game waits
        bool rom = false, patch = false; // what's there so far
        bool ready = false; // the game can start
        std::string message; // about the last file
        bool problem = false; // it wasn't good
    };

    Setup setup_state(); // from any thread
    bool launcher_open(); // from any thread

    // On the main thread. Any file: a ROM in any byte order, the .bps patch, or a .zip with one of those or both.
    void setup_add(const std::filesystem::path& path);
    void setup_look_in(const std::filesystem::path& folder); // for files that fit, says nothing about others
    void setup_choose_file();
    void set_launcher(bool open);
    void setup_check(); // whether the ROM is there

    // the ROM the patch makes, empty if the two don't fit or the patch is damaged
    std::vector<uint8_t> apply_bps(const std::vector<uint8_t>& rom, const std::vector<uint8_t>& patch);
} // namespace ut
