#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <set>

#include "game_info.h"
#include "recomp_ui.h"
#include "tml_support.h"
#include "ui_assets.h"
#include "../../lib/rt64/src/contrib/stb/stb_image.h"

namespace {
    std::array<std::string, 256> hd_items;
}

std::vector<char> recompui::read_asset(const std::string& name) {
    std::ifstream file{ tml::get_asset_path(name.c_str()), std::ios::binary };
    return { std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
}

// the markers over a world map line up only if it has the right proportions
recompui::PauseIcon recompui::load_hd_map(const std::string& name, uint32_t map_width, uint32_t map_height) {
    std::vector<char> png = read_asset(name);
    int width = 0, height = 0, channels = 0;
    stbi_uc* data = stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(png.data()), static_cast<int>(png.size()),
                                          &width, &height, &channels, 4);
    recompui::PauseIcon image;
    if (data != nullptr && static_cast<uint64_t>(width) * map_height == static_cast<uint64_t>(height) * map_width) {
        image.width = width;
        image.height = height;
        image.rgba.assign(reinterpret_cast<char*>(data),
                          reinterpret_cast<char*>(data) + static_cast<size_t>(width) * height * 4);
    }
    stbi_image_free(data);
    return image;
}

bool recompui::asset_exists(const std::string& name) {
    return std::filesystem::exists(tml::get_asset_path(name.c_str()));
}

void recompui::queue_asset_image(const std::string& src, const std::string& name) {
    queue_image_from_bytes_file(src, read_asset(name));
}

std::string recompui::image_src(const std::string& name) {
    static std::mutex mutex;
    static std::set<std::string> loaded;
    std::string src = "?/" + name;
    std::lock_guard lock{ mutex };
    if (loaded.insert(name).second) {
        std::vector<char> bytes = read_asset(name);
        int width = 0, height = 0, channels = 0;
        stbi_uc* data = stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(bytes.data()),
                                              static_cast<int>(bytes.size()), &width, &height, &channels, 4);
        if (data != nullptr) {
            queue_image_from_bytes_rgba32(src, std::vector<char>(data, data + static_cast<size_t>(width) * height * 4),
                                          width, height);
            stbi_image_free(data);
        }
    }
    return src;
}

std::vector<char> recompui::ia8_to_rgba(const uint8_t* ia8, size_t pixels) {
    std::vector<char> rgba(pixels * 4);
    for (size_t i = 0; i < pixels; i++) {
        char intensity = static_cast<char>((ia8[i] >> 4) * 17);
        rgba[i * 4 + 0] = rgba[i * 4 + 1] = rgba[i * 4 + 2] = intensity;
        rgba[i * 4 + 3] = static_cast<char>((ia8[i] & 0xF) * 17);
    }
    return rgba;
}

// the quest page's empty heart, which the game drew as part of the page
const std::string& recompui::pause_heart_socket() {
    static const std::string src = image_src("pause/heart_socket.png");
    return src;
}

void recompui::load_hd_items() {
    for (size_t id = 0; id < hd_items.size(); id++) {
        char name[32];
        snprintf(name, sizeof(name), "ui_textures/item_%02X.png", static_cast<unsigned>(id));
        if (asset_exists(name)) {
            hd_items[id] = "?/item/" + std::to_string(id);
            queue_asset_image(hd_items[id], name);
        }
    }
}

const std::string& recompui::hd_item_src(int item) {
    static const std::string none;
    return item >= 0 && item < static_cast<int>(hd_items.size()) ? hd_items[item] : none;
}
