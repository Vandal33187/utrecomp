#pragma once

#include <cstdint>
#include <cstring>

// Game memory by address. rdram is stored a word at a time in host byte order, so halves and bytes are found by
// flipping the low address bits.
namespace tml {
    inline uint32_t& word(uint8_t* rdram, uint32_t addr) {
        return *reinterpret_cast<uint32_t*>(rdram + (addr - 0x80000000));
    }

    inline uint16_t& half(uint8_t* rdram, uint32_t addr) {
        return *reinterpret_cast<uint16_t*>(rdram + ((addr ^ 2) - 0x80000000));
    }

    inline uint8_t& byte(uint8_t* rdram, uint32_t addr) {
        return rdram[(addr ^ 3) - 0x80000000];
    }

    inline float read_f32(uint8_t* rdram, uint32_t addr) {
        float value;
        memcpy(&value, rdram + (addr - 0x80000000), sizeof(value));
        return value;
    }

    inline void write_f32(uint8_t* rdram, uint32_t addr, float value) {
        memcpy(rdram + (addr - 0x80000000), &value, sizeof(value));
    }
} // namespace tml

// game data at fixed addresses
namespace tml::ram {
    // gSaveContext
    constexpr uint32_t save_context = 0x8015E660;
    // gItemIcons, each entry a pointer into icon_item_static (segment 8) or icon_item_24_static (9)
    constexpr uint32_t item_icons = 0x8012725C;
    // gMapData, pointer to the MapData (map.h)
    constexpr uint32_t map_data = 0x8015FFD0;
} // namespace tml::ram

// game files in the ROM by vrom start, read with tml::rom_file
namespace tml::rom {
    constexpr uint32_t icon_item_static = 0x74C000;
    constexpr uint32_t icon_item_24_static = 0x7D6000;
    // the overlay with the minimaps' marks and their table (gMapMarkDataTable, by dungeon then room)
    constexpr uint32_t map_mark_data = 0x96A320;
    constexpr uint32_t map_mark_data_vram = 0x80858B70;
    constexpr uint32_t map_marks = 0x8085F5E8;
} // namespace tml::rom

// gSaveContext offsets (save.h)
namespace tml::save {
    constexpr uint32_t link_age = 0x04;
    constexpr uint32_t health_capacity = 0x2E;
    constexpr uint32_t health = 0x30;
    constexpr uint32_t button_items = 0x68;
    constexpr uint32_t c_button_slots = 0x6C;
    constexpr uint32_t items = 0x74;
    constexpr uint32_t ammo = 0x8C;
    constexpr uint32_t upgrades = 0xA0;
    constexpr uint32_t quest_items = 0xA4;
    constexpr uint32_t dungeon_items = 0xA8;
    constexpr uint32_t scene_layer = 0x1360;
    constexpr uint32_t entrance_speed = 0x13BC;

    constexpr int item_slot_count = 24;
    constexpr int dungeon_count = 19;
} // namespace tml::save
