#include "ui_hud_view.h"
#include "../../patches/hud.h"

// HUD around the lock-on target: the reticle's four arrows, the marker over targetable actors, the A action prompt
// and the C up prompt for the locked-on actor.

namespace hud_view {
    Rml::Element* action = nullptr;
    Rml::Element* action_button = nullptr;
    Rml::Element* action_label = nullptr;
    Rml::Element* reticle = nullptr;
    Rml::Element* reticle_arrows[4] = {};
    Glowing reticle_art[4];
    Rml::Element* attention = nullptr;
    Glowing attention_art;
    Rml::Element* target = nullptr;
    Rml::Element* target_button = nullptr;
    Rml::Element* target_label = nullptr;

    namespace {
        // A actions in the game's DoAction order. Only world actions get a prompt: Attack and Put Away are always up with the
        // sword out, and the rest are for menus, text and minigames. It's always A, "Jump Down" means dropping off a ledge.
        const char* action_names[] = {
            nullptr, "Check", "Enter",     nullptr, "Open",  nullptr, nullptr, "Dive", "Faster", "Throw", nullptr,
            "Climb", "Drop",  "Jump Down", nullptr, "Speak", nullptr, "Grab",  "Stop", nullptr,  "Reel",
        };
        // the game sends a point next to Link, this is a bit of extra room past it
        constexpr float action_offset_dp = 6.0f;
        constexpr float action_height_dp = 44.0f;

        uint32_t action_shown = 0xFF;
        // the action has to hold for a moment before it shows: running over a drop like a Deku Nut offers it for a frame or
        // two, which flashed "Grab"
        constexpr float action_hold_time = 0.15f;
        uint32_t action_held = 0xFF;
        float action_held_time = 0.0f;
        std::string action_glyph;
        float action_opacity = 0.0f;
        float action_x = 0.0f;
        float action_y = 0.0f;
        float action_label_age = 1e9f;
        bool action_label_own = false;

        // lock-on reticle, and what C up does to its target
        float reticle_opacity = 0.0f;
        uint32_t target_shown = 0;
        std::string target_glyph;
        float target_opacity = 0.0f;
        float target_x = 0.0f;
        float target_y = 0.0f;
        constexpr uint32_t action_check = 1;
        constexpr uint32_t action_speak = 15;
        // arrow image size, and how far the triangle in it reaches past its center
        constexpr float arrow_dp = 72.0f;
        constexpr float arrow_reach_dp = 17.0f;
        // marker over targetable actors, bouncing over their head and squashing a little on each landing. Size follows the
        // game's arrow, within limits.
        constexpr float marker_scale = 1.8f;
        constexpr float marker_min_dp = 44.0f;
        constexpr float marker_max_dp = 104.0f;
        constexpr float marker_bounce = 0.26f;
        constexpr float marker_bounce_time = 0.75f;
        constexpr float marker_squash = 0.14f;
        constexpr float marker_squash_time = 0.05f;
        // marker tip in its image, also the squash origin in hud.rml
        constexpr float marker_tip = 0.85f;
        float marker_opacity = 0.0f;
        // glow pulse
        constexpr float glow_pulse = 0.2f;
        constexpr float glow_pulse_speed = 4.0f;
        float glow_time = 0.0f;
        // how close the cores are to white
        constexpr float core_pale = 0.24f;
        constexpr float target_gap_dp = 10.0f;

        std::string rgb(uint32_t color) {
            char out[32];
            snprintf(out, sizeof(out), "rgb(%u, %u, %u)", (color >> 16) & 0xFF, (color >> 8) & 0xFF, color & 0xFF);
            return out;
        }

        uint32_t pale(uint32_t color) {
            uint32_t out = 0;
            for (int shift = 0; shift <= 16; shift += 8) {
                float c = static_cast<float>((color >> shift) & 0xFF);
                out |= static_cast<uint32_t>(c + (255.0f - c) * core_pale + 0.5f) << shift;
            }
            return out;
        }

        // piece images from assets/hud at a size, and the game's color
        void paint(Glowing& art, const char* name, int size, uint32_t color) {
            std::string src = "?/hud/" + std::string(name) + "_" + std::to_string(size);
            if (src != art.src) {
                art.src = src;
                art.core->SetAttribute("src", src);
                art.glow->SetAttribute("src", "?/hud/" + std::string(name) + "_glow_" + std::to_string(size));
            }
            if (color != art.color) {
                art.color = color;
                art.glow->SetProperty("image-color", rgb(color));
                art.core->SetProperty("image-color", rgb(pale(color)));
            }
        }

        // opacity is inherited by value, so the glow gets the piece's opacity times the pulse
        void pulse(Glowing& art, float opacity) {
            float breath = 1.0f - glow_pulse * 0.5f * (1.0f + std::sin(glow_time * glow_pulse_speed));
            art.glow->SetProperty("opacity", std::to_string(opacity * breath));
        }
    } // namespace

    void update_targeting(const Frame& f) {
        const recompui::HudState& s = f.s();
        const Sample& prev = f.prev;
        const Sample& next = f.next;
        float delta_seconds = f.dt;
        float t = f.t;
        glow_time += delta_seconds;
        float dp = f.dp;
        Rml::Vector2i dims = f.dims;
        float step = f.step;
        float follow = f.follow;
        float alpha = f.alpha;
        auto lerp = [&f](float a, float b) { return f.lerp(a, b); };
        auto screen_x = [&f](float x) { return f.screen_x(x); };
        auto screen_y = [&f](float y) { return f.screen_y(y); };

        // lock-on reticle, four arrows spinning around the target
        float reticle_target = s.reticle_alpha / 255.0f;
        bool reticle_appearing = reticle_opacity < 0.02f;
        // the game handles the fade out by sending a falling alpha
        reticle_opacity =
            reticle_target < reticle_opacity
                ? reticle_target
                : reticle_opacity + (reticle_target - reticle_opacity) * easing::follow(1.0f / 20.0f, delta_seconds);
        float reticle_x = 0.0f, reticle_y = 0.0f, reticle_reach = 0.0f;
        bool locked = s.target_kind != 0 && s.reticle_alpha != 0;
        if (s.reticle_alpha != 0 || reticle_opacity > 0.01f) {
            const recompui::HudState& from = reticle_appearing || prev.state.reticle_alpha == 0 ? s : prev.state;
            reticle_x = screen_x(from.reticle_x + (s.reticle_x - from.reticle_x) * t);
            reticle_y = screen_y(from.reticle_y + (s.reticle_y - from.reticle_y) * t);
            float radius = from.reticle_radius + (s.reticle_radius - from.reticle_radius) * t;
            // Attention_Draw's scale, wider while zooming in from off screen
            float scale = radius <= 120.0f ? 0.15f : 0.15f + (radius - 120.0f) * 0.001f;
            reticle_reach = radius * scale * 1.41421356f * dims.y / 240.0f;
            float spin_from = static_cast<float>(from.reticle_spin & 0x7F);
            float spin_to = static_cast<float>(s.reticle_spin & 0x7F);
            if (spin_to < spin_from) {
                spin_to += 128.0f;
            }
            float spin = (spin_from + (spin_to - spin_from) * t) * (180.0f / 64.0f);
            reticle->SetProperty("left", std::to_string(reticle_x) + "px");
            reticle->SetProperty("top", std::to_string(reticle_y) + "px");
            for (int i = 0; i < 4; i++) {
                paint(reticle_art[i], "arrow", target_size(arrow_dp * dp), s.reticle_color);
                pulse(reticle_art[i], reticle_opacity);
                char transform[96];
                snprintf(transform, sizeof(transform), "rotate(%.2fdeg) translateY(%.2fpx)", spin + 45.0f + 90.0f * i,
                         -reticle_reach);
                reticle_arrows[i]->SetProperty("transform", transform);
            }
        }
        reticle->SetProperty("opacity", std::to_string(reticle_opacity));
        reticle->SetProperty("visibility", reticle_opacity > 0.01f ? "visible" : "hidden");

        // marker over targetable actors
        bool marker_up = s.arrow_alpha != 0;
        bool marker_appearing = marker_opacity < 0.02f;
        marker_opacity = marker_up ? std::min(1.0f, marker_opacity + delta_seconds / 0.15f)
                                   : std::max(0.0f, marker_opacity - delta_seconds / 0.08f);
        if (marker_up) {
            const recompui::HudState& from = marker_appearing || prev.state.arrow_alpha == 0 ? s : prev.state;
            float x = screen_x(from.arrow_x + (s.arrow_x - from.arrow_x) * t);
            float y = screen_y(from.arrow_y + (s.arrow_y - from.arrow_y) * t);
            float height = from.arrow_height + (s.arrow_height - from.arrow_height) * t;
            float size = std::clamp(height * 0.5f * dims.y * marker_scale, marker_min_dp * dp, marker_max_dp * dp);
            // thrown up and down, landing at both ends
            float phase = std::fmod(glow_time, marker_bounce_time) / marker_bounce_time;
            float rise = 4.0f * phase * (1.0f - phase) * marker_bounce * size;
            float landing = std::min(phase, 1.0f - phase) * marker_bounce_time / marker_squash_time;
            float squash = marker_squash * std::exp(-landing * landing);
            attention->SetProperty("width", std::to_string(size) + "px");
            attention->SetProperty("height", std::to_string(size) + "px");
            attention->SetProperty("left", std::to_string(x - size * 0.5f) + "px");
            attention->SetProperty("top", std::to_string(y - size * marker_tip - rise) + "px");
            char transform[48];
            snprintf(transform, sizeof(transform), "scale(%.3f, %.3f)", 1.0f + squash * 0.6f, 1.0f - squash);
            attention->SetProperty("transform", transform);
            paint(attention_art, "marker", target_size(size), s.arrow_color);
        }
        pulse(attention_art, marker_opacity);
        attention->SetProperty("opacity", std::to_string(marker_opacity));
        attention->SetProperty("visibility", marker_opacity > 0.01f ? "visible" : "hidden");
        // target prompts go on its right
        float anchor_x = reticle_x + reticle_reach + (arrow_reach_dp + target_gap_dp) * dp;
        float anchor_y = reticle_y;

        // action prompt next to Link, fading in and out. Talk or check on the locked-on actor goes next to them instead.
        if (s.action != action_held) {
            action_held = s.action;
            action_held_time = 0.0f;
        } else {
            action_held_time += delta_seconds;
        }
        // checked before the fade advances, it's already past zero on the first frame shown
        bool appearing = action_opacity < 0.02f;
        auto named = [](uint32_t a) { return a < std::size(action_names) && action_names[a] != nullptr; };
        // a new action once it has held, until then the current one stays. No action hides it right away.
        uint32_t prompt = !named(s.action)                       ? 0xFF
                          : action_held_time >= action_hold_time ? s.action
                          : appearing                            ? 0xFF
                                                                 : action_shown;
        bool has_action = named(prompt);
        bool action_at_target = has_action && locked && (prompt == action_speak || prompt == action_check);
        bool has_target = locked && (s.target_kind == TARGET_TALK || s.target_kind == TARGET_INFO);
        float action_target = has_action ? s.action_alpha / 255.0f : 0.0f;
        action_opacity +=
            (action_target - action_opacity) *
            (action_target > action_opacity ? step : easing::follow(1.0f / action_out_rate, delta_seconds));
        if (has_action && prompt != action_shown) {
            // a change while visible fades the new word in instead of swapping it
            action_label_age = appearing ? label_swap_time : 0.0f;
            action_shown = prompt;
            action_label->SetInnerRML(action_names[prompt]);
        }
        // Opacity is inherited by value, not multiplied, so a word fading in on its own includes the prompt's, then goes
        // back to following it
        if (action_label_age < label_swap_time) {
            action_label_age += delta_seconds;
            action_label->SetProperty(
                "opacity", std::to_string(easing::quad_out(action_label_age / label_swap_time) * action_opacity));
            action_label_own = true;
        } else if (action_label_own) {
            action_label->RemoveProperty("opacity");
            action_label_own = false;
        }
        std::string glyph = recompui::bound_glyph(recomp::GameInput::A, "A");
        if (glyph != action_glyph) {
            action_glyph = glyph;
            action_button->SetInnerRML(glyph);
        }
        float prompt_height = action_height_dp * dp;
        if (has_action) {
            float x, y;
            if (action_at_target) {
                x = anchor_x;
                y = anchor_y - prompt_height * (has_target ? 1.0f : 0.5f);
            } else {
                // use the latest position on first show so it doesn't slide in from somewhere else
                float link_x = appearing ? next.state.link_x : lerp(prev.state.link_x, next.state.link_x);
                float link_y = appearing ? next.state.link_y : lerp(prev.state.link_y, next.state.link_y);
                x = screen_x(link_x) + action_offset_dp * dp;
                y = screen_y(link_y) - prompt_height * 0.5f;
            }
            x = std::clamp(x, 0.0f, std::max(0.0f, dims.x - action->GetChild(0)->GetOffsetWidth()));
            if (appearing) {
                action_x = x;
                action_y = y;
            } else {
                action_x += (x - action_x) * follow;
                action_y += (y - action_y) * follow;
            }
            action->SetProperty("left", std::to_string(action_x) + "px");
            action->SetProperty("top", std::to_string(action_y) + "px");
        }
        action->SetProperty("opacity", std::to_string(action_opacity));
        action->SetProperty("visibility", action_opacity > 0.01f ? "visible" : "hidden");

        // C up on the locked-on actor, talk or a hint
        bool target_appearing = target_opacity < 0.02f;
        target_opacity += ((has_target ? alpha : 0.0f) - target_opacity) * step;
        if (has_target && s.target_kind != target_shown) {
            target_shown = s.target_kind;
            target_label->SetInnerRML(s.target_kind == TARGET_TALK ? "Talk" : "Info");
        }
        std::string up_glyph = recompui::bound_glyph(recomp::GameInput::C_UP, "C");
        if (up_glyph != target_glyph) {
            target_glyph = up_glyph;
            target_button->SetInnerRML(up_glyph);
        }
        if (has_target) {
            float x = anchor_x;
            float y = anchor_y - prompt_height * (action_at_target && action_opacity > 0.02f ? 0.0f : 0.5f);
            x = std::clamp(x, 0.0f, std::max(0.0f, dims.x - target->GetChild(0)->GetOffsetWidth()));
            if (target_appearing) {
                target_x = x;
                target_y = y;
            } else {
                target_x += (x - target_x) * follow;
                target_y += (y - target_y) * follow;
            }
            target->SetProperty("left", std::to_string(target_x) + "px");
            target->SetProperty("top", std::to_string(target_y) + "px");
        }
        target->SetProperty("opacity", std::to_string(target_opacity));
        target->SetProperty("visibility", target_opacity > 0.01f ? "visible" : "hidden");
    }
} // namespace hud_view
