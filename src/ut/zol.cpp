// A Zol that was hit is pushed back and can't be hit again until it stops, for almost a second. It does that for hits that do
// no damage as well, so the boomerang protected it from the sword. After such a hit, the next one that does damage counts.

#include "recomp.h"

namespace {
constexpr int actor_damage = 0xB0, actor_tint_time = 0x114;
constexpr int harmless = 0x1A6; // unused by the game, 0 in a new Zol
}

// When it was hit, before the game looks at whether it's still pushed back. Returns whether the hit counts anyway
extern "C" int ut_zol_open(uint8_t* rdram, gpr zol) {
    if (MEM_BU(harmless, zol) == 0 || MEM_BU(actor_damage, zol) == 0) return 0;
    MEM_B(actor_tint_time, zol) = 0; // hits don't count while it's red either
    return 1;
}

// When a hit is about to take its damage off
extern "C" void ut_zol_hurt(uint8_t* rdram, gpr zol) { MEM_B(harmless, zol) = MEM_BU(actor_damage, zol) == 0; }

// A red one splits when it's hit, the new half is pushed back as well
extern "C" void ut_zol_split(uint8_t* rdram, gpr zol, gpr half) { MEM_B(harmless, half) = MEM_BU(harmless, zol); }
