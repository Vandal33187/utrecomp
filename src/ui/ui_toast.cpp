#include <algorithm>
#include <chrono>
#include <deque>
#include <mutex>

#include "recomp_ui.h"
#include "tml_support.h"
#include "ui_easing.h"
#include "ui_rml.h"

// Small corner messages that fade in and out on their own, like the items of an Archipelago game. They take no input,
// so the game keeps playing underneath.

namespace {
    using clock = std::chrono::steady_clock;

    constexpr float in_time = 0.12f;
    constexpr float out_time = 0.25f;
    constexpr size_t max_shown = 5;
    // how long one stays, and with many of them waiting
    constexpr float hold_time = 6.0f;
    constexpr float hold_time_busy = 1.0f;
    constexpr size_t busy = 10;

    // requested from any thread, shown on the UI thread
    struct {
        std::mutex mutex;
        std::deque<std::string> texts;
    } incoming;

    struct Toast {
        Rml::Element* line;
        clock::time_point shown_at;
        float alpha = -1.0f;
    };

    recompui::Layer* layer = nullptr;
    Rml::Element* box = nullptr;
    std::deque<Toast> toasts;

    struct {
        std::mutex mutex;
        bool cover = false;
        std::string prompt;
    } skip;
    struct {
        std::mutex mutex;
        std::string text;
        clock::time_point renewed;
    } info;
    Rml::Element* info_box = nullptr;
    std::string shown_info;

    // returns true while there's something to show
    bool update_info(clock::time_point now) {
        std::string text;
        {
            std::lock_guard lock{ info.mutex };
            if (now - info.renewed < std::chrono::milliseconds(500)) text = info.text;
        }
        if (text != shown_info) {
            shown_info = text;
            info_box->SetInnerRML(recompui::rml_escape(text));
        }
        return !text.empty();
    }

    Rml::Element* skip_cover = nullptr;
    Rml::Element* skip_prompt = nullptr;
    std::string shown_prompt;
    float cover_alpha = 0.0f;
    clock::time_point last_update;

    // returns true while there's something to show
    bool update_skip(clock::time_point now) {
        bool cover;
        std::string prompt;
        {
            std::lock_guard lock{ skip.mutex };
            cover = skip.cover;
            prompt = skip.prompt;
        }
        float seconds = std::min(std::chrono::duration<float>(now - last_update).count(), 0.1f);
        last_update = now;
        float alpha = std::clamp(cover_alpha + (cover ? seconds / 0.12f : -seconds / 0.3f), 0.0f, 1.0f);
        if (alpha != cover_alpha) {
            cover_alpha = alpha;
            skip_cover->SetProperty("opacity", std::to_string(alpha));
        }
        if (prompt != shown_prompt) {
            shown_prompt = prompt;
            skip_prompt->SetInnerRML(prompt.empty() ? "" : "<div class=\"toast\">" + recompui::rml_escape(prompt) + "</div>");
        }
        return alpha > 0.0f || !shown_prompt.empty();
    }
} // namespace

void recompui::show_skip(bool cover, const std::string& prompt) {
    std::lock_guard lock{ skip.mutex };
    skip.cover = cover;
    skip.prompt = prompt;
}

void recompui::show_info(const std::string& text) {
    std::lock_guard lock{ info.mutex };
    info.text = text;
    info.renewed = clock::now();
}

void recompui::init_toast() {
    layer = load_layer(tml::get_asset_path("toast.rml"), false, false);
    box = layer->document->GetElementById("toasts");
    info_box = layer->document->GetElementById("info");
    skip_cover = layer->document->GetElementById("skip-cover");
    skip_prompt = layer->document->GetElementById("skip-prompt");
    skip_cover->SetProperty("opacity", "0");
}

void recompui::show_toast(const std::string& text) {
    std::lock_guard lock{ incoming.mutex };
    incoming.texts.push_back(text);
}

void recompui::update_toast() {
    auto now = clock::now();
    size_t waiting;
    {
        std::lock_guard lock{ incoming.mutex };
        while (!incoming.texts.empty() && toasts.size() < max_shown) {
            Rml::ElementPtr line = layer->document->CreateElement("div");
            line->SetClassNames("line");
            line->SetInnerRML("<div class=\"toast\">" + rml_escape(incoming.texts.front()) + "</div>");
            incoming.texts.pop_front();
            toasts.push_back({ box->AppendChild(std::move(line)), now });
        }
        waiting = incoming.texts.size();
    }
    float hold = waiting + toasts.size() > busy ? hold_time_busy : hold_time;
    while (!toasts.empty() &&
           std::chrono::duration<float>(now - toasts.front().shown_at).count() >= in_time + hold + out_time) {
        box->RemoveChild(toasts.front().line);
        toasts.pop_front();
    }
    bool skipping = update_skip(now);
    bool informing = update_info(now);
    set_layer_shown(layer, !toasts.empty() || skipping || informing);

    for (Toast& toast : toasts) {
        float elapsed = std::chrono::duration<float>(now - toast.shown_at).count();
        float alpha = 1.0f;
        if (elapsed < in_time) {
            alpha = easing::cubic_out(elapsed / in_time);
        } else if (elapsed > in_time + hold) {
            alpha = 1.0f - easing::quad_in(std::min((elapsed - in_time - hold) / out_time, 1.0f));
        }
        if (alpha != toast.alpha) {
            toast.alpha = alpha;
            toast.line->SetProperty("opacity", std::to_string(alpha));
        }
    }
}
