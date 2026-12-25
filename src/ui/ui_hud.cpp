#include <fstream>
#include <mutex>

#include "game_info.h"
#include "tml_config.h"
#include "ui_assets.h"
#include "tml_support.h"

#include "ui_hud_view.h"
#include "ui_menu_input.h"

// HUD. The game sends what it would have drawn each frame (patches/hud.c) and it's drawn here instead, smaller and
// closer to the corners than the original.

using namespace hud_view;

namespace hud_view {
    bool hud_ready = false;
}

namespace {
    struct {
        std::mutex mutex;
        Sample prev;
        Sample next;
        clock::duration frame_time = std::chrono::milliseconds(50);
    } incoming;

    recompui::Layer* layer = nullptr;
} // namespace

// control bound to an N64 button on the last used device, as a promptfont glyph
std::string recompui::bound_glyph(recomp::GameInput input, const char* fallback) {
    recomp::InputDevice device = recomp::get_last_input_device();
    for (recomp::InputDevice d : { device, recomp::InputDevice::Keyboard }) {
        for (size_t i = 0; i < 2; i++) {
            std::string glyph = recomp::get_input_binding(input, i, d).to_string();
            if (!glyph.empty()) {
                return glyph;
            }
        }
    }
    return fallback;
}

std::string recompui::hud_heart(int quarters, float dp, float scale) {
    return "?/hud/heart_" + std::to_string(std::clamp(quarters, 0, 4)) + "_" + std::to_string(heart_size(dp * scale));
}

std::string recompui::hud_rupee(float dp, float scale) {
    return "?/hud/rupee_icon_" + std::to_string(heart_size(dp * scale));
}

void recompui::init_hud() {
    auto load_icon = [](const std::string& prefix, const std::string& file_prefix) {
        for (int size : heart_sizes) {
            std::string size_name = std::to_string(size);
            queue_asset_image("?/hud/" + prefix + size_name, "ui_textures/" + file_prefix + size_name + ".png");
        }
    };
    for (int fill = 0; fill <= 4; fill++) {
        std::string quarters = "heart_" + std::to_string(fill) + "_";
        load_icon(quarters, quarters);
    }
    load_icon("rupee_icon_", "rupee_icon_");
    load_icon("key_icon_", "key_icon_");

    for (int digit = 0; digit <= 9; digit++) {
        for (int size : heart_sizes) {
            std::string name = "digit_" + std::to_string(digit) + "_" + std::to_string(size);
            std::vector<char> png = read_asset("ui_textures/" + name + ".png");
            // read the aspect ratio from the PNG header, RmlUi needs an explicit width for each digit
            if (size == heart_sizes[std::size(heart_sizes) - 1] && png.size() >= 24) {
                auto be32 = [&](size_t at) {
                    return (uint32_t(uint8_t(png[at])) << 24) | (uint32_t(uint8_t(png[at + 1])) << 16) |
                           (uint32_t(uint8_t(png[at + 2])) << 8) | uint32_t(uint8_t(png[at + 3]));
                };
                digit_aspect[digit] = static_cast<float>(be32(16)) / static_cast<float>(be32(20));
            }
            queue_image_from_bytes_file("?/hud/" + name, std::move(png));
        }
    }

    layer = load_layer(tml::get_asset_path("hud.rml"), false, false);

    Rml::ElementDocument* doc = layer->document;
    Rml::Element* row = doc->GetElementById("hearts");
    for (int i = 0; i < max_hearts; i++) {
        Rml::ElementPtr el = doc->CreateElement("img");
        el->SetClass("heart", true);
        el->SetProperty("left", std::to_string((i % hearts_per_row) * heart_step_dp) + "dp");
        el->SetProperty("top", std::to_string((i / hearts_per_row) * heart_step_dp) + "dp");
        el->SetProperty("display", "none");
        hearts[i] = row->AppendChild(std::move(el));
    }
    rupees = doc->GetElementById("rupees");
    rupee_icon = doc->GetElementById("rupee-icon");
    rupee_icon->SetProperty("width", std::to_string(rupee_dp) + "dp");
    rupee_icon->SetProperty("height", std::to_string(rupee_dp) + "dp");
    rupee_count = doc->GetElementById("rupee-count");
    keys = doc->GetElementById("keys");
    const char* slot_ids[] = { "c-left", "c-down", "c-right" };
    for (int i = 0; i < 3; i++) {
        Rml::Element* el = doc->GetElementById(slot_ids[i]);
        c_slot_elements[i] = el;
        c_slots[i].disc = el->QuerySelector(".disc");
        c_slots[i].item = el->QuerySelector(".item");
        // an img with nothing loaded draws as a white box, so these show once they have a src
        c_slots[i].disc->SetProperty("visibility", "hidden");
        c_slots[i].item->SetProperty("visibility", "hidden");
        c_slots[i].bind = el->QuerySelector(".bind");
        c_slots[i].ammo = el->QuerySelector(".ammo");
    }
    for (int size : heart_sizes) {
        std::string file = std::to_string(size);
        queue_asset_image("?/hud/slot_" + file, game::slot_art + file + ".png");
    }
    for (int size : target_sizes) {
        for (const char* name : { "arrow_", "arrow_glow_", "marker_", "marker_glow_" }) {
            std::string file = name + std::to_string(size);
            queue_asset_image("?/hud/" + file, "hud/" + file + ".png");
        }
    }
    action = doc->GetElementById("action");
    action_button = doc->GetElementById("action-button");
    action_label = doc->GetElementById("action-label");
    reticle = doc->GetElementById("reticle");
    Rml::ElementList arrows;
    reticle->GetElementsByClassName(arrows, "arrow");
    for (int i = 0; i < 4; i++) {
        reticle_arrows[i] = arrows[i];
        reticle_art[i] = { arrows[i]->QuerySelector(".glow"), arrows[i]->QuerySelector(".core") };
    }
    attention = doc->GetElementById("attention");
    attention_art = { attention->QuerySelector(".glow"), attention->QuerySelector(".core") };
    target = doc->GetElementById("target");
    target_button = doc->GetElementById("target-button");
    target_label = doc->GetElementById("target-label");
    key_icon = doc->GetElementById("key-icon");
    key_count = doc->GetElementById("key-count");
    boss_key_icon = doc->GetElementById("boss-key-icon");
    init_minimap(doc);
    init_shop(doc);
}

bool recompui::hud_c_item_rect(int button, float& x, float& y, float& size) {
    if (button < 0 || button > 2 || c_slots[button].item == nullptr) {
        return false;
    }
    Rml::Element* item = c_slots[button].item;
    Rml::Vector2f offset = item->GetAbsoluteOffset(Rml::BoxArea::Border);
    Rml::Vector2f box = item->GetBox().GetSize(Rml::BoxArea::Border);
    x = offset.x + box.x * 0.5f;
    y = offset.y + box.y * 0.5f;
    size = box.x;
    return box.x > 0.0f;
}

void recompui::set_hud_state(const HudState& state) {
    std::lock_guard lock{ incoming.mutex };
    auto now = clock::now();
    if (incoming.next.time != clock::time_point{}) {
        incoming.frame_time = std::clamp<clock::duration>(now - incoming.next.time, std::chrono::milliseconds(8),
                                                          std::chrono::milliseconds(100));
    }
    // the first sample after the game was away has nothing to blend from
    bool resumed =
        incoming.next.time == clock::time_point{} || now - incoming.next.time > std::chrono::milliseconds(250);
    incoming.prev = resumed ? Sample{ state, now } : incoming.next;
    incoming.next = { state, now };
}

bool recompui::hud_active() {
    std::lock_guard lock{ incoming.mutex };
    return incoming.next.time != clock::time_point{} &&
           clock::now() - incoming.next.time < std::chrono::milliseconds(500);
}

void recompui::update_hud() {
    if (layer == nullptr) {
        return;
    }

    Sample prev, next;
    clock::duration frame_time;
    {
        std::lock_guard lock{ incoming.mutex };
        prev = incoming.prev;
        next = incoming.next;
        frame_time = incoming.frame_time;
    }

    auto now = clock::now();
    static clock::time_point last_update = now;
    float delta_seconds = std::min(std::chrono::duration<float>(now - last_update).count(), delta_max);
    last_update = now;
    // the game stops sending while it isn't drawing the HUD, like on the title screen
    bool stale = next.time == clock::time_point{} || now - next.time > std::chrono::milliseconds(250);
    bool want_shown = !stale && !is_game_covered();

    if (want_shown) {
        Rml::Context* rml = layer->document->GetContext();
        float dp = rml->GetDensityIndependentPixelRatio();
        // a frame behind, easing from the previous frame to the latest
        float t = std::clamp(std::chrono::duration<float>(now - next.time) / std::chrono::duration<float>(frame_time),
                             0.0f, 1.0f);
        Frame frame{
            prev,
            next,
            now,
            t,
            delta_seconds,
            dp,
            heart_dp * dp,
            rml->GetDimensions(),
            easing::follow(1.0f / 10.0f, delta_seconds),
            easing::follow(action_follow_time, delta_seconds),
            0.0f,
            0.0f,
        };
        frame.alpha = frame.lerp(prev.state.health_alpha, next.state.health_alpha) / 255.0f;
        // the heart's own clock so it keeps beating through loads and the pause menu
        double seconds = std::chrono::duration<double>(now.time_since_epoch()).count();
        frame.beat =
            0.5f - 0.5f * std::cos(static_cast<float>(2.0 * pi * std::fmod(seconds, beat_period) / beat_period));

        update_hearts(frame);
        update_counters(frame);
        update_targeting(frame);
        update_c_buttons(frame);
        update_minimap(frame);
        update_shop(frame);

        hud_ready = true;
    } else {
        // coming back shows the current state
        hud_ready = false;
        reset_hearts();
        reset_counters();
        reset_minimap();
    }

    set_layer_shown(layer, want_shown);
}
