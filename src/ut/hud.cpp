// HUD placement: moves the parts of the HUD to the sides of a wide picture. The game draws all of it in one function,
// so what that added to the display list is copied here with RT64's alignment commands in between. How far the sides are
// is up to the renderer (extAspectRatio in render.cpp).

#include <cstdint>
#include <vector>

#include "settings.h"
#include "recomp.h"
#include "hud_fade.h"

namespace game { bool hearts_shown(); } // hearts.cpp

#define F3DEX_GBI_2
#include "rt64_extended_gbi.h"

#ifndef G_SC_NON_INTERLACE
#define G_SC_NON_INTERLACE 0
#endif

namespace {
constexpr uint32_t overlay_cursor = 0x2B0; // in the graphics context, where the next command goes
// The game has 8 MB and mods start at 16, nothing uses what's in between
constexpr uint32_t buffers = 0x80F00000, buffer_size = 0x10000;
constexpr int num_buffers = 4;
constexpr int width = 320, height = 240;

enum class Side { None, Left, Right };

gpr at(uint32_t address) { return (gpr)(int32_t)address; }

struct Writer {
    uint8_t* rdram;
    uint32_t start, to, end;
    bool full = false;

    void put(uint32_t w0, uint32_t w1) {
        if (to + 8 > end) {
            full = true;
            return;
        }
        MEM_W(0, at(to)) = (int32_t)w0;
        MEM_W(4, at(to)) = (int32_t)w1;
        to += 8;
    }
    template <int N> void put(const GfxCommand (&commands)[N]) {
        for (const GfxCommand& c : commands) put(c.values.word0, c.values.word1);
    }
};

Side side_of(int left, int top, int right, int bottom) {
    if (right - left >= 300) return Side::None;
    int x = (left + right) / 2;
    if (x < 125) return Side::Left; // hearts, magic, rupees, keys, timers
    if (x >= 195) return Side::Right; // C buttons, map
    return x >= 140 && top < 58 && bottom < 70 ? Side::Right : Side::None; // B and A
}


// Keep Interface_Draw running for timers and game state. Only discard its overlay.
static bool hide_game_hud(uint8_t* rdram, gpr play) {
    const int mode = ut::settings.hide_hud;
    if (mode != 2) return mode == 1;
    constexpr gpr equipment = (gpr)(int32_t)0x80149E18u;
    if ((MEM_HU(0, equipment) & 7) == 0) return false;
    const gpr player = MEM_W(0x1C40, play);
    if (player == 0) return false;
    constexpr HudLayout layout = { 0x1C40, 0x668, 0x124, 0x134, 0x1093C };
    if (hud_needed(rdram, play, layout) || game::hearts_shown()) return false;
    constexpr gpr submenu = (gpr)(int32_t)0x8010B338u; // the D-pad's, with the swords, shields, tunics and boots
    if (MEM_BU(0, submenu) != 0) return false;
    if (MEM_B(0x158, player) > 0) return false; // Player.itemAction, any item or weapon that's out
    const unsigned held = MEM_BU(0x156, player); // Player.heldItemId
    return held < 0x3E || held > 0x40;
}

uint32_t begin_at = 0;
gpr begin_play = 0;
} // namespace

extern "C" void ut_hud_begin(uint8_t* rdram, gpr play) {
    begin_at = (uint32_t)MEM_W(overlay_cursor, (gpr)MEM_W(0, play));
    begin_play = play;
}

extern "C" void hud_meter(uint8_t* rdram, int which, int end) {
    mark_hud_meter(which, (uint32_t)MEM_W(overlay_cursor, (gpr)MEM_W(0, begin_play)), end);
}

extern "C" void ut_hud_end(uint8_t* rdram, gpr play) {
    static int next = 0;
    gpr context = MEM_W(0, play);
    uint32_t end = (uint32_t)MEM_W(overlay_cursor, context);
    static HudFade fade;
    const bool automatic = ut::settings.hide_hud == 2, hide = hide_game_hud(rdram, play);
    update_hud_meters(rdram, automatic, hide, (gpr)(int32_t)0x80149DBEu,
                      hud_spending(rdram, play, 0xFE88, 0x103D8, (gpr)(int32_t)0x80149DC4u));
    const uint32_t magic_from = hud_meters[meter_magic].start, magic_to = hud_meters[meter_magic].end; // fading forgets them
    if (begin_at && end > begin_at && !fade_hud(rdram, begin_at, end, fade.update(automatic, hide))) {
        MEM_W(overlay_cursor, context) = (int32_t)begin_at;
        return;
    }
    if (begin_at == 0 || end <= begin_at || end - begin_at > 0x4000) {
        return;
    }
    Writer out{ rdram };
    out.start = out.to = buffers + buffer_size * (next++ % num_buffers);
    out.end = out.start + buffer_size - 0x100;

    uint32_t segments[16] = {};
    auto resolve = [&](uint32_t address) -> uint32_t {
        if (address >> 28 == 8) return address;
        uint32_t base = segments[(address >> 24) & 15];
        return base == 0 ? 0 : 0x80000000 | ((base + (address & 0xFFFFFF)) & 0x7FFFFF);
    };

    Side rects = Side::None, views = Side::None;
    uint32_t view[2] = {}; // the last viewport command
    int view_x = width / 2, view_y = height / 2, view_width = width;
    float model_x = 0, model_y = 0;

    auto align_rects = [&](Side side) {
        if (side == rects) return;
        rects = side;
        unsigned origin = side == Side::Left ? G_EX_ORIGIN_LEFT : side == Side::Right ? G_EX_ORIGIN_RIGHT : G_EX_ORIGIN_NONE;
        int offset = side == Side::Right ? -width * 4 : 0;
        GfxCommand c[2];
        gEXSetRectAlign(&c[0], origin, origin, offset, 0, offset, 0);
        out.put(c);
    };
    // counts from the next viewport on, so that one is set again
    auto align_view = [&](Side side) {
        if (side == views || view[0] == 0) return;
        views = side;
        unsigned origin = side == Side::Left ? G_EX_ORIGIN_LEFT : side == Side::Right ? G_EX_ORIGIN_RIGHT : G_EX_ORIGIN_NONE;
        GfxCommand c[2];
        gEXSetViewportAlign(&c[0], origin, side == Side::Right ? -width * 4 : 0, 0);
        out.put(c);
        out.put(view[0], view[1]);
    };
    auto align_model = [&](float x, float y) {
        if (view_width < 300) {
            align_view(side_of(view_x - 1, view_y - 1, view_x + 1, view_y + 1));
        } else {
            int px = view_x + (int)(model_x + x), py = view_y - (int)(model_y + y);
            align_view(side_of(px, py, px, py));
        }
    };

    // The end of the long magic bar is so far to the right that it wouldn't count as the left side by its place
    auto side_at = [&](uint32_t a, uint32_t w0, uint32_t w1) {
        if (a >= magic_from && a < magic_to) return Side::Left;
        return side_of((w1 >> 14) & 0x3FF, (w1 >> 2) & 0x3FF, (w0 >> 14) & 0x3FF, (w0 >> 2) & 0x3FF);
    };

    GfxCommand enable[1];
    gEXEnable(&enable[0]);
    out.put(enable);
    GfxCommand scissor[2];
    gEXSetScissor(&scissor[0], G_SC_NON_INTERLACE, G_EX_ORIGIN_LEFT, G_EX_ORIGIN_RIGHT, 0, 0, 0, height);
    out.put(scissor);
    for (uint32_t a = begin_at; a < end; a += 8) {
        uint32_t w0 = (uint32_t)MEM_W(0, at(a)), w1 = (uint32_t)MEM_W(4, at(a));
        switch (w0 >> 24) {
            case 0xE4: case 0xE5: { // texture rectangle, with two more commands
                align_rects(side_at(a, w0, w1));
                out.put(w0, w1);
                for (int i = 0; i < 2 && a + 8 < end; i++) {
                    a += 8;
                    out.put((uint32_t)MEM_W(0, at(a)), (uint32_t)MEM_W(4, at(a)));
                }
                continue;
            }
            case 0xF6: // filled rectangle
                align_rects(side_at(a, w0, w1));
                break;
            case 0xED: // the scissor around the action button isn't needed, and would stay where it was
                continue;
            case 0xDB: // segments
                if (((w0 >> 16) & 0xFF) == 6) segments[(w0 >> 2) & 15] = w1 & 0x1FFFFFFF;
                break;
            case 0xDC: // viewport
                if ((w0 & 0xFF) == 8) {
                    uint32_t vp = resolve(w1);
                    if (vp != 0) {
                        view_width = MEM_H(0, at(vp)) / 2;
                        view_x = MEM_H(8, at(vp)) / 4;
                        view_y = MEM_H(10, at(vp)) / 4;
                    }
                    view[0] = w0;
                    view[1] = w1;
                    if (views != Side::None) { // until something is drawn with it
                        views = Side::None;
                        GfxCommand c[2];
                        gEXSetViewportAlign(&c[0], G_EX_ORIGIN_NONE, 0, 0);
                        out.put(c);
                    }
                }
                break;
            case 0xDA: // matrix, the position of a model
                if ((w0 & 4) == 0) {
                    if (uint32_t m = resolve(w1)) {
                        model_x = MEM_H(24, at(m));
                        model_y = MEM_H(26, at(m));
                    }
                }
                break;
            case 0x01: { // vertices
                int count = (w0 >> 12) & 0xFF;
                uint32_t v = resolve(w1);
                if (v == 0 || count == 0) break;
                float x = 0, y = 0;
                for (int i = 0; i < count; i++) {
                    x += MEM_H(i * 16, at(v));
                    y += MEM_H(i * 16 + 2, at(v));
                }
                align_model(x / count, y / count);
                break;
            }
            case 0xDE:
                if ((w0 >> 16) & 0xFF) return; // doesn't come back, leave everything as it is
                if (w1 >> 28 != 8) align_model(0, 0); // a model, the others only change settings
                break;
            case 0xDF: return;
            default: break;
        }
        out.put(w0, w1);
    }
    align_rects(Side::None);
    align_view(Side::None);
    out.end += 0x10;
    out.put(0xED000000, (width * 4) << 12 | (height * 4));
    out.put(0xDF000000, 0);
    if (out.full) {
        return;
    }
    MEM_W(0, at(begin_at)) = (int32_t)0xDE000000;
    MEM_W(4, at(begin_at)) = (int32_t)out.start;
    MEM_W(overlay_cursor, context) = (int32_t)(begin_at + 8);
}
