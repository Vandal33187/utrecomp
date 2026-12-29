// The game's own aspect ratio option, in the pause menu's options (C-Up) and those for a new file, switches between what
// Aspect Ratio in the settings has. The hack's 16:9 squeezes the picture for the TV to stretch it, so that stays off: the
// save's flag and scale for it are only on while the menus look at them.

#include <atomic>
#include <bit>
#include <cstdint>

#include "recomp.h"
#include "ultramodern/renderer_context.hpp"

#include "game.h"
#include "settings.h"

#include "aspect_labels.inl"

#define F3DEX_GBI_2
#include "rt64_extended_gbi.h"

namespace {
constexpr uint32_t save = 0x80149D90, save_wide = save + 0xAFB, save_scale = save + 0xB24;
constexpr uint32_t labels = 0x80F50000, label_size = 0x1000; // between the game's memory and the mods', see dpad.cpp

using ultramodern::renderer::AspectRatio;

gpr at(uint32_t address) { return (gpr)(int32_t)address; }

std::atomic<int> changing = 0; // changes that the main thread hasn't made yet
bool wanted = false;

bool is_wide() {
    return changing > 0 ? wanted : ultramodern::renderer::get_graphics_config().ar_option == AspectRatio::Expand;
}

template <int N> uint32_t label(uint8_t* rdram, const uint8_t (&pixels)[2][N], int which, int place) {
    static bool made[2];
    uint32_t to = labels + (place * 2 + which) * label_size;
    if (!made[which]) {
        made[which] = true;
        for (int i = 0; i < N; i++) MEM_B(i, at(to)) = pixels[which][i];
    }
    return to;
}
} // namespace

// Around the functions that show and change the option, and with on = 0 also after the options are loaded
extern "C" void ut_aspect_option(uint8_t* rdram, int on, int changed) {
    if (on) {
        MEM_B(0, at(save_wide)) = is_wide();
        return;
    }
    bool wide = MEM_BU(0, at(save_wide)) != 0;
    if (changed && wide != is_wide()) {
        wanted = wide;
        changing++;
        ut::post([wide] {
            ut::change_graphics([wide](auto& g) { g.ar_option = wide ? AspectRatio::Expand : AspectRatio::Original; });
            changing--;
        });
    }
    MEM_B(0, at(save_wide)) = 0;
    MEM_W(0, at(save_scale)) = std::bit_cast<int32_t>(1.0f);
}

// "4:3" and "16:9" are Original and Expand
extern "C" gpr ut_aspect_label(uint8_t* rdram, gpr texture) {
    switch ((uint32_t)texture) {
        case 0x080B1C10: return at(label(rdram, pause_labels, 0, 0));
        case 0x080B2810: return at(label(rdram, pause_labels, 1, 0));
        case 0x01065080: return at(label(rdram, new_file_labels, 0, 1));
        case 0x01065480: return at(label(rdram, new_file_labels, 1, 1));
        default: return texture;
    }
}

// Around the warning at the start and the logo behind the languages, pictures as wide as the screen. The renderer
// stretches things of that width with Expand, unless they're placed from the middle.
extern "C" void ut_start_picture(uint8_t* rdram, gpr title, int on) {
    constexpr uint32_t extended = 0xE0525464, solid = 0x2C0;
    constexpr int left = -160 * 4;
    GfxCommand c[2];
    if (on) gEXSetRectAlign(&c[0], G_EX_ORIGIN_CENTER, G_EX_ORIGIN_CENTER, left, 0, left, 0);
    else gEXSetRectAlign(&c[0], G_EX_ORIGIN_NONE, G_EX_ORIGIN_NONE, 0, 0, 0, 0);
    game::List list(rdram, (uint32_t)title, solid);
    if (!list.room(0x100)) return;
    list.add(extended, 0x10000064);
    for (const GfxCommand& command : c) list.add(command.values.word0, command.values.word1);
    list.add(extended, 0x20000000);
    list.done();
}
