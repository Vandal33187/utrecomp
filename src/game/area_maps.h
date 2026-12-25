#pragma once

#include <cstdint>

// The areas with a HUD minimap: the image for each (assets/minimap/) and where it sits over the world
namespace tml {
    struct AreaMap {
        uint32_t scene;
        // -1 for the whole scene
        int room;
        // Deep Woods maze clearing, -1 elsewhere
        int clearing;
        const char* image;
        // world x and z to map pixels
        float scale;
        float x_offset;
        float z_offset;
        // Link's marker stops here going north (the Sanctuary's approach is cut short)
        float link_min_y;
        float hud_scale;
        // colored ground, not an outline
        bool terrain;
        // what the image covers, in map pixels
        float left, top, right, bottom;

        float x(float world_x) const { return world_x * scale + x_offset; }
        float y(float world_z) const { return world_z * scale + z_offset; }
        bool covers(float map_x, float map_y) const {
            return map_x >= left && map_x <= right && map_y >= top && map_y <= bottom;
        }
    };

    // nullptr where there's no map
    const AreaMap* area_map(uint32_t scene, uint32_t room, bool outdoors, float link_x);

    // Hollow Root Keep's room minimaps, assets/minimap/07_<room>.png
    constexpr uint32_t hollow_root_keep_rooms = 25;
} // namespace tml
