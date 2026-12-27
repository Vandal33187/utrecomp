#pragma once

#include <cstddef>
#include <filesystem>
#include <string>

// Writes down every noticeable hitch, with what was going on, to hitches.txt next to the settings. All of it can be called
// from any thread and does nothing before hitch_start.
namespace ut {
    void hitch_start(const std::filesystem::path& file);
    void hitch_stop(); // before the program ends
    void hitch_game_frame(); // the game made a frame
    void hitch_shown_frame(); // a frame went to the screen
    void hitch_area(int scene);
    void hitch_shaders(size_t total); // how many the renderer has prepared so far
    void hitch_note(const std::string& what); // something that can take time: "autosave", "menu opened"
} // namespace ut
