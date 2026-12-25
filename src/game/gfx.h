#pragma once

#include <cstdint>
#include <cstring>

#define F3DEX_GBI_2
#include "rt64_extended_gbi.h"
#include "tml_ram.h"

// Helpers for writing RT64 extended GBI commands into the game's display lists from hooks.

namespace tml {
    // TwoHeadGfxArena offsets inside GraphicsContext
    constexpr uint32_t gfx_overlay = 0x2A8;
    constexpr uint32_t gfx_poly_opa = 0x2B8;
    constexpr uint32_t gfx_poly_xlu = 0x2C8;

    inline void gfx_append(uint8_t* rdram, uint32_t gfx_ctx, uint32_t arena, const GfxCommand* cmds, int count) {
        if (gfx_ctx == 0) {
            return;
        }
        // arena write cursor
        uint32_t& cursor = word(rdram, gfx_ctx + arena + 0x8);
        for (int i = 0; i < count; i++) {
            word(rdram, cursor + 0) = cmds[i].values.word0;
            word(rdram, cursor + 4) = cmds[i].values.word1;
            cursor += 8;
        }
    }

    uint32_t current_play();
    void mark_camera_cut();
    // picture aspect ratio, original if the game's is kept
    float target_aspect_ratio(float original);
} // namespace tml
