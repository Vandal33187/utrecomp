#include "ui_launcher_view.h"

// The logo's flame: a looping flip-book of fire licking up off the logo's outline, a soft backlight behind it and
// embers rising past it.

namespace {
    constexpr int fire_frames = 72;
    constexpr float fire_fps = 30.0f;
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
        std::vector<Rml::Element*> frames;
        Rml::Element* fire = nullptr;
        int frame = -1;
        std::vector<Ember> embers;
        Rml::Element* core = nullptr;
        float core_alpha = -1.0f;
        float level = -1.0f;
        float sx = 0.0f;
        float sy = 0.0f;
    } flame;

    std::string art(const launcher_view::Flame& f, const std::string& name) {
        return recompui::image_src(std::string(f.folder) + "/" + name);
    }

    std::string frame_src(const launcher_view::Flame& f, int frame) {
        char name[32];
        snprintf(name, sizeof(name), "fire/%02d.png", frame);
        return art(f, name);
    }
} // namespace

namespace launcher_view {
    void load_flame_art(const Flame& f) {
        art(f, "core.png");
        art(f, "ember.png");
        for (int i = 0; i < fire_frames && !art_cancel; i++) {
            frame_src(f, i);
        }
    }

    void build_flame(const Flame& f) {
        Rml::ElementDocument* doc = layer->document;
        float logo_h = logo_box_dp * fe.logo_px_h / fe.logo_px_w;

        flame.core = doc->GetElementById("core");
        flame.core->SetAttribute("src", art(f, "core.png"));
        flame.core->SetProperty("visibility", "visible");
        flame.core->SetProperty("left", to_dp(logo_box_dp * 0.5f - 800.0f));
        flame.core->SetProperty("top", to_dp(logo_h * 0.5f - 560.0f));
        flame.core->SetProperty("width", to_dp(1600.0f));
        flame.core->SetProperty("height", to_dp(1120.0f));

        // Each frame is its own image and only one shows at a time. Swapping one image's source made each frame reload
        // when it came around, and the fire blinked out meanwhile.
        flame.fire = doc->GetElementById("fire");
        flame.fire->SetProperty("transform-origin", "50% 85%");
        float k = logo_box_dp / f.logo_width;
        float w = f.width * k;
        float h = f.height * k;
        flame.fire->SetProperty("left", to_dp(-f.logo_x * k));
        flame.fire->SetProperty("top", to_dp(-f.logo_y * k));
        flame.fire->SetProperty("width", to_dp(w));
        flame.fire->SetProperty("height", to_dp(h));
        for (int i = 0; i < fire_frames; i++) {
            Rml::Element* e = add_image(flame.fire, frame_src(f, i));
            e->SetProperty("left", "0");
            e->SetProperty("top", "0");
            e->SetProperty("width", to_dp(w));
            e->SetProperty("height", to_dp(h));
            e->SetProperty("opacity", "0");
            flame.frames.push_back(e);
        }

        Rml::Element* embers = doc->GetElementById("embers");
        for (int i = 0; i < ember_count; i++) {
            Ember e;
            e.size = 8.0f + noise::hash(i * 4 + 1, 0, 0) * 26.0f;
            e.x = -60.0f + noise::hash(i * 4 + 2, 0, 0) * (logo_box_dp + 120.0f);
            e.speed = 22.0f + noise::hash(i * 4 + 3, 0, 0) * 60.0f * (e.size < 18.0f ? 1.0f : 0.6f);
            e.phase = noise::hash(i * 4 + 4, 0, 0);
            e.sway = 14.0f + noise::hash(i * 4 + 5, 0, 0) * 36.0f;
            e.element = add_image(embers, art(f, "ember.png"));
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
        int frame = static_cast<int>(t * fire_fps) % fire_frames;
        float breath = 0.97f + 0.03f * std::sin(t * 2.1f) + 0.02f * std::sin(t * 5.3f);
        float level = std::min(1.0f, fade * breath);
        // slow drift over the loop so it doesn't read as one repeating clip
        float sx = 1.0f + 0.018f * std::sin(t * 0.7f) + 0.01f * std::sin(t * 1.9f + 1.0f);
        float sy = 1.0f + 0.03f * std::sin(t * 0.53f + 2.0f) + 0.012f * std::sin(t * 1.3f);
        if (std::abs(sx - flame.sx) > 0.0005f || std::abs(sy - flame.sy) > 0.0005f) {
            flame.sx = sx;
            flame.sy = sy;
            flame.fire->SetProperty("transform", "scale(" + std::to_string(sx) + ", " + std::to_string(sy) + ")");
        }
        bool new_frame = frame != flame.frame;
        if (new_frame) {
            if (flame.frame >= 0) {
                flame.frames[flame.frame]->SetProperty("opacity", "0");
            }
            flame.frame = frame;
        }
        if (new_frame || std::abs(level - flame.level) > 0.01f) {
            flame.level = level;
            flame.frames[frame]->SetProperty("opacity", std::to_string(level));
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

    // the fire restarts from its first frame next time
    void reset_flame() {
        flame.core_alpha = -1.0f;
        flame.level = -1.0f;
        if (flame.frame >= 0) {
            flame.frames[flame.frame]->SetProperty("opacity", "0");
            flame.frame = -1;
        }
    }
} // namespace launcher_view
