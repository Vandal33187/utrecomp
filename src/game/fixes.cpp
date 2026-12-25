#include <cstring>

#include "recomp.h"
#include "tml_ram.h"

// Link takes his mask off on every scene change, since the player actor is destroyed and respawned. Remember the mask
// and put it back on the new player, as long as Link still has it and is still a child. TML doesn't keep masks in the
// trade slot, so check every slot.

namespace {
    constexpr uint32_t player_current_mask = 0x15F;
    constexpr uint8_t link_age_child = 1;
    constexpr uint8_t item_mask_keaton = 0x24;
    // R_RUN_SPEED_LIMIT / 100 without TML's bunny hood boost
    constexpr float max_entrance_speed = 5.5f;

    uint8_t saved_mask = 0;
} // namespace

extern "C" void tml_player_destroy(uint8_t* rdram, gpr player) {
    saved_mask = MEM_BU(player_current_mask, player);
}

extern "C" void tml_player_init(uint8_t* rdram, gpr player) {
    gpr save = (gpr)(int32_t)tml::ram::save_context;
    uint8_t mask = saved_mask;
    saved_mask = 0;

    // Link walks into the next scene as fast as he left the last one. With the bunny hood that can be twice the normal
    // speed, enough to run him into whatever is near the entrance.
    uint32_t speed_bits = MEM_W(tml::save::entrance_speed, save);
    float speed;
    memcpy(&speed, &speed_bits, sizeof(speed));
    if (speed > max_entrance_speed) {
        speed = max_entrance_speed;
        memcpy(&speed_bits, &speed, sizeof(speed));
        MEM_W(tml::save::entrance_speed, save) = speed_bits;
    }

    if (mask == 0 || MEM_W(tml::save::link_age, save) != link_age_child) {
        return;
    }
    for (int i = 0; i < tml::save::item_slot_count; i++) {
        if (MEM_BU(tml::save::items + i, save) == item_mask_keaton + mask - 1) {
            MEM_B(player_current_mask, player) = mask;
            return;
        }
    }
}

// a different save might load next
extern "C" void tml_forget_mask() {
    saved_mask = 0;
}
