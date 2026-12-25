#include "ui_hud_view.h"
#include "ui_assets.h"

#include "tml_support.h"

// C buttons under the hearts: the item and ammo in each, and its bound key.

namespace hud_view {
    Slot c_slots[3];
    Rml::Element* c_slot_elements[3] = {};

    namespace {
        int c_icon_count = 0;
        const recomp::GameInput c_inputs[3] = { recomp::GameInput::C_LEFT, recomp::GameInput::C_DOWN,
                                                recomp::GameInput::C_RIGHT };
        // disc size in dp
        constexpr float disc_dp = 64.0f;
        float disc_scale = 0.0f;

        // disc art drawn for the closest size up, sizes are the disc's width without the shadow
        void set_disc(Rml::Element* el, float px) {
            el->SetAttribute("src", "?/hud/slot_" + std::to_string(heart_size(px)));
            el->SetProperty("visibility", "visible");
        }
    } // namespace

    void update_c_buttons(const Frame& f) {
        const recompui::HudState& s = f.s();
        float delta_seconds = f.dt;
        if (f.dp != disc_scale) {
            disc_scale = f.dp;
            for (Slot& slot : c_slots) {
                set_disc(slot.disc, disc_dp * f.dp);
            }
        }

        for (int i = 0; i < 3; i++) {
            Slot& slot = c_slots[i];
            // the game dims the buttons while paused, but not behind the pause menu
            float c_alpha = recompui::pause_menu_visible()
                                ? 1.0f
                                : f.lerp(f.prev.state.c_alpha[i], f.next.state.c_alpha[i]) / 255.0f;
            c_slot_elements[i]->SetProperty("opacity", std::to_string(c_alpha));
            uint8_t item = s.c_items[i];
            std::string src;
            if (item != 0xFF) {
                if (!recompui::hd_item_src(item).empty()) {
                    src = recompui::hd_item_src(item);
                } else if (!s.c_icons[i].empty()) {
                    // TML's own items, from the game's texture
                    if (s.c_icons[i] != slot.pixels || slot.src.rfind("?/hud/citem_", 0) != 0) {
                        slot.pixels = s.c_icons[i];
                        src = "?/hud/citem_" + std::to_string(c_icon_count++);
                        recompui::queue_image_from_bytes_rgba32(src, slot.pixels, 32, 32);
                    } else {
                        src = slot.src;
                    }
                }
            }
            if (src != slot.src) {
                if (hud_ready && !src.empty()) {
                    slot.swap_age = 0.0f;
                }
                slot.src = src;
                slot.item->SetAttribute("src", src);
                slot.item->SetProperty("visibility", src.empty() ? "hidden" : "visible");
            }
            // A new item fades in and settles. Opacity is inherited by value, not multiplied, so while the icon has its own it
            // includes the button's, then goes back to following it.
            slot.swap_age += delta_seconds;
            bool swap = slot.swap_age < item_swap_time;
            if (swap || slot.swapping) {
                float e = easing::quad_out(slot.swap_age / item_swap_time);
                if (swap) {
                    slot.item->SetProperty("opacity", std::to_string(e * c_alpha));
                    slot.item->SetProperty("transform", "scale(" + std::to_string(1.1f - 0.1f * e) + ")");
                } else {
                    slot.item->RemoveProperty("opacity");
                    slot.item->SetProperty("transform", "none");
                }
                slot.swapping = swap;
            }
            std::string glyph = recompui::bound_glyph(c_inputs[i], "C");
            if (glyph != slot.glyph) {
                slot.glyph = glyph;
                slot.bind->SetInnerRML(glyph);
            }
            std::string ammo;
            uint32_t ammo_word = s.c_ammo[i];
            if (item != 0xFF && ammo_word != 0xFFFFFFFF) {
                ammo = digits_rml(std::to_string(ammo_word & 0xFFFF).c_str(), 36.0f) + "|" +
                       std::to_string(ammo_word >> 16);
            }
            if (ammo != slot.ammo_rml) {
                if (hud_ready && !ammo.empty() && !slot.ammo_rml.empty()) {
                    slot.ammo_age = 0.0f;
                }
                slot.ammo_rml = ammo;
                size_t bar = ammo.rfind('|');
                set_digits(slot.ammo, ammo.empty() ? "" : ammo.substr(0, bar));
                slot.ammo_state = ammo.empty() ? 0 : std::stoi(ammo.substr(bar + 1));
            }
            paint_digits(slot.ammo, count_color(slot.ammo_state));
            slot.ammo_age += delta_seconds;
            bool ammo_pop = slot.ammo_age < ammo_pop_time;
            if (ammo_pop || slot.ammo_popping) {
                char transform[48];
                snprintf(transform, sizeof(transform), "scale(%.4f)",
                         1.0f + counter_pop * pop_curve(slot.ammo_age, ammo_pop_time));
                slot.ammo->SetProperty("transform", ammo_pop ? transform : "none");
                slot.ammo_popping = ammo_pop;
            }
        }
    }
} // namespace hud_view
