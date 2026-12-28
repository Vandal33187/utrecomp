// The single player randomizer: which item lies at which check for a seed, and the settings of the Randomizer page.
// The page is in src/ui/ui_overlay.cpp, what it does to the game in ap_game.cpp next to Archipelago's part.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace rando {
    enum class Mode { Off, Single, Archipelago };
    // What a file started from now on gets. Files that were started keep the seed they have in them.
    struct Settings { Mode mode = Mode::Off; uint32_t seed = 1; bool hard_fights = false; };

    void init(const std::filesystem::path& config_dir); // before ap's
    Settings get_settings(); // these two from any thread
    void set_settings(const Settings& settings);
    uint32_t new_seed();

    // Saved in a file next to its seed. Raise the version whenever a seed would come out different.
    constexpr uint32_t version = 1, option_hard_fights = 0x100;
    uint32_t options_of(const Settings& settings);

    // One item id for each of location_ids(). On the game's thread only.
    const std::vector<int64_t>& layout(uint32_t seed, uint32_t options);
    const std::vector<int64_t>& location_ids();
    int64_t item_at(uint32_t seed, uint32_t options, int64_t location); // -1 if there's no such check

    // The file that's being played, told by the game's thread for the page
    enum class File { None, Normal, Single, Archipelago };
    struct FileState { File kind = File::None; uint32_t seed = 0, options = 0; int found = 0, total = 0; };
    void set_file(const FileState& state);
    FileState get_file();
    // A line for the page. Good: a randomized file is being played.
    std::string status(bool* good);
} // namespace rando
