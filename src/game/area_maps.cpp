#include "area_maps.h"

namespace {
    using tml::AreaMap;

    // clang-format off
    constexpr AreaMap areas[] = {
        { 0x00, -1, -1, "minimap/00.png", 0.01840f, 63.364f, 16.280f, 0.0f, 1.0f, true, 30.5f, 8.0f, 65.5f, 77.0f },
        { 0x03, 0, -1, "minimap/03_0.png", 0.05563f, 53.730f, 44.058f, 9.95f, 1.0f, true, 8.0f, 10.0f, 88.0f, 75.0f },
        { 0x03, 1, -1, "minimap/03_1.png", 0.06553f, 48.229f, -31.120f, 0.0f, 1.0f, true, 31.0f, 8.0f, 65.0f, 77.0f },
        { 0x03, 2, -1, "minimap/03_2.png", 0.08969f, -27.605f, 42.590f, 0.0f, 1.0f, true, 8.0f, 18.7f, 88.0f, 66.3f },
        { 0x43, -1, -1, "minimap/43.png", 0.10000f, 48.700f, 41.900f, 0.0f, 0.52f, true, 8.0f, 32.0f, 88.0f, 53.0f },
        { 0x52, -1, -1, "minimap/52.png", 0.00897f, 48.103f, 24.356f, 0.0f, 1.0f, true, 15.7f, 8.0f, 80.3f, 77.0f },
        { 0x55, -1, -1, "minimap/55.png", 0.01433f, 31.422f, 50.893f, 0.0f, 1.0f, true, 8.0f, 24.1f, 88.0f, 60.9f },
        { 0x5A, -1, -1, "minimap/5a.png", 0.01173f, 9.055f, 37.200f, 0.0f, 1.0f, true, 8.0f, 22.4f, 88.0f, 62.6f },
        { 0x5B, -1, -1, "minimap/5b.png", 0.01686f, 45.944f, 47.068f, 0.0f, 1.0f, true, 8.0f, 25.8f, 88.0f, 59.2f },
        { 0x5D, -1, -1, "minimap/5d.png", 0.01331f, 46.962f, 26.700f, 0.0f, 1.0f, true, 8.0f, 16.7f, 88.0f, 68.3f },
        { 0x63, -1, -1, "minimap/63.png", 0.03406f, 42.261f, 44.816f, 0.0f, 1.0f, true, 8.5f, 8.0f, 87.5f, 77.0f },
        { 0x5B, 5, 0, "minimap/5b_maze_0.png", 0.11775f, 132.484f, -173.213f, 0.0f, 0.52f, true, 11.3f, 8.0f, 84.7f, 77.0f },
        { 0x5B, 5, 1, "minimap/5b_maze_1.png", 0.08892f, 46.355f, -120.486f, 0.0f, 0.52f, true, 26.0f, 8.0f, 70.0f, 77.0f },
        { 0x5B, 5, 2, "minimap/5b_maze_2.png", 0.08892f, -13.398f, -120.486f, 0.0f, 0.52f, true, 26.0f, 8.0f, 70.0f, 77.0f },
        { 0x5B, 5, 3, "minimap/5b_maze_3.png", 0.08880f, -73.039f, -141.100f, 0.0f, 0.52f, true, 26.0f, 8.0f, 70.0f, 77.0f },
    };
    // Deep Woods, its maze room and the west edge of each clearing after the first
    constexpr uint32_t maze_scene = 0x5B;
    // clang-format on
    constexpr uint32_t maze_room = 5;
    constexpr float clearing_west[] = { -161.0f, 511.0f, 1183.0f };
} // namespace

const tml::AreaMap* tml::area_map(uint32_t scene, uint32_t room, bool outdoors, float link_x) {
    int want_room = outdoors ? -1 : static_cast<int>(room);
    int clearing = -1;
    if (scene == maze_scene && room == maze_room) {
        want_room = static_cast<int>(room);
        clearing = 0;
        for (float west : clearing_west) {
            clearing += link_x >= west ? 1 : 0;
        }
    }
    for (const AreaMap& area : areas) {
        if (area.scene == scene && area.room == want_room && area.clearing == clearing) {
            return &area;
        }
    }
    return nullptr;
}
