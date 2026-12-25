#include <algorithm>
#include <chrono>
#include <mutex>

#include "recomp_ui.h"
#include "ultramodern/ultramodern.hpp"
#include "tml_support.h"

// Letterbox bars, drawn here instead of by the game so they move at the display framerate. The game sends its
// letterbox size every frame (patches/letterbox.c), which gets smoothed between frames and resized for the screen.

namespace {
    using clock = std::chrono::steady_clock;

    // The game's full letterbox is 32 lines a side, which crops a 4:3 picture to about 1.8:1, already about what a
    // widescreen display shows. Size the bars so a full letterbox crops to that at any aspect ratio (ultrawide gets none),
    // never thicker than the original.
    constexpr float target_aspect = 2.0f;
    constexpr float full_size = 32.0f;
    constexpr float game_lines = 240.0f;

    struct {
        std::mutex mutex;
        float prev = 0.0f;
        float next = 0.0f;
        clock::time_point next_time{};
        clock::duration frame_time = std::chrono::milliseconds(50);
    } incoming;

    recompui::Layer* layer = nullptr;
    Rml::Element* top = nullptr;
    Rml::Element* bottom = nullptr;
    float shown_px = -1.0f;
    float shown_height = -1.0f;
    float bar_px = 0.0f;
} // namespace

void recompui::init_letterbox() {
    layer = load_layer(tml::get_asset_path("letterbox.rml"), false, false);
    top = layer->document->GetElementById("top");
    bottom = layer->document->GetElementById("bottom");
}

float recompui::get_letterbox_height() {
    return bar_px;
}

void recompui::set_letterbox(int size) {
    std::lock_guard lock{ incoming.mutex };
    auto now = clock::now();
    float value = static_cast<float>(std::clamp(size, 0, 120));
    if (incoming.next_time != clock::time_point{}) {
        incoming.frame_time = std::clamp<clock::duration>(now - incoming.next_time, std::chrono::milliseconds(8),
                                                          std::chrono::milliseconds(100));
    }
    incoming.prev = incoming.next;
    incoming.next = value;
    incoming.next_time = now;
}

void recompui::update_letterbox() {
    if (layer == nullptr) {
        return;
    }

    float size;
    {
        std::lock_guard lock{ incoming.mutex };
        // a frame behind, easing from the previous size to the latest over one game frame
        float t = incoming.next_time == clock::time_point{}
                      ? 1.0f
                      : std::chrono::duration<float>(clock::now() - incoming.next_time) /
                            std::chrono::duration<float>(incoming.frame_time);
        t = std::clamp(t, 0.0f, 1.0f);
        size = incoming.prev + (incoming.next - incoming.prev) * t;
    }

    // UI pixels, vh lengths don't update when the window resizes
    Rml::Vector2i dims = top->GetContext()->GetDimensions();
    float aspect = dims.y > 0 ? static_cast<float>(dims.x) / dims.y : 4.0f / 3.0f;
    float full = std::max(0.0f, (game_lines / 2) * (1.0f - aspect / target_aspect));
    float lines = std::min(size, size * full / full_size);
    float px = lines / game_lines * dims.y;

    bool want_shown = px > 0.01f && ultramodern::is_game_started() && !is_game_covered();
    bar_px = want_shown ? px : 0.0f;

    float height = dims.y * 0.5f;
    if (want_shown && (px != shown_px || height != shown_height)) {
        shown_px = px;
        if (height != shown_height) {
            shown_height = height;
            top->SetProperty("height", std::to_string(height) + "px");
            bottom->SetProperty("height", std::to_string(height) + "px");
        }
        top->SetProperty("transform", "translateY(" + std::to_string(px - height) + "px)");
        bottom->SetProperty("transform", "translateY(" + std::to_string(height - px) + "px)");
    }

    set_layer_shown(layer, want_shown);
}
