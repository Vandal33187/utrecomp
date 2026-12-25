#include "ui_hud_view.h"
#include "ui_assets.h"

// Rupee and small key counts under the hearts: each counts toward the game's number, pops and tints.

namespace hud_view {
    Rml::Element* rupees = nullptr;
    Rml::Element* rupee_icon = nullptr;
    Rml::Element* rupee_count = nullptr;
    Rml::Element* keys = nullptr;
    Rml::Element* key_icon = nullptr;
    Rml::Element* key_count = nullptr;
    Rml::Element* boss_key_icon = nullptr;
    float digit_aspect[10] = {};
    int digit_size = 0;

    namespace {
        constexpr int item_boss_key = 0x74;

        Counter rupee_counter;
        Counter key_counter;
        int shown_keys = -2;
        int shown_boss_key = -1;
        std::string key_image;
        std::string rupee_text;
        std::string rupee_image;
    } // namespace

    void reset_counters() {
        rupee_counter = Counter{};
        key_counter = Counter{};
    }

    void update_counters(const Frame& f) {
        const recompui::HudState& s = f.s();
        float delta_seconds = f.dt;
        float heart_px = f.heart_px;

        std::string image = recompui::hud_rupee(rupee_dp, f.dp);
        if (image != rupee_image) {
            rupee_image = image;
            rupee_icon->SetAttribute("src", image);
        }
        // fixed width digits with leading zeros like the original, so the number doesn't shift
        step_counter(rupee_counter, static_cast<float>(std::min<uint32_t>(s.rupees, 9999)), delta_seconds);
        char digits[8];
        snprintf(digits, sizeof(digits), "%0*u", static_cast<int>(std::clamp<uint32_t>(s.rupee_digits, 2, 4)),
                 static_cast<unsigned>(rupee_counter.value));
        digit_size = heart_size(digit_height_dp * heart_px / heart_dp);
        std::string text = digits_rml(digits);
        if (text != rupee_text) {
            rupee_text = text;
            set_digits(rupee_count, text);
        }
        // green with a full wallet, gray with an empty one
        rupee_counter.state = s.rupees == 0 ? 2 : s.rupee_capacity != 0 && s.rupees >= s.rupee_capacity ? 1 : 0;
        update_counter_fx(rupee_count, rupee_counter, delta_seconds);
        rupees->SetProperty("opacity",
                            std::to_string(f.lerp(f.prev.state.counter_alpha, f.next.state.counter_alpha) / 255.0f));

        // small keys, dungeons only
        int key_total = std::min<int>(s.keys, 99);
        static int key_digit_size = 0;
        if (key_total >= 0) {
            step_counter(key_counter, static_cast<float>(key_total), delta_seconds);
        } else {
            key_counter = Counter{};
        }
        if (key_total != shown_keys || digit_size != key_digit_size) {
            shown_keys = key_total;
            key_digit_size = digit_size;
            keys->SetProperty("display", key_total >= 0 ? "flex" : "none");
            if (key_total >= 0) {
                set_digits(key_count, digits_rml(std::to_string(key_total).c_str()));
            }
        }
        if (key_total >= 0) {
            update_counter_fx(key_count, key_counter, delta_seconds);
        }
        std::string key_src = "?/hud/key_icon_" + std::to_string(heart_size(key_dp * f.dp));
        if (key_src != key_image) {
            key_image = key_src;
            key_icon->SetAttribute("src", key_src);
        }

        // boss key icon after the count, once Link has it
        const std::string& boss_src = recompui::hd_item_src(item_boss_key);
        int boss_key = s.boss_key && !boss_src.empty();
        if (boss_key != shown_boss_key) {
            shown_boss_key = boss_key;
            if (boss_key) {
                boss_key_icon->SetAttribute("src", boss_src);
            }
            boss_key_icon->SetProperty("display", boss_key ? "block" : "none");
        }
    }
} // namespace hud_view
