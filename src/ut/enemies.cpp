// Enemies that die out of view. The game doesn't update most of them while they're off screen, so their death stopped halfway
// and the room wasn't cleared until the player looked at them. A dying one goes on here.
//
// It's the same file in every port, except for the line right below.

#include <cstdint>
#include <unordered_map>

#include "recomp.h"

// @game
#define health_of(actor) MEM_BU(0xAF, actor)
// @end

// Whether to update this actor though it's off screen, asked for every actor in every update
extern "C" int dying_enemy(uint8_t* rdram, gpr actor) {
    constexpr int category = 0x2, enemy = 5;
    static std::unordered_map<uint32_t, int16_t> alive; // the enemies that had health, by address. Some never have any
    const int16_t id = MEM_H(0, actor);
    if (MEM_BU(category, actor) == enemy && health_of(actor) != 0) {
        alive[(uint32_t)actor] = id;
        return 0;
    }
    auto found = alive.find((uint32_t)actor);
    if (found == alive.end()) return 0;
    if (found->second != id) { // something else took its place
        alive.erase(found);
        return 0;
    }
    return health_of(actor) == 0; // also once it no longer counts as an enemy, many change that when they die
}
