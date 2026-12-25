#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "recomp_map.h"

// Hollow Root Keep's maps: floor maps from the art in assets, marks from the ROM. Game thread only.
namespace tml {
    // a floor map by floor, 0 the game's highest, nullptr where there's no art
    std::shared_ptr<const recompui::FloorMap> floor_map(int floor);
    // chests and boss on a room's minimap
    std::shared_ptr<const std::vector<recompui::MapMark>> minimap_marks(uint8_t* rdram, uint32_t dungeon,
                                                                        uint32_t room);
} // namespace tml
