#include <chrono>

#include "recomp_ui.h"
#include "recomp_input.h"

#include "ui_config.h"
#include "recomp_settings.h"
#include "ui_overlay.h"
#include "../ut/settings.h"

static int scanned_binding_index = -1;
static int scanned_input_index = -1;
static bool may_share = false;

static recomp::InputDevice cur_device = recomp::InputDevice::Controller;

static std::optional<recompui::config::BindingRefusal> refusal;
static std::chrono::steady_clock::time_point refusal_time;

// Accept and Apply only matter in menus, where the game's buttons do nothing, so those two can share controls with
// the game's buttons. Everything else gets its own controls, Toggle Menu always does.
static bool can_share(recomp::GameInput a, recomp::GameInput b) {
    auto menu_only = [](recomp::GameInput input) {
        return input == recomp::GameInput::ACCEPT_MENU || input == recomp::GameInput::APPLY_MENU;
    };
    return a != recomp::GameInput::TOGGLE_MENU && b != recomp::GameInput::TOGGLE_MENU && menu_only(a) != menu_only(b);
}

static std::optional<recomp::GameInput> taken_by(recomp::GameInput input, size_t slot, recomp::InputField field) {
    for (size_t i = 0; i < recomp::get_num_inputs(); i++) {
        recomp::GameInput other = static_cast<recomp::GameInput>(i);
        for (size_t s = 0; s < recomp::bindings_per_input; s++) {
            if ((other == input && s == slot) || can_share(input, other)) {
                continue;
            }
            if (recomp::get_input_binding(other, s, cur_device) == field) {
                return other;
            }
        }
    }
    return std::nullopt;
}

recomp::InputDevice& recompui::config::binding_device() {
    return cur_device;
}

void recompui::config::begin_binding(recomp::GameInput input, int slot, bool shared) {
    may_share = shared;
    refusal.reset();
    scanned_input_index = static_cast<int>(input);
    scanned_binding_index = slot;
    recomp::start_scanning_input(cur_device);
}

bool recompui::config::binding_active() {
    return scanned_input_index != -1;
}

int recompui::config::binding_slot() {
    return scanned_binding_index;
}

std::optional<recompui::config::BindingRefusal> recompui::config::binding_refusal() {
    if (refusal && std::chrono::steady_clock::now() - refusal_time > std::chrono::seconds(4)) {
        refusal.reset();
    }
    return refusal;
}

int recomp::get_scanned_input_index() {
    return scanned_input_index;
}

void recomp::finish_scanning_input(recomp::InputField scanned_field) {
    // cancelled after the press was taken
    if (scanned_input_index < 0 || scanned_binding_index < 0) {
        return;
    }
    recomp::GameInput input = static_cast<recomp::GameInput>(scanned_input_index);
    std::optional<recomp::GameInput> owner;
    if (!may_share) {
        owner = taken_by(input, scanned_binding_index, scanned_field);
    }
    if (owner) {
        refusal = recompui::config::BindingRefusal{ scanned_field, *owner };
        refusal_time = std::chrono::steady_clock::now();
        recompui::play_ui_sound(recompui::UiSound::Error);
    } else {
        recomp::set_input_binding(input, scanned_binding_index, cur_device, scanned_field);
    }
    scanned_input_index = -1;
    scanned_binding_index = -1;
}

void recomp::cancel_scanning_input() {
    recomp::stop_scanning_input();
    scanned_input_index = -1;
    scanned_binding_index = -1;
}

void recompui::ask_to_quit() {
    bool running = ut::game_running();
    open_dialog("Quit the game?", running ? "Any progress since your last save will be lost." : "The game hasn't started yet.",
                "Quit", "Cancel", []() { ut::post(ut::quit); });
}
