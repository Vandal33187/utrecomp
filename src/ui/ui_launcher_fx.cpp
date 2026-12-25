#include "ui_launcher_view.h"

// TML's title effects: the logo in its fire (ui_launcher_flame.cpp), the leaves falling through the title scene, and
// the sunlight and fireflies (ui_launcher_light.cpp).

namespace launcher_view {
    void build_light();
    void animate_light(float t, float fade);
} // namespace launcher_view

namespace {
    constexpr launcher_view::Flame logo_flame = { "frontend", 512.0f, 306.0f, 53.0f, 88.0f, 406.0f };
    constexpr int leaf_count = 10;
    constexpr int leaf_colors = 4;

    // one leaf falling through the title scene
    struct Leaf {
        Rml::Element* element = nullptr;
        float x = 0.0f; // 0 to 1 across the screen
        float size = 0.0f;
        float speed = 0.0f; // screen heights per second
        float phase = 0.0f;
        float sway = 0.0f;
        float spin = 0.0f;
        float flip = 0.0f;
        std::string last_transform;
        float last_alpha = -1.0f;
    };

    std::vector<Leaf> falling;
} // namespace

namespace launcher_view {

    std::string leaf_src(int color) {
        return recompui::image_src("frontend/leaf_" + std::to_string(color) + ".png");
    }

    // decoded on another thread, the fire alone is 72 frames
    void load_logo_art() {
        std::vector<char> bytes = recompui::read_asset("tml_logo.png");
        int w = 0, h = 0, channels = 0;
        if (!stbi_info_from_memory(reinterpret_cast<const stbi_uc*>(bytes.data()), static_cast<int>(bytes.size()), &w,
                                   &h, &channels)) {
            return;
        }
        fe.logo_px_w = w;
        fe.logo_px_h = h;
        fe.logo_dp_per_px = logo_box_dp / w;
        art_thread = std::thread([]() {
            for (const char* name : { "tml_logo.png", "frontend/logo_shadow.png", "frontend/shade.png",
                                      "frontend/shaft.png", "frontend/firefly.png" }) {
                recompui::image_src(name);
            }
            for (int i = 0; i < leaf_colors; i++) {
                leaf_src(i);
            }
            load_flame_art(logo_flame);
            fe.fx_ready = true;
        });
    }

    // context is open, the art is loaded
    void build_fx() {
        Rml::ElementDocument* doc = layer->document;
        float k = fe.logo_dp_per_px;
        Rml::Element* logo = doc->GetElementById("logo");
        logo->SetProperty("visibility", "visible");
        logo->SetProperty("left", to_dp(0.0f));
        logo->SetProperty("top", to_dp(0.0f));
        logo->SetProperty("width", to_dp(fe.logo_px_w * k));
        logo->SetProperty("height", to_dp(fe.logo_px_h * k));
        logo->SetAttribute("src", recompui::image_src("tml_logo.png"));
        // logo shadow, slightly below it
        Rml::Element* shadow = doc->GetElementById("logo-shadow");
        float pad = logo_shadow_pad * k;
        shadow->SetProperty("visibility", "visible");
        shadow->SetProperty("left", to_dp(-pad));
        shadow->SetProperty("top", to_dp(-pad + logo_shadow_drop_dp));
        shadow->SetProperty("width", to_dp((fe.logo_px_w + logo_shadow_pad * 2) * k));
        shadow->SetProperty("height", to_dp((fe.logo_px_h + logo_shadow_pad * 2) * k));
        shadow->SetAttribute("src", recompui::image_src("frontend/logo_shadow.png"));
        doc->GetElementById("shade")->SetAttribute("src", recompui::image_src("frontend/shade.png"));
        build_light();
        build_flame(logo_flame);

        // leaves falling through the scene, the smaller ones farther away: slower and darker
        Rml::Element* leaves = doc->GetElementById("leaves");
        for (int i = 0; i < leaf_count; i++) {
            Leaf l;
            float depth = noise::hash(i * 8 + 1, 3, 0);
            l.size = 26.0f + depth * 30.0f;
            l.x = noise::hash(i * 8 + 2, 3, 0);
            l.speed = 0.035f + depth * 0.04f + noise::hash(i * 8 + 3, 3, 0) * 0.015f;
            l.phase = noise::hash(i * 8 + 4, 3, 0);
            l.sway = 30.0f + noise::hash(i * 8 + 5, 3, 0) * 50.0f;
            l.spin = (noise::hash(i * 8 + 6, 3, 0) - 0.5f) * 90.0f;
            l.flip = 0.8f + noise::hash(i * 8 + 7, 3, 0) * 1.6f;
            l.element = add_image(leaves, leaf_src(i % leaf_colors));
            l.element->SetProperty("left", std::to_string(l.x * 100.0f) + "%");
            l.element->SetProperty("top", to_dp(-l.size));
            l.element->SetProperty("width", to_dp(l.size));
            l.element->SetProperty("height", to_dp(l.size));
            l.element->SetProperty("opacity", "0");
            // farther ones sit back in the dark
            l.element->SetProperty("image-color", depth < 0.35f ? "#b0b0b0" : "#ffffff");
            falling.push_back(l);
        }
        fe.fx_built = true;
    }

    void reset_fx() {
        reset_flame();
    }

    // context is open
    void animate_fx(float t) {
        float fade = std::min(1.0f, t / 1.4f);
        animate_flame(t, fade);
        animate_light(t, fade);

        float height = fe.doc->GetClientHeight() + 80.0f;
        for (Leaf& l : falling) {
            float life = std::fmod(t * l.speed + l.phase, 1.0f);
            float y = life * height;
            float x =
                l.sway * std::sin(t * 0.7f + l.phase * 17.0f) + l.sway * 0.4f * std::sin(t * 1.9f + l.phase * 5.0f);
            float turn = l.spin * t + 35.0f * std::sin(t * 1.1f + l.phase * 9.0f);
            // tumbling as it falls, never fully edge on
            float flip = std::cos(t * l.flip + l.phase * 11.0f);
            flip = std::copysign(0.25f + 0.75f * std::abs(flip), flip);
            char transform[96];
            snprintf(transform, sizeof(transform), "translate(%.0fpx, %.0fpx) rotate(%.0fdeg) scale(%.2f, 1)", x, y,
                     turn, flip);
            if (l.last_transform != transform) {
                l.last_transform = transform;
                l.element->SetProperty("transform", transform);
            }
            float a = fade * std::min(1.0f, life * 12.0f) * 0.9f;
            if (std::abs(a - l.last_alpha) > 0.01f) {
                l.last_alpha = a;
                l.element->SetProperty("opacity", std::to_string(a));
            }
        }
    }
} // namespace launcher_view
