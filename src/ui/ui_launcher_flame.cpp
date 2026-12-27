#include "ui_launcher_view.h"

// The logo's fire: a soft backlight behind it and embers rising past it.

namespace {
    constexpr int ember_count = 16;

    // one ember, with its own timing so they don't move together
    struct Ember {
        Rml::Element* element = nullptr;
        float x = 0.0f;
        float speed = 0.0f;
        float size = 0.0f;
        float phase = 0.0f;
        float sway = 0.0f;
        // last set values, so a frame only touches what changed
        float last_alpha = -1.0f;
        float last_x = 0.0f;
        float last_y = 0.0f;
    };

    struct {
        std::vector<Ember> embers;
        Rml::Element* core = nullptr;
        float core_alpha = -1.0f;
    } flame;

    std::string art(const char* name) {
        return recompui::image_src(std::string("frontend/") + name);
    }
} // namespace

namespace launcher_view {
    void load_flame_art() {
        art("core.png");
        art("ember.png");
    }

    void build_flame() {
        Rml::ElementDocument* doc = layer->document;
        float logo_h = logo_box_dp * fe.logo_px_h / fe.logo_px_w;

        flame.core = doc->GetElementById("core");
        flame.core->SetAttribute("src", art("core.png"));
        flame.core->SetProperty("visibility", "visible");
        flame.core->SetProperty("left", to_dp(logo_box_dp * 0.5f - 800.0f));
        flame.core->SetProperty("top", to_dp(logo_h * 0.5f - 560.0f));
        flame.core->SetProperty("width", to_dp(1600.0f));
        flame.core->SetProperty("height", to_dp(1120.0f));

        Rml::Element* embers = doc->GetElementById("embers");
        for (int i = 0; i < ember_count; i++) {
            Ember e;
            e.size = 8.0f + noise::hash(i * 4 + 1, 0, 0) * 26.0f;
            e.x = -60.0f + noise::hash(i * 4 + 2, 0, 0) * (logo_box_dp + 120.0f);
            e.speed = 22.0f + noise::hash(i * 4 + 3, 0, 0) * 60.0f * (e.size < 18.0f ? 1.0f : 0.6f);
            e.phase = noise::hash(i * 4 + 4, 0, 0);
            e.sway = 14.0f + noise::hash(i * 4 + 5, 0, 0) * 36.0f;
            e.element = add_image(embers, art("ember.png"));
            e.element->SetProperty("left", to_dp(e.x - e.size * 0.5f));
            e.element->SetProperty("top", to_dp(logo_h * 0.92f - e.size * 0.5f));
            e.element->SetProperty("width", to_dp(e.size));
            e.element->SetProperty("height", to_dp(e.size));
            e.element->SetProperty("opacity", "0");
            flame.embers.push_back(e);
        }
    }

    void animate_flame(float t, float fade) {
        // their own opacity replaces the logo's, so the fade into Settings goes in too
        fade *= flame.core->GetParentNode()->GetComputedValues().opacity();
        float flicker = 0.9f + 0.1f * std::sin(t * 9.0f) * std::sin(t * 2.3f);
        float core_alpha = fade * (0.32f + 0.06f * std::sin(t * 1.3f)) * flicker;
        if (std::abs(core_alpha - flame.core_alpha) > 0.01f) {
            flame.core_alpha = core_alpha;
            flame.core->SetProperty("opacity", std::to_string(core_alpha));
        }
        for (Ember& e : flame.embers) {
            float life = std::fmod(t * e.speed / 520.0f + e.phase, 1.0f);
            float dx = std::sin(t * 0.8f + e.phase * 20.0f) * e.sway * life;
            float dy = -life * 560.0f;
            float twinkle = 0.6f + 0.4f * std::sin(t * 7.0f + e.phase * 40.0f);
            float a = std::min(1.0f, life * 5.0f) * std::min(1.0f, (1.0f - life) * 1.8f) * twinkle * fade;
            if (std::abs(dx - e.last_x) > 0.5f || std::abs(dy - e.last_y) > 0.5f) {
                e.last_x = dx;
                e.last_y = dy;
                char transform[64];
                snprintf(transform, sizeof(transform), "translate(%.1fdp, %.1fdp)", dx, dy);
                e.element->SetProperty("transform", transform);
            }
            if (std::abs(a - e.last_alpha) > 0.01f) {
                e.last_alpha = a;
                e.element->SetProperty("opacity", std::to_string(a));
            }
        }
    }
} // namespace launcher_view
