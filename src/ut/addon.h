#pragma once

// Mods of one's own that need code. Every .cpp in the folder private/, next to src/, is built into the game if there are any,
// and says what it does with a static AddonEntry. The mod's .rtz needs a file with the name in `content`.

#include <atomic>
#include <cstdint>
#include <vector>

#include "recomp.h"

namespace ut {
struct Addon {
    const char* mod; // its id
    const char* content;
    std::atomic<bool> on = false;
    void (*frame)(uint8_t* rdram, const recomp_context* ctx, uint32_t play, uint32_t link) = nullptr; // before Link does anything
    void (*draw)(uint8_t* rdram, const recomp_context* ctx, uint32_t play) = nullptr;
    void (*text)(uint8_t* rdram, uint32_t play, int id) = nullptr; // was loaded
    void (*actor)(uint8_t* rdram, uint32_t actor) = nullptr; // before it does anything
    void (*rest_room)(uint8_t* rdram) = nullptr;
    bool (*merchant)(uint8_t* rdram, uint32_t merchants) = nullptr; // true if somebody else comes
};
inline std::vector<Addon*>& addons() {
    static std::vector<Addon*> all;
    return all;
}
struct AddonEntry {
    AddonEntry(Addon& addon) { addons().push_back(&addon); }
};
} // namespace ut
