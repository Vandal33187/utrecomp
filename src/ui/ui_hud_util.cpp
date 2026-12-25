#include "ui_hud_view.h"

namespace hud_view {
    int heart_size(float px) {
        for (int size : heart_sizes) {
            if (size >= px) {
                return size;
            }
        }
        return heart_sizes[std::size(heart_sizes) - 1];
    }

    int target_size(float px) {
        for (int size : target_sizes) {
            if (size >= px) {
                return size;
            }
        }
        return target_sizes[std::size(target_sizes) - 1];
    }

    std::string digits_rml(const char* digits, float height_dp) {
        std::string out;
        for (const char* c = digits; *c != '\0'; c++) {
            char width[32];
            snprintf(width, sizeof(width), "%.2fdp", digit_aspect[*c - '0'] * height_dp);
            out += "<img class=\"digit-img\" src=\"?/hud/digit_" + std::string(1, *c) + "_" +
                   std::to_string(digit_size) + "\" style=\"width: " + width + "\"/>";
        }
        return out;
    }

    void set_digits(Rml::Element* element, const std::string& rml) {
        element->SetInnerRML(rml);
        element->RemoveAttribute("paint");
    }

    // the game's own: green when full, gray when empty
    const char* count_color(int state) {
        return state == 1 ? "#78ff00" : state == 2 ? "#646464" : "#ffffff";
    }

    // digits are painted one by one, a rule on the counter for its digits didn't apply when the state changed
    void paint_digits(Rml::Element* element, const char* color) {
        if (element->GetAttribute<Rml::String>("paint", "") == color) {
            return;
        }
        element->SetAttribute("paint", Rml::String(color));
        for (int i = 0; i < element->GetNumChildren(); i++) {
            element->GetChild(i)->SetProperty("image-color", color);
        }
    }

    // number pop and tint, once per frame. Both clear themselves when done.
    void update_counter_fx(Rml::Element* element, Counter& counter, float dt) {
        counter.pop_age += dt;
        counter.tint_age += dt;
        bool pop = counter.pop_age < counter_pop_time;
        if (pop || counter.popping) {
            char transform[48];
            snprintf(transform, sizeof(transform), "scale(%.4f)",
                     1.0f + counter_pop * pop_curve(counter.pop_age, counter_pop_time));
            element->SetProperty("transform", pop ? transform : "none");
            counter.popping = pop;
        }
        bool tint = counter.tint_age < counter_tint_time;
        if (tint || counter.tinting) {
            float t = tint ? 1.0f - counter.tint_age / counter_tint_time : 0.0f;
            // toward green on a gain and red on a loss
            int r = counter.tint_dir > 0 ? 255 - static_cast<int>(130 * t) : 255;
            int g = counter.tint_dir > 0 ? 255 : 255 - static_cast<int>(165 * t);
            int b = counter.tint_dir > 0 ? 255 - static_cast<int>(197 * t) : 255 - static_cast<int>(175 * t);
            char color[32];
            snprintf(color, sizeof(color), "rgb(%d, %d, %d)", r, g, b);
            counter.tinting = tint;
            if (tint) {
                paint_digits(element, color);
            }
        }
        if (!counter.tinting) {
            paint_digits(element, count_color(counter.state));
        }
    }

    // steps a counter's shown number toward the game's
    void step_counter(Counter& counter, float target, float dt) {
        if (counter.shown < 0.0f) {
            counter.shown = target;
        }
        float diff = target - counter.shown;
        float reach = std::max(counter_min_speed, std::abs(diff) / counter_time) * dt;
        counter.shown += std::clamp(diff, -reach, reach);
        int value = static_cast<int>(std::lround(counter.shown));
        if (value == counter.value) {
            return;
        }
        if (counter.value >= 0) {
            counter.pop_age = 0.0f;
            counter.tint_age = 0.0f;
            counter.tint_dir = value > counter.value ? 1 : -1;
        }
        counter.value = value;
    }
} // namespace hud_view
