#include <atomic>
#include <chrono>

#include "recomp_ui.h"
#include "recomp_input.h"
#include "tml_sound.h"
#include "tml_config.h"
#include "tml_support.h"
#include "ultramodern/config.hpp"
#include "ultramodern/ultramodern.hpp"

#include "ui_config.h"
#include "recomp_settings.h"

ultramodern::renderer::GraphicsConfig new_options;

static int scanned_binding_index = -1;
static int scanned_input_index = -1;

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

ultramodern::renderer::GraphicsConfig& recompui::config::staged_graphics() {
    return new_options;
}

bool recompui::config::graphics_changed() {
    return ultramodern::renderer::get_graphics_config() != new_options;
}

// TODO: Remove once RT64 gets native fullscreen support on Linux
#if defined(__linux__)
extern SDL_Window* window;
#endif

void recompui::config::apply_graphics() {
    ultramodern::renderer::set_graphics_config(new_options);
#if defined(__linux__) // TODO: Remove once RT64 gets native fullscreen support on Linux
    if (new_options.wm_option == ultramodern::renderer::WindowMode::Fullscreen) {
        SDL_SetWindowFullscreen(window, SDL_WINDOW_FULLSCREEN_DESKTOP);
    } else {
        SDL_SetWindowFullscreen(window, 0);
    }
#endif
}

void recompui::config::discard_graphics() {
    new_options = ultramodern::renderer::get_graphics_config();
}

recomp::InputDevice& recompui::config::binding_device() {
    return cur_device;
}

void recompui::config::begin_binding(recomp::GameInput input, int slot) {
    refusal.reset();
    scanned_input_index = static_cast<int>(input);
    scanned_binding_index = slot;
    recomp::start_scanning_input(cur_device);
}

bool recompui::config::binding_active() {
    return scanned_input_index != -1;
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
    std::optional<recomp::GameInput> owner = taken_by(input, scanned_binding_index, scanned_field);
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

void recompui::toggle_fullscreen() {
    new_options.wm_option = (new_options.wm_option == ultramodern::renderer::WindowMode::Windowed)
                                ? ultramodern::renderer::WindowMode::Fullscreen
                                : ultramodern::renderer::WindowMode::Windowed;
    recompui::config::apply_graphics();
}

void recompui::escape_pressed() {
    if (ultramodern::renderer::get_graphics_config().wm_option == ultramodern::renderer::WindowMode::Fullscreen) {
        toggle_fullscreen();
    } else {
        tml::open_quit_game_prompt();
    }
}

void tml::open_quit_game_prompt() {
    recompui::open_dialog("Quit the game?", "Any progress since your last save will be lost.", "Quit", "Cancel",
                          []() { ultramodern::quit(); });
}

// These defaults values don't matter, as the config file handling overrides them.
struct ControlOptionsContext {
    int joystick_deadzone; // 0 to 100
    tml::TargetingMode targeting_mode;
    recomp::BackgroundInputMode background_input_mode;
    tml::AutosaveMode autosave_mode;
    tml::CameraInvertMode analog_camera_invert_mode;
};

ControlOptionsContext control_options_context;

int recomp::get_joystick_deadzone() {
    return control_options_context.joystick_deadzone;
}

void recomp::set_joystick_deadzone(int deadzone) {
    control_options_context.joystick_deadzone = deadzone;
}

tml::TargetingMode tml::get_targeting_mode() {
    return control_options_context.targeting_mode;
}

void tml::set_targeting_mode(tml::TargetingMode mode) {
    control_options_context.targeting_mode = mode;
}

recomp::BackgroundInputMode recomp::get_background_input_mode() {
    return control_options_context.background_input_mode;
}

void recomp::set_background_input_mode(recomp::BackgroundInputMode mode) {
    control_options_context.background_input_mode = mode;
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, mode == recomp::BackgroundInputMode::On ? "1" : "0");
}

tml::AutosaveMode tml::get_autosave_mode() {
    return control_options_context.autosave_mode;
}

void tml::set_autosave_mode(tml::AutosaveMode mode) {
    control_options_context.autosave_mode = mode;
}

tml::CameraInvertMode tml::get_analog_camera_invert_mode() {
    return control_options_context.analog_camera_invert_mode;
}

void tml::set_analog_camera_invert_mode(tml::CameraInvertMode mode) {
    control_options_context.analog_camera_invert_mode = mode;
}

struct SoundOptionsContext {
    std::atomic<int> main_volume; // Option to control the volume of all sound
    std::atomic<int> bgm_volume;
    std::atomic<int>
        low_health_beeps_enabled; // RmlUi doesn't seem to like "true"/"false" strings for setting variants so an int is used here instead.
    void reset() {
        bgm_volume = 100;
        main_volume = 100;
        low_health_beeps_enabled = (int)true;
    }
    SoundOptionsContext() { reset(); }
};

SoundOptionsContext sound_options_context;

void tml::reset_sound_settings() {
    sound_options_context.reset();
}

void tml::set_main_volume(int volume) {
    sound_options_context.main_volume.store(volume);
}

int tml::get_main_volume() {
    return sound_options_context.main_volume.load();
}

void tml::set_bgm_volume(int volume) {
    sound_options_context.bgm_volume.store(volume);
}

int tml::get_bgm_volume() {
    return sound_options_context.bgm_volume.load();
}

void tml::set_low_health_beeps_enabled(bool enabled) {
    sound_options_context.low_health_beeps_enabled.store((int)enabled);
}

bool tml::get_low_health_beeps_enabled() {
    return (bool)sound_options_context.low_health_beeps_enabled.load();
}

void recompui::update_supported_options() {
    new_options = ultramodern::renderer::get_graphics_config();
}
