#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "recomp.h"
#include "librecomp/helpers.hpp"
#include "recomp_input.h"
#include "recomp_ui.h"
#include "tml_support.h"

#define STB_TRUETYPE_IMPLEMENTATION
#include "../../lib/rt64/src/contrib/stb/stb_truetype.h"

// Saria's Song notes on the house wall in Kokiri Forest (patches/song_notes.c), drawn as the UI's button images for
// the controls on C left, C down and C right: promptfont's glyph for each, white with the HUD prompt drop shadow.
// Redrawn whenever what they show changes (a binding, or switching between keyboard and controller) into whichever of
// the game's two sets isn't shown.

namespace {
    constexpr int note_size = 64;
    constexpr int note_bytes = note_size * note_size;
    // glyph size in the image, and the HUD shadow: 2dp down on a 32dp glyph, 60% black
    constexpr float glyph_size = 52.0f;
    constexpr float shadow_drop = glyph_size * 2.0f / 32.0f;
    constexpr float shadow_alpha = 0.6f;

    struct Font {
        std::vector<unsigned char> data;
        stbtt_fontinfo info{};
        bool ok = false;
    };

    Font& font() {
        static Font f = [] {
            Font loaded;
            std::ifstream file(tml::get_asset_path("promptfont/promptfont.ttf"), std::ios::binary);
            loaded.data.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
            loaded.ok = !loaded.data.empty() && stbtt_InitFont(&loaded.info, loaded.data.data(),
                                                               stbtt_GetFontOffsetForIndex(loaded.data.data(), 0));
            if (!loaded.ok) {
                fprintf(stderr, "song notes: no promptfont\n");
            }
            return loaded;
        }();
        return f;
    }

    std::vector<int> codepoints(const std::string& text) {
        std::vector<int> out;
        for (size_t i = 0; i < text.size();) {
            unsigned char c = static_cast<unsigned char>(text[i]);
            int length = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
            int cp = length == 1 ? c : c & (0x3F >> (length - 1));
            for (int k = 1; k < length && i + k < text.size(); k++) {
                cp = (cp << 6) | (static_cast<unsigned char>(text[i + k]) & 0x3F);
            }
            out.push_back(cp);
            i += length;
        }
        return out;
    }

    // a binding's glyphs side by side, fitted and centered, as IA8: white over its shadow
    std::vector<uint8_t> draw_note(const std::string& glyphs) {
        std::vector<uint8_t> out(note_bytes, 0);
        Font& f = font();
        std::vector<int> cps = codepoints(glyphs);
        if (!f.ok || cps.empty()) {
            return out;
        }

        // ink bounds of each glyph at 1 pixel per em, for fitting
        float unit = stbtt_ScaleForMappingEmToPixels(&f.info, 1.0f);
        float pen = 0.0f;
        float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
        for (int cp : cps) {
            int advance, bearing;
            stbtt_GetCodepointHMetrics(&f.info, cp, &advance, &bearing);
            int bx0, by0, bx1, by1;
            if (stbtt_GetCodepointBox(&f.info, cp, &bx0, &by0, &bx1, &by1)) {
                x0 = std::min(x0, pen + bx0 * unit);
                x1 = std::max(x1, pen + bx1 * unit);
                y0 = std::min(y0, -by1 * unit);
                y1 = std::max(y1, -by0 * unit);
            }
            pen += advance * unit;
        }
        if (x1 <= x0 || y1 <= y0) {
            return out;
        }
        float px = glyph_size / std::max(x1 - x0, y1 - y0);
        float scale = stbtt_ScaleForMappingEmToPixels(&f.info, px);
        float left = (note_size - (x1 - x0) * px) * 0.5f - x0 * px;
        float baseline = (note_size - shadow_drop - (y1 - y0) * px) * 0.5f - y0 * px;

        std::vector<float> ink(note_bytes, 0.0f);
        pen = left;
        for (int cp : cps) {
            int advance, bearing;
            stbtt_GetCodepointHMetrics(&f.info, cp, &advance, &bearing);
            float shift_x = pen - std::floor(pen);
            int w, h, ox, oy;
            unsigned char* bitmap =
                stbtt_GetCodepointBitmapSubpixel(&f.info, scale, scale, shift_x, 0.0f, cp, &w, &h, &ox, &oy);
            if (bitmap != nullptr) {
                int dx = static_cast<int>(std::floor(pen)) + ox;
                int dy = static_cast<int>(std::lround(baseline)) + oy;
                for (int y = 0; y < h; y++) {
                    for (int x = 0; x < w; x++) {
                        int tx = dx + x, ty = dy + y;
                        if (tx >= 0 && tx < note_size && ty >= 0 && ty < note_size) {
                            float& v = ink[ty * note_size + tx];
                            v = std::max(v, bitmap[y * w + x] / 255.0f);
                        }
                    }
                }
                stbtt_FreeBitmap(bitmap, nullptr);
            }
            pen += advance * scale;
        }

        int drop = static_cast<int>(std::lround(shadow_drop));
        for (int y = 0; y < note_size; y++) {
            for (int x = 0; x < note_size; x++) {
                float glyph = ink[y * note_size + x];
                float shadow = y >= drop ? ink[(y - drop) * note_size + x] * shadow_alpha : 0.0f;
                float alpha = glyph + shadow * (1.0f - glyph);
                float light = alpha > 0.0f ? glyph / alpha : 0.0f;
                int i4 = static_cast<int>(std::lround(light * 15.0f));
                int a4 = static_cast<int>(std::lround(alpha * 15.0f));
                out[y * note_size + x] = static_cast<uint8_t>((i4 << 4) | a4);
            }
        }
        return out;
    }

    // what the notes show now, and where the game's images were when drawn
    std::string shown;
    gpr shown_buffers = 0;
} // namespace

// patches/song_notes.c, every frame the house is drawn: draws the notes into the hidden set and shows it if what they
// show changed
extern "C" void recomp_update_song_notes(uint8_t* rdram, recomp_context* ctx) {
    gpr buffers = ctx->r4;
    gpr current = ctx->r5;
    const recomp::GameInput inputs[3] = { recomp::GameInput::C_LEFT, recomp::GameInput::C_DOWN,
                                          recomp::GameInput::C_RIGHT };
    std::string glyphs[3];
    std::string key;
    for (int i = 0; i < 3; i++) {
        glyphs[i] = recompui::bound_glyph(inputs[i], "");
        key += glyphs[i] + '\n';
    }
    if (key == shown && buffers == shown_buffers) {
        _return<int32_t>(ctx, 0);
        return;
    }

    uint32_t next = (static_cast<uint32_t>(MEM_W(0, current)) & 1) ^ 1;
    for (int i = 0; i < 3; i++) {
        std::vector<uint8_t> note = draw_note(glyphs[i]);
        gpr at = buffers + (next * 3 + i) * note_bytes;
        for (int b = 0; b < note_bytes; b++) {
            MEM_B(b, at) = static_cast<int8_t>(note[b]);
        }
    }
    MEM_W(0, current) = static_cast<int32_t>(next);
    shown = key;
    shown_buffers = buffers;
    _return<int32_t>(ctx, 1);
}
