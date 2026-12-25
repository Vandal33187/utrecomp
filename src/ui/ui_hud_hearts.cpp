#include "ui_hud_view.h"

// Heart row: each fills, empties and pops on its own, and the one at the edge of health beats.

namespace hud_view {
    Rml::Element* hearts[max_hearts] = {};

    namespace {
        struct HeartAnim {
            int fill = -1;
            float pop_age = -1.0f;
            float pop_amount = 0.0f;
            float pop_time = 0.0f;
            float pop_delay = 0.0f;
            float appear = 1.0f;
            bool fading = false;
            // opacity is inherited by value, not multiplied, so a heart setting its own has to include the row's
            bool own_opacity = false;
            // eased toward the beating heart's size and beat, so the beat doesn't jump to the next heart
            float size_scale = 1.0f;
            float beat_weight = 0.0f;
        };
        HeartAnim heart_anim[max_hearts];
        std::string heart_image[max_hearts];
        float shown_health = -1.0f;
        int heart_rows = -1;

        // 0 empty, 1 to 3 quarters, 4 full
        int heart_fill(int index, int health) {
            int full = health / 0x10;
            int fraction = health % 0x10;
            if (index < full) {
                return 4;
            }
            if (index > full || fraction == 0) {
                return 0;
            }
            return fraction <= 5 ? 1 : fraction <= 10 ? 2 : 3;
        }
    } // namespace

    void reset_hearts() {
        shown_health = -1.0f;
    }

    void update_hearts(const Frame& f) {
        const recompui::HudState& s = f.s();
        float delta_seconds = f.dt;
        float heart_px = f.heart_px;
        float alpha = f.alpha;
        float beat = f.beat;
        int count = std::clamp<int>(s.health_capacity / 0x10, 0, max_hearts);
        // damage shows right away, healing fills in over the frames between the game's ticks
        float health_target = static_cast<float>(s.health);
        if (shown_health < 0.0f || !hud_ready || health_target < shown_health) {
            shown_health = health_target;
        } else {
            easing::approach(shown_health, health_target, heal_tau, delta_seconds);
            if (health_target - shown_health < 0.5f) {
                shown_health = health_target;
            }
        }
        int health = static_cast<int>(std::lround(shown_health));
        int beating = health / 0x10 - (health % 0x10 == 0 ? 1 : 0);

        float scale_follow = easing::follow(heart_scale_tau, delta_seconds);
        int heals = 0;
        for (int i = 0; i < max_hearts; i++) {
            Rml::Element* heart = hearts[i];
            HeartAnim& anim = heart_anim[i];
            if (i >= count) {
                if (!heart_image[i].empty()) {
                    heart->SetProperty("display", "none");
                    heart_image[i].clear();
                }
                continue;
            }
            int fill = heart_fill(i, health);
            bool appearing = heart_image[i].empty();
            float size_target = i == beating ? beat_scale : 1.0f;
            float weight_target = i == beating ? 1.0f : 0.0f;
            if (appearing) {
                heart->RemoveProperty("opacity");
                anim = HeartAnim{};
                anim.size_scale = size_target;
                anim.beat_weight = weight_target;
                anim.appear = hud_ready ? 0.0f : 1.0f;
                anim.fading = hud_ready;
            } else if (fill != anim.fill && hud_ready) {
                bool lost = fill < anim.fill;
                anim.pop_age = 0.0f;
                anim.pop_amount = lost ? heart_lose_pop : heart_heal_pop;
                anim.pop_time = lost ? heart_lose_time : heart_heal_time;
                anim.pop_delay = lost ? 0.0f : heart_heal_stagger * heals++;
            }
            anim.fill = fill;

            // every heart uses the image for the beating size, so nothing swaps when the beat moves on
            int size = heart_size(heart_px * beat_scale);
            std::string image = "?/hud/heart_" + std::to_string(fill) + "_" + std::to_string(size);
            if (image != heart_image[i]) {
                if (heart_image[i].empty()) {
                    heart->SetProperty("display", "block");
                }
                heart->SetAttribute("src", image);
                heart_image[i] = image;
            }

            anim.size_scale += (size_target - anim.size_scale) * scale_follow;
            anim.beat_weight += (weight_target - anim.beat_weight) * scale_follow;
            float scale = anim.size_scale * (1.0f - 0.32f * beat * anim.beat_weight);
            if (anim.pop_age >= 0.0f) {
                anim.pop_age += delta_seconds;
                float p = (anim.pop_age - anim.pop_delay) / anim.pop_time;
                if (p >= 1.0f) {
                    anim.pop_age = -1.0f;
                } else if (p > 0.0f) {
                    scale *= 1.0f + anim.pop_amount * std::sin(pi * p);
                }
            }
            if (anim.fading) {
                anim.appear = std::min(1.0f, anim.appear + delta_seconds / heart_appear_time);
                float e = easing::quad_out(anim.appear);
                scale *= 0.6f + 0.4f * e;
                heart->SetProperty("opacity", std::to_string(e * alpha));
                anim.fading = anim.appear < 1.0f;
                anim.own_opacity = true;
            } else if (anim.own_opacity) {
                // back to the row's
                heart->RemoveProperty("opacity");
                anim.own_opacity = false;
            }
            heart->SetProperty("transform", "scale(" + std::to_string(scale) + ")");
            heart->SetProperty("z-index", i == beating ? "1" : "0");
        }
        hearts[0]->GetParentNode()->SetProperty("opacity", std::to_string(alpha));

        // rupees go right under the last heart row
        int rows = std::max(1, (count + hearts_per_row - 1) / hearts_per_row);
        if (rows != heart_rows) {
            heart_rows = rows;
            rupees->SetProperty("top", std::to_string(hearts_top_dp + (rows - 1) * heart_step_dp + 38.0f) + "dp");
        }
    }
} // namespace hud_view
