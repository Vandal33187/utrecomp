#include "ui_launcher_view.h"
#include "../../patches/title_light_data.h"

// Sunlight into the title clearing and fireflies drifting around the stump, drawn by the UI over the scene so they
// run smoothly at the display rate instead of the game's. They're projected into the scene through the game's camera
// (ui_launcher_camera.cpp). The warm pools where the shafts land are in the scene itself (patches/title_light.c).

namespace {
    using launcher_view::TitleView;

    // clip coords of a point
    struct Clip {
        float x = 0.0f;
        float y = 0.0f;
        float w = 0.0f;
    };

    // clip coords are rows 0, 1 and 3 of the transpose
    Clip project(const TitleView& v, float x, float y, float z) {
        const float* m = v.m;
        return { m[0] * x + m[4] * y + m[8] * z + m[12], m[1] * x + m[5] * y + m[9] * z + m[13],
                 m[3] * x + m[7] * y + m[11] * z + m[15] };
    }

    std::vector<Rml::Element*> shafts;
    std::vector<Rml::Element*> fireflies;

    constexpr int firefly_count = 5;
    // each shaft is a bright core in a wider soft spill
    constexpr float core_width = 0.6f;
    constexpr float spill_width = 1.5f;
    constexpr float core_alpha = 1.0f;
    constexpr float spill_alpha = 0.4f;
    constexpr float pi = 3.14159265f;

    float hash01(int n) {
        return noise::hash(n, 7, 0);
    }

    // firefly position: hovering around its own spot low around the stump, drifting slowly
    void firefly_at(int i, float t, float& x, float& y, float& z, float& glow) {
        float angle = hash01(i * 9 + 1) * 2.0f * pi;
        float radius = 140.0f + 280.0f * hash01(i * 9 + 2);
        float p = hash01(i * 9 + 3) * 2.0f * pi;
        x = TITLE_CLEARING_X + radius * std::cos(angle) + 45.0f * std::sin(t * 0.17f + p) +
            25.0f * std::sin(t * 0.31f + p * 2.0f);
        z = TITLE_CLEARING_Z + 120.0f + radius * 0.8f * std::sin(angle) + 45.0f * std::cos(t * 0.13f + p * 1.5f) +
            25.0f * std::sin(t * 0.27f + p * 3.0f);
        y = TITLE_CLEARING_Y + 50.0f + 50.0f * hash01(i * 9 + 5) + 16.0f * std::sin(t * 0.23f + p) +
            6.0f * std::sin(t * 0.5f + p * 2.0f);
        float pulse = std::max(0.0f, std::sin(t * (0.5f + 0.4f * hash01(i * 9 + 4)) + p));
        glow = 0.15f + 0.85f * pulse * pulse;
    }

    void hide(Rml::Element* e) {
        e->SetProperty("opacity", "0");
    }
} // namespace

namespace launcher_view {
    void build_light() {
        Rml::Element* light = fe.doc->GetElementById("light");
        for (int i = 0; i < TITLE_SHAFT_COUNT * 2; i++) {
            shafts.push_back(add_image(light, recompui::image_src("frontend/shaft.png"), "shaft"));
        }
        for (int i = 0; i < firefly_count * 2; i++) {
            fireflies.push_back(add_image(light, recompui::image_src("frontend/firefly.png")));
        }
    }

    void animate_light(float t, float fade) {
        TitleView view;
        if (!title_view(view)) {
            for (Rml::Element* e : shafts) {
                hide(e);
            }
            for (Rml::Element* e : fireflies) {
                hide(e);
            }
            return;
        }
        float width = static_cast<float>(fe.doc->GetClientWidth());
        float height = static_cast<float>(fe.doc->GetClientHeight());
        // the game's 4:3 picture sits in the middle of the window, the rest is the picture widened
        auto screen = [&](const Clip& c, float& sx, float& sy) {
            sx = width * 0.5f + c.x / c.w * height * (4.0f / 3.0f) * 0.5f;
            sy = height * 0.5f - c.y / c.w * height * 0.5f;
        };
        // camera right vector in world space, from the row that gives screen x
        float right[3] = { view.m[0], view.m[4], view.m[8] };
        float right_len = std::sqrt(right[0] * right[0] + right[1] * right[1] + right[2] * right[2]);
        if (right_len <= 0.0f) {
            return;
        }
        for (float& r : right) {
            r /= right_len;
        }
        // pixels per world unit across, at a point
        auto pixels_per_unit = [&](float x, float y, float z) {
            Clip a = project(view, x, y, z);
            Clip b = project(view, x + right[0], y + right[1], z + right[2]);
            float ax, ay, bx, by;
            screen(a, ax, ay);
            screen(b, bx, by);
            return std::hypot(bx - ax, by - ay);
        };

        for (int i = 0; i < TITLE_SHAFT_COUNT; i++) {
            const TitleShaft& s = kTitleShafts[i];
            float foot[3] = { s.groundX, TITLE_CLEARING_Y + TITLE_SHAFT_FOOT, s.groundZ };
            float top[3] = { foot[0] + kTitleSunDir[0] * TITLE_SHAFT_LENGTH,
                             foot[1] + kTitleSunDir[1] * TITLE_SHAFT_LENGTH,
                             foot[2] + kTitleSunDir[2] * TITLE_SHAFT_LENGTH };
            Clip cf = project(view, foot[0], foot[1], foot[2]);
            Clip ct = project(view, top[0], top[1], top[2]);
            if (cf.w < 1.0f || ct.w < 1.0f) {
                hide(shafts[i * 2]);
                hide(shafts[i * 2 + 1]);
                continue;
            }
            float fx, fy, tx, ty;
            screen(cf, fx, fy);
            screen(ct, tx, ty);
            float length = std::hypot(tx - fx, ty - fy);
            float angle = std::atan2(tx - fx, fy - ty) * (180.0f / pi);
            float across = s.width * pixels_per_unit(foot[0], foot[1], foot[2]);
            // each brightens and dims on its own, like leaves moving overhead
            float breath = 0.8f + 0.12f * std::sin(t * 0.37f + s.phase) + 0.08f * std::sin(t * 0.91f + s.phase * 2.3f);
            for (int layer = 0; layer < 2; layer++) {
                Rml::Element* e = shafts[i * 2 + layer];
                float w = across * (layer == 0 ? core_width : spill_width);
                float a = fade * s.strength * breath * (layer == 0 ? core_alpha : spill_alpha);
                e->SetProperty("left", std::to_string(fx - w * 0.5f) + "px");
                e->SetProperty("top", std::to_string(fy - length) + "px");
                e->SetProperty("width", std::to_string(w) + "px");
                e->SetProperty("height", std::to_string(length) + "px");
                e->SetProperty("transform", "rotate(" + std::to_string(angle) + "deg)");
                e->SetProperty("opacity", std::to_string(std::clamp(a, 0.0f, 1.0f)));
            }
        }

        for (int i = 0; i < firefly_count; i++) {
            float x, y, z, glow;
            firefly_at(i, t, x, y, z, glow);
            Clip c = project(view, x, y, z);
            if (c.w < 1.0f) {
                hide(fireflies[i * 2]);
                hide(fireflies[i * 2 + 1]);
                continue;
            }
            float sx, sy;
            screen(c, sx, sy);
            float unit = pixels_per_unit(x, y, z);
            // small hot core in a wide halo
            const float sizes[2] = { 14.0f, 60.0f };
            const float alphas[2] = { 1.0f, 0.35f };
            for (int layer = 0; layer < 2; layer++) {
                Rml::Element* e = fireflies[i * 2 + layer];
                float size = sizes[layer] * unit;
                e->SetProperty("left", std::to_string(sx - size * 0.5f) + "px");
                e->SetProperty("top", std::to_string(sy - size * 0.5f) + "px");
                e->SetProperty("width", std::to_string(size) + "px");
                e->SetProperty("height", std::to_string(size) + "px");
                e->SetProperty("opacity", std::to_string(std::clamp(fade * glow * alphas[layer], 0.0f, 1.0f)));
            }
        }
    }
} // namespace launcher_view
