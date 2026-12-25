#include <algorithm>
#include <chrono>
#include <cstdio>
#include <mutex>

#include "recomp_ui.h"
#include "tml_support.h"
#include "ui_easing.h"

// Small corner message that fades in and out on its own, like "Saved" after an autosave. It takes no input, so the
// game keeps playing underneath.

namespace {
    using clock = std::chrono::steady_clock;

    constexpr float in_time = 0.12f;
    constexpr float hold_time = 1.2f;
    constexpr float out_time = 0.25f;
    // position, see toast.rml, and its gap above the minimap
    constexpr float toast_bottom_dp = 34.0f;
    constexpr float toast_gap_dp = 16.0f;

    // requested from the game thread, shown on the UI thread
    struct {
        std::mutex mutex;
        std::string text;
        bool pending = false;
    } incoming;

    recompui::Layer* layer = nullptr;
    Rml::Element* box = nullptr;
    clock::time_point shown_at;
    float shown_bottom = toast_bottom_dp;
    // visibility when the last message arrived, so a repeat continues from there
    float start_alpha = 0.0f;
    float alpha = 0.0f;

    // the whole document fades, the box sits in its corner
    void set_alpha(float value) {
        layer->document->SetProperty("opacity", std::to_string(value));
        alpha = value;
    }
} // namespace

void recompui::init_toast() {
    layer = load_layer(tml::get_asset_path("toast.rml"), false, false);
    box = layer->document->GetElementById("toast");
}

void recompui::show_toast(const std::string& text) {
    std::lock_guard lock{ incoming.mutex };
    incoming.text = text;
    incoming.pending = true;
}

void recompui::update_toast() {
    {
        std::lock_guard lock{ incoming.mutex };
        if (incoming.pending) {
            incoming.pending = false;
            box->SetInnerRML(incoming.text);
            shown_at = clock::now();
            bool shown = is_layer_shown(layer);
            start_alpha = shown ? alpha : 0.0f;
            if (!shown) {
                set_alpha(0.0f);
                show_layer(layer);
            }
        }
    }

    if (!is_layer_shown(layer)) {
        return;
    }

    // above the minimap when it's shown, they share the corner
    float minimap = recompui::hud_minimap_height_dp();
    float bottom = toast_bottom_dp + (minimap > 0.0f ? minimap + toast_gap_dp : 0.0f);
    if (bottom != shown_bottom) {
        shown_bottom = bottom;
        box->SetProperty("bottom", std::to_string(bottom) + "dp");
    }

    float elapsed = std::chrono::duration<float>(clock::now() - shown_at).count();
    if (elapsed >= in_time + hold_time + out_time) {
        hide_layer(layer);
        return;
    }

    float value = 1.0f;
    if (elapsed < in_time) {
        value = start_alpha + (1.0f - start_alpha) * easing::cubic_out(elapsed / in_time);
    } else if (elapsed >= in_time + hold_time) {
        value = 1.0f - easing::quad_in((elapsed - in_time - hold_time) / out_time);
    }
    if (value != alpha) {
        set_alpha(value);
    }
}
