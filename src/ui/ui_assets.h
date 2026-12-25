#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace recompui {
    struct PauseIcon;
    PauseIcon load_hd_map(const std::string& name, uint32_t map_width, uint32_t map_height);

    // empty if missing
    std::vector<char> read_asset(const std::string& name);
    bool asset_exists(const std::string& name);
    void queue_asset_image(const std::string& src, const std::string& name);
    // Decodes a png from assets/ once and returns its src
    std::string image_src(const std::string& name);

    // IA8 to RGBA32
    std::vector<char> ia8_to_rgba(const uint8_t* ia8, size_t pixels);

    // gHeartPieceIcon1Tex through gHeartPieceIcon3Tex are cumulative quest page masks.
    constexpr int pause_heart_mask(int pieces) {
        return pieces >= 1 && pieces <= 3 ? 0x7A + pieces - 1 : -1;
    }
    const std::string& pause_heart_socket();

    void load_hd_items();
    // empty for items without an HD icon
    const std::string& hd_item_src(int item);
} // namespace recompui
