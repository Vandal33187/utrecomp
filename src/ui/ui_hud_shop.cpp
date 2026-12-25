#include "ui_hud_view.h"

// Shop pieces: the cursor on the shelf item Link is looking at, and the side prompts for looking along the
// shelves with the stick. The game sends where its own would have gone (patches/hud.c).

namespace hud_view {
    namespace {
        Rml::Element* cursor = nullptr;
        Rml::Element* prompts[2] = {};
        Rml::Element* prompt_buttons[2] = {};
        std::string prompt_glyphs[2];

        constexpr float cursor_scale = 0.90f;
        constexpr float cursor_fade_time = 0.08f;
        constexpr float prompt_fade_time = 0.12f;
        // slight pulse, and the prompts nudge toward where they point
        constexpr float breath = 0.04f;
        constexpr float breath_speed = 4.0f;
        constexpr float nudge_dp = 4.0f;
        constexpr float nudge_speed = 5.0f;

        float cursor_opacity = 0.0f;
        float cursor_x = 0.0f;
        float cursor_y = 0.0f;
        float cursor_half = 0.0f;
        bool cursor_placed = false;
        float prompt_opacity[2] = {};
        float time = 0.0f;

        void show(Rml::Element* element, float opacity) {
            element->SetProperty("opacity", std::to_string(opacity));
            element->SetProperty("visibility", opacity > 0.01f ? "visible" : "hidden");
        }

        float fade(float opacity, bool up, float seconds, float dt) {
            float step = dt / seconds;
            return up ? std::min(1.0f, opacity + step) : std::max(0.0f, opacity - step);
        }
    } // namespace

    void init_shop(Rml::ElementDocument* doc) {
        cursor = doc->GetElementById("shop-cursor");
        prompts[0] = doc->GetElementById("shop-left");
        prompts[1] = doc->GetElementById("shop-right");
        prompt_buttons[0] = doc->GetElementById("shop-left-button");
        prompt_buttons[1] = doc->GetElementById("shop-right-button");
    }

    void update_shop(const Frame& f) {
        const recompui::HudState& s = f.s();
        time += f.dt;

        // glides between items, and appears in place
        float half = s.shop_cursor_size * f.dims.y * 0.5f * cursor_scale;
        float x = f.screen_x(s.shop_cursor_x);
        float y = f.screen_y(s.shop_cursor_y);
        if (!cursor_placed || cursor_opacity <= 0.0f) {
            cursor_x = x;
            cursor_y = y;
            cursor_half = half;
            cursor_placed = s.shop_cursor;
        } else {
            cursor_x += (x - cursor_x) * f.follow;
            cursor_y += (y - cursor_y) * f.follow;
            cursor_half += (half - cursor_half) * f.follow;
        }
        cursor_opacity = fade(cursor_opacity, s.shop_cursor, cursor_fade_time, f.dt);
        if (cursor_opacity > 0.0f) {
            float scale = 1.0f + breath * std::sin(time * breath_speed);
            cursor->SetProperty("left", std::to_string(cursor_x - cursor_half) + "px");
            cursor->SetProperty("top", std::to_string(cursor_y - cursor_half) + "px");
            cursor->SetProperty("width", std::to_string(cursor_half * 2.0f) + "px");
            cursor->SetProperty("height", std::to_string(cursor_half * 2.0f) + "px");
            cursor->SetProperty("transform", "scale(" + std::to_string(scale) + ")");
        }
        show(cursor, cursor_opacity);

        const recomp::GameInput directions[2] = { recomp::GameInput::X_AXIS_NEG, recomp::GameInput::X_AXIS_POS };
        const char* fallbacks[2] = { "Left", "Right" };
        for (int i = 0; i < 2; i++) {
            bool up = (s.shop_prompts & (1u << i)) != 0;
            prompt_opacity[i] = fade(prompt_opacity[i], up, prompt_fade_time, f.dt);
            if (prompt_opacity[i] > 0.0f) {
                std::string glyph = recompui::bound_glyph(directions[i], fallbacks[i]);
                if (glyph != prompt_glyphs[i]) {
                    prompt_glyphs[i] = glyph;
                    prompt_buttons[i]->SetInnerRML(glyph);
                }
                float nudge = nudge_dp * f.dp * (0.5f + 0.5f * std::sin(time * nudge_speed)) * (i == 0 ? -1.0f : 1.0f);
                prompts[i]->SetProperty("transform", "translateX(" + std::to_string(nudge) + "px)");
            }
            show(prompts[i], prompt_opacity[i]);
        }
    }
} // namespace hud_view
