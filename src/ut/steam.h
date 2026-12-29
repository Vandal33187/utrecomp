#pragma once

#include <filesystem>
#include <string>
#include <vector>

// The game as a "non-Steam game" in the player's Steam library
namespace ut {
    bool steam_can_add(); // there's a Steam, and the game isn't in its library yet
    void steam_add();

    // Steam's list of shortcuts with one more. False if the list isn't one or the game is in it already.
    bool with_shortcut(std::vector<unsigned char>& list, const std::string& name, const std::string& program, const std::string& folder, const std::string& icon);
}
