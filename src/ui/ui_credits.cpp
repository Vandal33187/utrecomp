#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <vector>

#include "recomp_ui.h"
#include "tml_support.h"
#include "ui_easing.h"
#include "ultramodern/ultramodern.hpp"

namespace {
    using Clock = std::chrono::steady_clock;
    using namespace std::chrono_literals;

    struct Card {
        int scene;
        uint32_t start_frame;
        uint32_t end_frame;
        const char* id;
    };

    // Each card sits inside one camera shot of the credits scripts: up after the shot's fade in and gone before its fade
    // out (frames are cutscene frames, 20 per second). Long shots hold more than one card, the short shot in the middle
    // of Deku Road is left empty.
    constexpr Card cards[] = {
        { 0x49, 36, 142, "direction" }, // second woods shot, faded in by 30, out from 270
        { 0x49, 156, 262, "programming" }, { 0x63, 36, 136, "modeling" }, // Cluck Cluck Ranch, 30 to 250
        { 0x63, 150, 244, "cutscenes" },   { 0x5A, 36, 224, "music" },    // Deku Road, first shot, 30 to 230
        { 0x5D, 36, 144, "writing" },                                     // Deku Grove, 30 to 150
        { 0x52, 36, 244, "playtesting" },                                 // Monktown Valley, first shot, 30 to 250
        { 0x52, 346, 504, "thanks" },                                     // second shot, 340 to 510
        { 0x55, 40, 170, "port" },                                        // Kokiri Forest, one long shot, 30 to 640
        { 0x55, 195, 325, "title-theme" }, { 0x55, 350, 490, "port-testing" },
        { 0x55, 515, 630, "textures" },    { 0x00, 36, 174, "built-with" }, // the Deep Woods grotto, 30 to 180
    };
    constexpr int card_count = sizeof(cards) / sizeof(cards[0]);

    // plain fades, names a moment after the role
    constexpr float role_in = 10.0f;
    constexpr float names_delay = 4.0f;
    constexpr float names_in = 10.0f;
    constexpr float out_frames = 12.0f;

    struct CardView {
        Rml::Element* card = nullptr;
        Rml::Element* role = nullptr;
        Rml::Element* names = nullptr;
    };

    struct CreditsFrame {
        int scene = -1;
        uint32_t frame = 0;
        Clock::time_point stamp{};
    };

    std::atomic_bool playing = false;
    std::mutex frame_mutex;
    CreditsFrame latest_frame;
    recompui::Layer* layer = nullptr;
    CardView views[card_count];
    int current_card = -1;

    float progress(float time, float start, float length) {
        return std::clamp((time - start) / length, 0.0f, 1.0f);
    }

    Rml::Element* first_by_class(Rml::Element* parent, const char* name) {
        Rml::ElementList list;
        parent->GetElementsByClassName(list, name);
        return list.empty() ? nullptr : list.front();
    }

    void animate(const CardView& view, float time, float length) {
        float leave = easing::smoothstep(progress(length - time, 0.0f, out_frames));
        float role = easing::smoothstep(progress(time, 0.0f, role_in));
        float names = easing::smoothstep(progress(time, names_delay, names_in));
        view.role->SetProperty("opacity", std::to_string(role * leave));
        view.names->SetProperty("opacity", std::to_string(names * leave));
    }
} // namespace

void recompui::init_credits() {
    layer = load_layer(tml::get_asset_path("credits.rml"), false, false);
    current_card = -1;
    if (layer == nullptr) {
        return;
    }

    Rml::ElementDocument* doc = layer->document;
    for (int i = 0; i < card_count; i++) {
        CardView& view = views[i];
        view.card = doc->GetElementById(cards[i].id);
        if (view.card == nullptr) {
            continue;
        }
        view.role = first_by_class(view.card, "role");
        view.names = first_by_class(view.card, "names");
        if (view.role == nullptr || view.names == nullptr) {
            view.card = nullptr;
        }
    }
}

void recompui::set_credits_frame(int scene, uint32_t frame) {
    note_ending_frame(scene, frame);
    std::lock_guard lock{ frame_mutex };
    latest_frame = { scene, frame, Clock::now() };
}

void recompui::set_credits_playing(bool now_playing) {
    playing = now_playing;
}

bool recompui::credits_playing() {
    return playing;
}

void recompui::update_credits() {
    if (layer == nullptr) {
        return;
    }

    CreditsFrame sample;
    {
        std::lock_guard lock{ frame_mutex };
        sample = latest_frame;
    }

    const auto elapsed = Clock::now() - sample.stamp;
    int card = -1;
    if (sample.scene >= 0 && elapsed < 500ms && ultramodern::is_game_started() && !is_game_covered()) {
        for (int i = 0; i < card_count; i++) {
            const Card& entry = cards[i];
            if (views[i].card != nullptr && entry.scene == sample.scene && sample.frame >= entry.start_frame &&
                sample.frame < entry.end_frame) {
                card = i;
                break;
            }
        }
    }

    if (card != current_card) {
        if (current_card >= 0) {
            views[current_card].card->SetClass("active", false);
        }
        current_card = card;
        if (card >= 0) {
            views[card].card->SetClass("active", true);
        }
    }

    if (card >= 0) {
        // smooth the fades between the cutscene's 20 Hz frames, up to the next frame
        const float fraction = std::clamp(std::chrono::duration<float>(elapsed) / 50ms, 0.0f, 1.0f);
        const float time = sample.frame + fraction - cards[card].start_frame;
        const float length = static_cast<float>(cards[card].end_frame - cards[card].start_frame);
        animate(views[card], time, length);
    }

    set_layer_shown(layer, card >= 0);
}
