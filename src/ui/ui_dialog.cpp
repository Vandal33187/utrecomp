#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <atomic>
#include <mutex>
#include <optional>

#include "game_info.h"
#include "recomp_ui.h"
#include "recomp_settings.h"
#include "tml_support.h"
#include "ui_assets.h"
#include "ui_easing.h"
#include "ui_menu_input.h"

// Two-choice question on the pause menu stone. Used for quitting, the game freezes while it's open and the dialog
// gets keyboard and controller input.

namespace {
    using clock = std::chrono::steady_clock;

    struct {
        recompui::Layer* layer = nullptr;
        Rml::Element* dim = nullptr;
        Rml::Element* box = nullptr;
        Rml::Element* title = nullptr;
        Rml::Element* text = nullptr;
        Rml::Element* choices[2] = {};

        // requested from any thread, taken by the UI update
        std::mutex mutex;
        bool want_open = false;
        std::string title_text;
        std::string body_text;
        std::string labels[2];
        std::function<void()> on_confirm;

        // UI only
        bool open = false;
        int choice = 0;
        float fade = 0.0f;
        uint32_t opened_ticks = 0;
        clock::time_point last{};
        std::function<void()> confirm;
    } dialog;

    std::atomic<bool> is_open{ false };

    void close() {
        dialog.open = false;
        is_open = false;
    }

    void accept(int choice) {
        std::function<void()> confirm = choice == 0 ? dialog.confirm : nullptr;
        close();
        if (confirm) {
            confirm();
        }
    }

    class DialogListener : public Rml::EventListener {
    public:
        void ProcessEvent(Rml::Event& event) override {
            if (!dialog.open || dialog.fade < 0.5f) {
                return;
            }
            int index = event.GetCurrentElement()->GetAttribute<int>("parg", 0);
            if (event.GetType() == "click") {
                recompui::play_ui_sound(index == 0 ? recompui::UiSound::Accept : recompui::UiSound::Back);
                accept(index);
            } else if (dialog.choice != index) {
                dialog.choice = index;
                recompui::play_ui_sound(recompui::UiSound::Move);
            }
        }
    };

    DialogListener listener;
} // namespace

bool recompui::dialog_open() {
    return is_open.load();
}

void recompui::open_dialog(const std::string& title, const std::string& text, const std::string& confirm_label,
                           const std::string& cancel_label, std::function<void()> on_confirm) {
    std::lock_guard lock{ dialog.mutex };
    dialog.want_open = true;
    dialog.title_text = title;
    dialog.body_text = text;
    dialog.labels[0] = confirm_label;
    dialog.labels[1] = cancel_label;
    dialog.on_confirm = std::move(on_confirm);
    // the game stops now, the dialog shows next frame
    is_open = true;
}

void recompui::init_dialog() {
    dialog.layer = load_layer(tml::get_asset_path("dialog.rml"), true, true);
    Rml::ElementDocument* doc = dialog.layer->document;
    dialog.dim = doc->GetElementById("dim");
    dialog.box = doc->GetElementById("box");
    dialog.title = doc->GetElementById("title");
    dialog.text = doc->GetElementById("text");
    doc->GetElementById("bg")->SetAttribute("src", image_src(game::prompt_art));
    for (int i = 0; i < 2; i++) {
        dialog.choices[i] = doc->GetElementById("choice-" + std::to_string(i));
        dialog.choices[i]->SetAttribute("parg", i);
        dialog.choices[i]->AddEventListener("click", &listener);
        dialog.choices[i]->AddEventListener("mousemove", &listener);
    }
}

bool recompui::dialog_event(const SDL_Event& event) {
    if (!dialog.open || event.common.timestamp <= dialog.opened_ticks) {
        return false;
    }
    std::optional<MenuPress> press = menu_press(event, MenuStyle::Plain);
    if (!press) {
        return false;
    }
    using K = MenuKey;
    if (press->key == K::Left || press->key == K::Right || press->key == K::Up || press->key == K::Down) {
        int next = press->key == K::Left || press->key == K::Up ? 0 : 1;
        if (next != dialog.choice) {
            dialog.choice = next;
            play_ui_sound(UiSound::Move);
        }
    } else if (press->key == K::Accept) {
        play_ui_sound(dialog.choice == 0 ? UiSound::Accept : UiSound::Back);
        accept(dialog.choice);
    } else if (press->key == K::Back || press->key == K::Start) {
        play_ui_sound(UiSound::Back);
        accept(1);
    }
    return true;
}

void recompui::update_dialog() {
    if (dialog.layer == nullptr) {
        return;
    }

    {
        std::lock_guard lock{ dialog.mutex };
        if (dialog.want_open) {
            dialog.want_open = false;
            dialog.confirm = std::move(dialog.on_confirm);
            dialog.open = true;
            dialog.choice = 0;
            dialog.opened_ticks = SDL_GetTicks();
            dialog.title->SetInnerRML(dialog.title_text);
            dialog.text->SetInnerRML(dialog.body_text);
            for (int i = 0; i < 2; i++) {
                dialog.choices[i]->SetInnerRML(dialog.labels[i]);
            }
            dialog.last = {};
        }
    }

    auto now = clock::now();
    float dt = dialog.last == clock::time_point{}
                   ? 0.0f
                   : std::min(std::chrono::duration<float>(now - dialog.last).count(), 0.1f);
    dialog.last = now;
    dialog.fade = std::clamp(dialog.fade + (dialog.open ? dt / menu_motion::open_time : -dt / menu_motion::close_time),
                             0.0f, 1.0f);

    bool shown = is_layer_shown(dialog.layer);
    if (dialog.fade <= 0.0f && !dialog.open) {
        if (shown) {
            hide_layer(dialog.layer);
        }
        return;
    }

    {
        float eased = easing::cubic_out(dialog.fade);
        dialog.dim->SetProperty("opacity", std::to_string(eased));
        dialog.box->SetProperty("opacity", std::to_string(eased));
        for (int i = 0; i < 2; i++) {
            dialog.choices[i]->SetClass("selected", dialog.choice == i);
        }
    }
    if (!shown) {
        show_layer(dialog.layer);
    }
}
