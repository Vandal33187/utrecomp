#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iterator>

#include "recomp.h"
#include "librecomp/helpers.hpp"
#include "gfx.h"
#include "recomp_ui.h"
#include "tml_config.h"

// What's left of the game's own interface drawing: the HUD it still draws and drops, area title cards and the intro
// pictures.

namespace {
    constexpr int screen_width = 320;

    uint32_t gfx_ctx = 0;
    uint32_t play = 0;
} // namespace

extern "C" void tml_graph_init_begin(uint8_t* rdram, uint32_t gfx_ctx_addr) {
    (void)rdram;
    gfx_ctx = gfx_ctx_addr;
}

// The game's HUD isn't shown, but Interface_Draw still has to run (it counts down timers, among other things). This
// rewinds the overlay list to drop what it drew, up to the screen fade at the end.
namespace {
    uint32_t hud_keep = 0;

    uint32_t& overlay_cursor(uint8_t* rdram) {
        return tml::word(rdram, tml::word(rdram, play) + tml::gfx_overlay + 0x8);
    }
} // namespace

extern "C" void tml_interface_begin(uint8_t* rdram, uint32_t play_addr) {
    play = play_addr;
    hud_keep = overlay_cursor(rdram);
}

extern "C" void tml_hud_drop(uint8_t* rdram) {
    overlay_cursor(rdram) = hud_keep;
}

// sends area and boss title cards to the UI and skips the game's draw call
extern "C" int tml_title_card(uint8_t* rdram, uint32_t play_addr, uint32_t title_ctx) {
    constexpr uint32_t play_scene_id = 0xA4;
    recompui::TitleCardState state;
    int16_t alpha = static_cast<int16_t>(tml::half(rdram, title_ctx + 0xC));
    uint8_t duration = tml::byte(rdram, title_ctx + 0xA);
    uint8_t delay = tml::byte(rdram, title_ctx + 0xB);
    state.active = delay == 0 && duration > 0;
    state.scene = tml::half(rdram, play_addr + play_scene_id);
    if (alpha > 0 || state.active) {
        state.y = static_cast<int16_t>(tml::half(rdram, title_ctx + 0x6));
        uint32_t texture = tml::word(rdram, title_ctx);
        state.width = tml::byte(rdram, title_ctx + 0x8);
        state.height = tml::byte(rdram, title_ctx + 0x9);
        size_t size = std::min<size_t>(state.width * state.height * 3, 0x3000);
        if (texture != 0 && size != 0) {
            state.texture.resize(size);
            for (size_t i = 0; i < size; i++) {
                state.texture[i] = tml::byte(rdram, texture + i);
            }
        }
    }
    recompui::set_title_card_state(std::move(state));
    return 1;
}

// TML's intro slideshow (actor 0x1F) draws each picture as full width texture rectangles, which RT64 stretches across
// a widescreen display. Center them at 4:3 instead with black sides.
extern "C" void tml_intro_art_begin(uint8_t* rdram) {
    GfxCommand cmds[2];
    gEXSetRectAlign(&cmds[0], G_EX_ORIGIN_CENTER, G_EX_ORIGIN_CENTER, -screen_width * 2, 0, -screen_width * 2, 0);
    tml::gfx_append(rdram, gfx_ctx, tml::gfx_poly_opa, cmds, 2);
}

extern "C" void tml_intro_art_end(uint8_t* rdram) {
    GfxCommand cmds[2];
    gEXSetRectAlign(&cmds[0], G_EX_ORIGIN_NONE, G_EX_ORIGIN_NONE, 0, 0, 0, 0);
    tml::gfx_append(rdram, gfx_ctx, tml::gfx_poly_opa, cmds, 2);
}

uint32_t tml::current_play() {
    return play;
}
