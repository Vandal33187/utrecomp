#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <string>
#include <vector>

#include "recomp_ui.h"
#include "tml_support.h"
#include "ui_assets.h"
#include "ui_easing.h"
#include "ultramodern/ultramodern.hpp"
#include "RmlUi/Core.h"
#include "../../lib/rt64/src/contrib/stb/stb_image.h"

// The last scene: Saria plays on the stump in the Deep Woods, then TML shows its title and "The End". The text is drawn
// here instead of TML's small textures, over light shafts through the canopy, fireflies and a few falling leaves. As
// Saria fades the fireflies gather around her and carry her up into the trees.

namespace {
    using Clock = std::chrono::steady_clock;
    using namespace std::chrono_literals;

    constexpr int finale_scene = 0x5B;

    constexpr int shaft_count = 4;
    constexpr int mote_count = 26;
    constexpr int leaf_count = 5;
    constexpr int leaf_colors = 4;

    // TML starts its title right after Saria is gone, patches/saria_ending.c delays her, and the clearing stays quiet a
    // bit longer
    constexpr float title_delay = 2.7f;
    // piece start times, seconds after "The End" starts showing
    constexpr float end_in = 2.6f;
    constexpr float spacing_in = 4.5f;
    constexpr float logo_at = 2.2f;
    constexpr float logo_in = 2.6f;
    // scene light and fireflies, after the finale starts
    constexpr float ambient_in = 4.0f;

    constexpr float end_spacing_from = 40.0f;
    constexpr float end_spacing = 12.0f;
    constexpr float logo_rise = 20.0f;
    constexpr float halo_strength = 0.24f;

    // Saria's farewell, in fractions of her fade (0 at the start, 1 when she's gone). The fireflies head for her a bit
    // before, a few at a time, rise with her, and come back to the clearing after
    constexpr float gather_from = -0.7f;
    constexpr float gather_length = 0.5f;
    constexpr float release_from = 0.55f;
    constexpr float release_length = 0.55f;
    constexpr float return_from = 1.3f;
    constexpr float return_length = 0.4f;
    // stagger between the first and last firefly
    constexpr float firefly_spread = 0.3f;
    constexpr float farewell_glow = 0.55f;
    // per second, once she's out of view
    constexpr float farewell_drop_rate = 1.5f;

    constexpr float logo_box_width = 600.0f;
    // logo shadow image padding per side, in logo pixels
    constexpr float logo_shadow_pad = 48.0f;

    struct Sprite {
        Rml::Element* element = nullptr;
        std::string transform;
        float alpha = -1.0f;
        // placement and motion, picked once
        float x = 0.0f;
        float y = 0.0f;
        float size = 0.0f;
        float speed = 0.0f;
        float phase = 0.0f;
        float sway = 0.0f;
        float spin = 0.0f;
        float flip = 0.0f;
        float strength = 0.0f;
        // firefly slot around Saria: height on her, distance out, start delay
        float lift = 0.0f;
        float reach = 0.0f;
        float order = 0.0f;
    };

    struct Signals {
        Clock::time_point finale{};
        Clock::time_point title{};
        int title_alpha = 0;
        recompui::SariaFarewell saria;
        Clock::time_point saria_stamp{};
    };

    // Saria's position on the layer in pixels, and farewell progress
    struct Farewell {
        float t = gather_from;
        float presence = 0.0f;
        float x = 0.0f;
        float feet = 0.0f;
        float head = 0.0f;
        bool placed = false;
    };

    std::mutex signal_mutex;
    Signals signals;

    recompui::Layer* layer = nullptr;
    Rml::Element* veil = nullptr;
    Rml::Element* halo = nullptr;
    Rml::Element* farewell_glow_element = nullptr;
    Farewell farewell;
    Clock::time_point last_frame{};
    Rml::Element* the_end = nullptr;
    // "The End" letter by letter, the space included
    std::vector<Rml::Element*> end_letters;
    Rml::Element* logo_box = nullptr;
    Rml::Element* logo = nullptr;
    Rml::Element* logo_shadow = nullptr;
    std::vector<Sprite> shafts;
    std::vector<Sprite> motes;
    std::vector<Sprite> leaves;

    bool showing = false;
    Clock::time_point ambient_start{};
    Clock::time_point title_start{};
    bool title_started = false;

    uint32_t seed = 0x7A11E9u;
    float random01() {
        seed = seed * 1664525u + 1013904223u;
        return (seed >> 8) / 16777216.0f;
    }

    float progress(float time, float start, float length) {
        return std::clamp((time - start) / length, 0.0f, 1.0f);
    }

    std::string dp(float value) {
        return std::to_string(value) + "dp";
    }

    void set_alpha(Sprite& s, float alpha) {
        if (std::abs(alpha - s.alpha) > 0.004f) {
            s.alpha = alpha;
            s.element->SetProperty("opacity", std::to_string(alpha));
        }
    }

    void set_transform(Sprite& s, const char* transform) {
        if (s.transform != transform) {
            s.transform = transform;
            s.element->SetProperty("transform", transform);
        }
    }

    Rml::Element* add_image(Rml::Element* parent, const std::string& src, const char* classes) {
        Rml::Element* raw = parent->AppendChild(parent->GetOwnerDocument()->CreateElement("img"));
        raw->SetAttribute("src", src);
        raw->SetClassNames(classes);
        return raw;
    }

    void build_sprites(Rml::ElementDocument* doc) {
        // shafts come down from the canopy at a slight lean, spread across the clearing
        constexpr float shaft_x[shaft_count] = { 14.0f, 31.0f, 57.0f, 74.0f };
        constexpr float shaft_w[shaft_count] = { 11.0f, 15.0f, 12.0f, 9.0f };
        constexpr float shaft_tilt[shaft_count] = { -13.0f, -9.0f, -11.0f, -7.0f };
        constexpr float shaft_strength[shaft_count] = { 0.12f, 0.17f, 0.14f, 0.1f };
        Rml::Element* light = doc->GetElementById("light");
        for (int i = 0; i < shaft_count; i++) {
            Sprite s;
            s.element = add_image(light, recompui::image_src("frontend/shaft.png"), "shaft");
            s.element->SetProperty("left", std::to_string(shaft_x[i]) + "%");
            s.element->SetProperty("width", std::to_string(shaft_w[i]) + "%");
            s.x = shaft_tilt[i];
            s.phase = random01() * 6.28f;
            s.strength = shaft_strength[i];
            shafts.push_back(s);
        }

        // fireflies stay in the lower part of the clearing, a few up in the trees
        Rml::Element* mote_parent = doc->GetElementById("motes");
        for (int i = 0; i < mote_count; i++) {
            Sprite s;
            s.element = add_image(mote_parent, recompui::image_src("frontend/firefly.png"), "mote");
            s.size = 16.0f + random01() * 22.0f;
            s.x = 4.0f + random01() * 92.0f;
            s.y = (i % 5 == 0 ? 18.0f : 42.0f) + random01() * 44.0f;
            s.speed = 0.15f + random01() * 0.25f;
            s.phase = random01() * 6.28f;
            s.sway = 30.0f + random01() * 50.0f;
            s.flip = 0.6f + random01() * 1.4f;
            s.lift = 0.12f + random01() * 0.85f;
            s.reach = 0.22f + random01() * 0.22f;
            s.order = random01();
            s.element->SetProperty("left", std::to_string(s.x) + "%");
            s.element->SetProperty("top", std::to_string(s.y) + "%");
            s.element->SetProperty("width", dp(s.size));
            s.element->SetProperty("height", dp(s.size));
            s.element->SetProperty("margin-left", dp(-s.size * 0.5f));
            s.element->SetProperty("margin-top", dp(-s.size * 0.5f));
            motes.push_back(s);
        }

        Rml::Element* leaf_parent = doc->GetElementById("leaves");
        for (int i = 0; i < leaf_count; i++) {
            Sprite s;
            s.element = add_image(
                leaf_parent, recompui::image_src("frontend/leaf_" + std::to_string(i % leaf_colors) + ".png"), "leaf");
            s.size = 34.0f + random01() * 16.0f;
            s.x = 8.0f + random01() * 84.0f;
            s.speed = 0.035f + random01() * 0.025f;
            s.phase = random01();
            s.sway = 40.0f + random01() * 50.0f;
            s.spin = (random01() - 0.5f) * 60.0f;
            s.flip = 1.2f + random01() * 1.6f;
            s.element->SetProperty("left", std::to_string(s.x) + "%");
            s.element->SetProperty("top", dp(-60.0f));
            s.element->SetProperty("width", dp(s.size));
            s.element->SetProperty("height", dp(s.size));
            leaves.push_back(s);
        }
    }

    void animate_ambient(float a) {
        float fade = easing::smoothstep(std::clamp(a / ambient_in, 0.0f, 1.0f));
        veil->SetProperty("opacity", std::to_string(fade));

        char transform[96];
        for (Sprite& s : shafts) {
            float breath = 0.75f + 0.25f * std::sin(a * 0.31f + s.phase);
            set_alpha(s, fade * s.strength * breath);
            snprintf(transform, sizeof(transform), "rotate(%.2fdeg)", s.x + 1.6f * std::sin(a * 0.17f + s.phase));
            set_transform(s, transform);
        }

        Rml::Context* context = layer->document->GetContext();
        Rml::Vector2i dims = context->GetDimensions();
        float ratio = context->GetDensityIndependentPixelRatio();
        const Farewell& f = farewell;
        float height = std::max(f.feet - f.head, 1.0f);
        float back = easing::smoothstep(progress(f.t, return_from, return_length));
        for (Sprite& s : motes) {
            float dx = s.sway * std::sin(a * s.speed + s.phase) +
                       s.sway * 0.35f * std::sin(a * s.speed * 2.7f + s.phase * 3.0f);
            float dy =
                s.sway * 0.6f * std::sin(a * s.speed * 0.8f + s.phase * 2.0f) - 10.0f * std::sin(a * 0.4f + s.phase);
            float pulse = std::max(0.0f, std::sin(a * s.flip + s.phase * 5.0f));
            float wander_alpha = fade * (0.2f + 0.8f * pulse * pulse);
            float gather =
                easing::smoothstep(progress(f.t, gather_from + firefly_spread * s.order, gather_length)) * f.presence;
            if (back > 0.0f || gather <= 0.0f) {
                snprintf(transform, sizeof(transform), "translate(%.1fdp, %.1fdp)", dx, dy);
                set_transform(s, transform);
                set_alpha(s, wander_alpha * (back > 0.0f ? std::max(back, 1.0f - f.presence) : 1.0f));
                continue;
            }

            // circling her, flattened so it reads as around her and not across, rising as she goes
            float release = easing::smoothstep(progress(f.t, release_from + 0.2f * s.order, release_length));
            float angle = s.phase + a * (0.9f + s.speed * 2.0f) + release * 2.5f;
            float radius = height * s.reach * (1.0f + 0.7f * release);
            float climb = height * (s.lift + 0.3f * easing::smoothstep(std::clamp(f.t, 0.0f, 1.0f))) +
                          height * 1.8f * std::pow(release, 1.6f);
            float orbit_x = f.x + radius * std::cos(angle);
            float orbit_y = f.feet - climb + radius * 0.28f * std::sin(angle);
            // dimmer while behind her
            float front = 0.5f + 0.5f * std::sin(angle);
            float near_alpha = fade * (0.6f + 0.4f * pulse * pulse) * (0.45f + 0.55f * front);

            float base_x = s.x * 0.01f * dims.x;
            float base_y = s.y * 0.01f * dims.y;
            float wander_x = base_x + dx * ratio;
            float wander_y = base_y + dy * ratio;
            // they fly in on a low arc
            float arc = std::sin(gather * 3.14159265f) * height * 0.3f;
            float x = wander_x + (orbit_x - wander_x) * gather - base_x;
            float y = wander_y + (orbit_y - wander_y) * gather - arc - base_y;
            snprintf(transform, sizeof(transform), "translate(%.1fpx, %.1fpx)", x, y);
            set_transform(s, transform);
            float alpha = wander_alpha + (near_alpha - wander_alpha) * gather;
            set_alpha(s, alpha * (1.0f - release * f.presence));
        }

        // soft light on her that grows as she fades and leaves with her
        float glow = farewell_glow * f.presence * easing::smoothstep(progress(f.t, -0.15f, 0.55f)) *
                     (1.0f - easing::smoothstep(progress(f.t, 0.6f, 0.5f))) * (0.9f + 0.1f * std::sin(a * 2.2f));
        farewell_glow_element->SetProperty("opacity", std::to_string(glow));
        if (glow > 0.0f) {
            float size = height * 2.6f;
            farewell_glow_element->SetProperty("left", std::to_string(f.x - size * 0.5f) + "px");
            farewell_glow_element->SetProperty("top", std::to_string(f.feet - height * 0.55f - size * 0.5f) + "px");
            farewell_glow_element->SetProperty("width", std::to_string(size) + "px");
            farewell_glow_element->SetProperty("height", std::to_string(size) + "px");
        }

        float fall = static_cast<float>(layer->document->GetClientHeight()) + 120.0f;
        for (Sprite& s : leaves) {
            float life = std::fmod(a * s.speed + s.phase, 1.0f);
            float x =
                s.sway * std::sin(a * 0.7f + s.phase * 17.0f) + s.sway * 0.4f * std::sin(a * 1.9f + s.phase * 5.0f);
            float turn = s.spin * a + 35.0f * std::sin(a * 1.1f + s.phase * 9.0f);
            float flip = std::cos(a * s.flip + s.phase * 11.0f);
            flip = std::copysign(0.25f + 0.75f * std::abs(flip), flip);
            snprintf(transform, sizeof(transform), "translate(%.0fpx, %.0fpx) rotate(%.0fdeg) scale(%.2f, 1)", x,
                     life * fall, turn, flip);
            set_transform(s, transform);
            set_alpha(s, fade * std::min(1.0f, life * 12.0f) * std::min(1.0f, (1.0f - life) * 6.0f) * 0.85f);
        }
    }

    void animate_title(float t, float a) {
        float end = easing::smoothstep(progress(t, 0.0f, end_in));
        the_end->SetProperty("opacity", std::to_string(end));
        // The letters close up from end_spacing_from to the title's own end_spacing, centered. Moved with transforms:
        // animating letter-spacing snapped to whole pixels and redid the layout and glow every frame, so it stepped.
        float spacing = easing::cubic_out(progress(t, 0.0f, spacing_in));
        float extra = (end_spacing_from - end_spacing) * (1.0f - spacing);
        float middle = end_letters.size() * 0.5f;
        for (size_t i = 0; i < end_letters.size(); i++) {
            end_letters[i]->SetProperty("transform", "translateX(" + dp(extra * (i - middle + 0.5f)) + ")");
        }

        float breath = 0.9f + 0.1f * std::sin(a * 0.8f);
        halo->SetProperty(
            "opacity", std::to_string(halo_strength * easing::smoothstep(progress(t, 0.0f, end_in + 1.0f)) * breath));

        float logo = progress(t, logo_at, logo_in);
        logo_box->SetProperty("opacity", std::to_string(easing::smoothstep(logo)));
        logo_box->SetProperty("transform", "translateY(" + dp((1.0f - easing::cubic_out(logo)) * logo_rise) + ")");
    }

    void hide_title() {
        for (Rml::Element* e : { the_end, halo, logo_box, farewell_glow_element }) {
            e->SetProperty("opacity", "0");
        }
    }
} // namespace

void recompui::init_ending() {
    layer = load_layer(tml::get_asset_path("ending.rml"), false, false);
    if (layer == nullptr) {
        return;
    }
    Rml::ElementDocument* doc = layer->document;

    veil = doc->GetElementById("veil");
    halo = doc->GetElementById("halo");
    the_end = doc->GetElementById("the-end");
    end_letters.clear();
    for (int i = 0; i < the_end->GetNumChildren(); i++) {
        end_letters.push_back(the_end->GetChild(i));
    }
    logo_box = doc->GetElementById("logo-box");
    logo_shadow = doc->GetElementById("logo-shadow");
    veil->SetAttribute("src", image_src("ending/veil.png"));
    halo->SetAttribute("src", image_src("ending/halo.png"));
    farewell_glow_element = doc->GetElementById("farewell");
    farewell_glow_element->SetAttribute("src", image_src("ending/farewell.png"));
    logo = doc->GetElementById("logo");
    logo->SetAttribute("src", image_src("tml_logo.png"));
    logo_shadow->SetAttribute("src", image_src("frontend/logo_shadow.png"));
    std::vector<char> bytes = read_asset("tml_logo.png");
    int w = 0, h = 0, channels = 0;
    if (stbi_info_from_memory(reinterpret_cast<const stbi_uc*>(bytes.data()), static_cast<int>(bytes.size()), &w, &h,
                              &channels)) {
        float k = logo_box_width / w;
        float pad = logo_shadow_pad * k;
        logo_shadow->SetProperty("left", dp(-pad));
        logo_shadow->SetProperty("top", dp(-pad + 6.0f));
        logo_shadow->SetProperty("width", dp(w * k + pad * 2.0f));
        logo_shadow->SetProperty("height", dp(h * k + pad * 2.0f));
    }
    build_sprites(doc);
}

void recompui::note_ending_frame(int scene, uint32_t) {
    if (scene != finale_scene) {
        return;
    }
    std::lock_guard lock{ signal_mutex };
    signals.finale = Clock::now();
}

void recompui::set_end_title(int alpha) {
    std::lock_guard lock{ signal_mutex };
    signals.title = Clock::now();
    signals.title_alpha = alpha;
}

void recompui::set_saria_farewell(const SariaFarewell& state) {
    std::lock_guard lock{ signal_mutex };
    signals.saria = state;
    signals.saria_stamp = Clock::now();
}

namespace {
    // follows Saria between game frames
    void update_farewell(const Signals& sample, Clock::time_point now, float dt) {
        Rml::Vector2i dims = layer->document->GetContext()->GetDimensions();
        const recompui::SariaFarewell& s = sample.saria;
        auto elapsed = now - sample.saria_stamp;
        bool live = s.shown && elapsed < 300ms;
        if (!live) {
            farewell.presence = std::max(0.0f, farewell.presence - farewell_drop_rate * dt);
            if (farewell.presence <= 0.0f) {
                farewell = Farewell{};
            }
            return;
        }
        // 4:3 picture in the middle, widescreen shows more on the sides
        float half_width = dims.y * (4.0f / 3.0f) * 0.5f;
        float x = dims.x * 0.5f + s.x * half_width;
        float feet = dims.y * 0.5f - s.feet_y * dims.y * 0.5f;
        float head = dims.y * 0.5f - s.head_y * dims.y * 0.5f;
        float frames = s.fade + std::clamp(std::chrono::duration<float>(elapsed) / 50ms, 0.0f, 1.0f);
        farewell.t = std::max(farewell.t, frames / std::max(s.length, 1.0f));
        float follow = farewell.placed ? 1.0f - std::exp(-dt * 25.0f) : 1.0f;
        farewell.x += (x - farewell.x) * follow;
        farewell.feet += (feet - farewell.feet) * follow;
        farewell.head += (head - farewell.head) * follow;
        farewell.placed = true;
        farewell.presence = 1.0f;
    }
} // namespace

void recompui::update_ending() {
    if (layer == nullptr) {
        return;
    }

    Signals sample;
    {
        std::lock_guard lock{ signal_mutex };
        sample = signals;
    }
    Clock::time_point now = Clock::now();
    float dt = std::clamp(std::chrono::duration<float>(now - last_frame).count(), 0.0f, 0.1f);
    last_frame = now;
    // the finale cutscene ends long before the game stops on "The End", which keeps drawing
    bool title = sample.title_alpha > 0 && now - sample.title < 1s;
    bool finale = now - sample.finale < 2s;
    bool show = (title || finale) && ultramodern::is_game_started() && !is_game_covered();

    if (show && !showing) {
        ambient_start = now;
        title_started = false;
        hide_title();
    }
    showing = show;
    set_layer_shown(layer, show);
    if (!show) {
        return;
    }

    float a = std::chrono::duration<float>(now - ambient_start).count();
    update_farewell(sample, now, dt);
    animate_ambient(a);
    if (title && !title_started) {
        title_started = true;
        title_start = now + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<float>(title_delay));
    }
    if (title_started) {
        animate_title(std::chrono::duration<float>(now - title_start).count(), a);
    }
}
