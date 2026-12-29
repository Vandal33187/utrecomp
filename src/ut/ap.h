#pragma once

// Archipelago multiworld support: the client (ap_client.cpp), what it does to the game (ap_game.cpp). Its page in
// the menu is in src/ui/ui_overlay.cpp.

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace ap {
    struct ItemInfo { const char* name; int levels; uint8_t gives[3]; };
    enum class Shadow { None, Slot, Upgrade, Equip, Quest };
    struct ShadowEffect { Shadow kind; int which; int value; };
    struct LocationInfo { const char* name; uint8_t gives; int scene, chest; ShadowEffect shadow[2]; };

    enum class Status { Off, Connecting, Connected, Refused };

    struct Settings { std::string server = "archipelago.gg:38281", slot, password; bool connect_at_start = false; };
    struct ReceivedItem { int64_t item; std::string from; };

    // client, usable from any thread
    void init(const std::filesystem::path& config_dir);
    void connect(const Settings& settings);
    void disconnect();
    Settings get_settings();
    Status get_status(std::string* text);
    uint32_t get_seed_tag(); // tells seeds and slots apart, 0 when not connected
    size_t get_received_count();
    bool get_received(size_t index, ReceivedItem* out);
    void send_checks(const std::vector<int>& locations); // ids without the base, sending one again is fine
    void send_goal();
    std::string describe_check(int location); // "Hookshot for Alex", empty when unknown

    // for the debug menu
    int item_count();
    const ItemInfo& item_info(int item);
    void give_item(void* recomp_context, uint32_t play, int item, int level);

    // messages on screen
    bool plays_file(); // the randomizer has a say in the file that's played
    std::string https_get(const std::string& host, const std::string& path); // waits for it, throws std::runtime_error
    void notify(const std::string& text, bool keep = true); // keep: also in the list on the Randomizer page
}
