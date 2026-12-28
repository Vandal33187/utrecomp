// The controls as the menus of src/ui see them: the bindings are in ut::settings, this translates them, names them with
// the glyphs of promptfont and takes new ones
#include <atomic>
#include <cstdlib>
#include <string>
#include <unordered_map>

#include <SDL.h>

#include "promptfont.h"
#include "recomp_input.h"
#include "recomp_ui.h"
#include "tml_support.h"

#include "settings.h"

using recomp::GameInput;
using recomp::InputDevice;
using recomp::InputField;
using ut::Binding;
using ut::settings;

namespace {
enum FieldType : uint32_t { field_none, field_key, field_mouse, field_button, field_axis }; // MenuBindingType

struct Input { ut::Action action; std::string id, name; };
#define DEFINE_INPUT(id, action, name) { ut::action, #id, name },
const Input inputs[] = { DEFINE_ALL_INPUTS() };
#undef DEFINE_INPUT

int device_index(InputDevice device) { return device == InputDevice::Controller ? ut::controller : ut::keyboard; }

InputField to_field(const Binding& binding) {
    switch (binding.type) {
        case Binding::Key: return { field_key, binding.id };
        case Binding::Mouse: return { field_mouse, binding.id };
        case Binding::Button: return { field_button, binding.id };
        case Binding::AxisUp: return { field_axis, binding.id + 1 };
        case Binding::AxisDown: return { field_axis, -(binding.id + 1) };
        default: return { field_none, 0 };
    }
}

Binding to_binding(const InputField& field) {
    switch (field.input_type) {
        case field_key: return { Binding::Key, field.input_id };
        case field_mouse: return { Binding::Mouse, field.input_id };
        case field_button: return { Binding::Button, field.input_id };
        case field_axis: return { field.input_id > 0 ? Binding::AxisUp : Binding::AxisDown, std::abs(field.input_id) - 1 };
        default: return {};
    }
}

InputDevice scanning = InputDevice::COUNT;
std::atomic<InputDevice> last_device = InputDevice::Keyboard;

static std::string controller_button_to_string(SDL_GameControllerButton button) {
    switch (button) {
        case SDL_GameControllerButton::SDL_CONTROLLER_BUTTON_A: return PF_GAMEPAD_A;
        case SDL_GameControllerButton::SDL_CONTROLLER_BUTTON_B: return PF_GAMEPAD_B;
        case SDL_GameControllerButton::SDL_CONTROLLER_BUTTON_X: return PF_GAMEPAD_X;
        case SDL_GameControllerButton::SDL_CONTROLLER_BUTTON_Y: return PF_GAMEPAD_Y;
        case SDL_GameControllerButton::SDL_CONTROLLER_BUTTON_BACK: return PF_XBOX_VIEW;
        case SDL_GameControllerButton::SDL_CONTROLLER_BUTTON_GUIDE: return PF_GAMEPAD_HOME;
        case SDL_GameControllerButton::SDL_CONTROLLER_BUTTON_START: return PF_XBOX_MENU;
        case SDL_GameControllerButton::SDL_CONTROLLER_BUTTON_LEFTSTICK: return PF_ANALOG_L_CLICK;
        case SDL_GameControllerButton::SDL_CONTROLLER_BUTTON_RIGHTSTICK: return PF_ANALOG_R_CLICK;
        case SDL_GameControllerButton::SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return PF_XBOX_LEFT_SHOULDER;
        case SDL_GameControllerButton::SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return PF_XBOX_RIGHT_SHOULDER;
        case SDL_GameControllerButton::SDL_CONTROLLER_BUTTON_DPAD_UP: return PF_DPAD_UP;
        case SDL_GameControllerButton::SDL_CONTROLLER_BUTTON_DPAD_DOWN: return PF_DPAD_DOWN;
        case SDL_GameControllerButton::SDL_CONTROLLER_BUTTON_DPAD_LEFT: return PF_DPAD_LEFT;
        case SDL_GameControllerButton::SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return PF_DPAD_RIGHT;
        case SDL_GameControllerButton::SDL_CONTROLLER_BUTTON_TOUCHPAD: return PF_SONY_TOUCHPAD;
        case SDL_GameControllerButton::SDL_CONTROLLER_BUTTON_PADDLE1: return "R4";
        case SDL_GameControllerButton::SDL_CONTROLLER_BUTTON_PADDLE2: return "L4";
        case SDL_GameControllerButton::SDL_CONTROLLER_BUTTON_PADDLE3: return "R5";
        case SDL_GameControllerButton::SDL_CONTROLLER_BUTTON_PADDLE4: return "L5";
        default: return "Button " + std::to_string(button);
    }
}

static std::unordered_map<SDL_Scancode, std::string> scancode_codepoints{
    { SDL_SCANCODE_LEFT, PF_KEYBOARD_LEFT },
    // promptfont has UP and RIGHT swapped
    { SDL_SCANCODE_UP, PF_KEYBOARD_RIGHT },
    { SDL_SCANCODE_RIGHT, PF_KEYBOARD_UP },
    { SDL_SCANCODE_DOWN, PF_KEYBOARD_DOWN },
    { SDL_SCANCODE_A, PF_KEYBOARD_A },
    { SDL_SCANCODE_B, PF_KEYBOARD_B },
    { SDL_SCANCODE_C, PF_KEYBOARD_C },
    { SDL_SCANCODE_D, PF_KEYBOARD_D },
    { SDL_SCANCODE_E, PF_KEYBOARD_E },
    { SDL_SCANCODE_F, PF_KEYBOARD_F },
    { SDL_SCANCODE_G, PF_KEYBOARD_G },
    { SDL_SCANCODE_H, PF_KEYBOARD_H },
    { SDL_SCANCODE_I, PF_KEYBOARD_I },
    { SDL_SCANCODE_J, PF_KEYBOARD_J },
    { SDL_SCANCODE_K, PF_KEYBOARD_K },
    { SDL_SCANCODE_L, PF_KEYBOARD_L },
    { SDL_SCANCODE_M, PF_KEYBOARD_M },
    { SDL_SCANCODE_N, PF_KEYBOARD_N },
    { SDL_SCANCODE_O, PF_KEYBOARD_O },
    { SDL_SCANCODE_P, PF_KEYBOARD_P },
    { SDL_SCANCODE_Q, PF_KEYBOARD_Q },
    { SDL_SCANCODE_R, PF_KEYBOARD_R },
    { SDL_SCANCODE_S, PF_KEYBOARD_S },
    { SDL_SCANCODE_T, PF_KEYBOARD_T },
    { SDL_SCANCODE_U, PF_KEYBOARD_U },
    { SDL_SCANCODE_V, PF_KEYBOARD_V },
    { SDL_SCANCODE_W, PF_KEYBOARD_W },
    { SDL_SCANCODE_X, PF_KEYBOARD_X },
    { SDL_SCANCODE_Y, PF_KEYBOARD_Y },
    { SDL_SCANCODE_Z, PF_KEYBOARD_Z },
    { SDL_SCANCODE_0, PF_KEYBOARD_0 },
    { SDL_SCANCODE_1, PF_KEYBOARD_1 },
    { SDL_SCANCODE_2, PF_KEYBOARD_2 },
    { SDL_SCANCODE_3, PF_KEYBOARD_3 },
    { SDL_SCANCODE_4, PF_KEYBOARD_4 },
    { SDL_SCANCODE_5, PF_KEYBOARD_5 },
    { SDL_SCANCODE_6, PF_KEYBOARD_6 },
    { SDL_SCANCODE_7, PF_KEYBOARD_7 },
    { SDL_SCANCODE_8, PF_KEYBOARD_8 },
    { SDL_SCANCODE_9, PF_KEYBOARD_9 },
    { SDL_SCANCODE_ESCAPE, PF_KEYBOARD_ESCAPE },
    { SDL_SCANCODE_F1, PF_KEYBOARD_F1 },
    { SDL_SCANCODE_F2, PF_KEYBOARD_F2 },
    { SDL_SCANCODE_F3, PF_KEYBOARD_F3 },
    { SDL_SCANCODE_F4, PF_KEYBOARD_F4 },
    { SDL_SCANCODE_F5, PF_KEYBOARD_F5 },
    { SDL_SCANCODE_F6, PF_KEYBOARD_F6 },
    { SDL_SCANCODE_F7, PF_KEYBOARD_F7 },
    { SDL_SCANCODE_F8, PF_KEYBOARD_F8 },
    { SDL_SCANCODE_F9, PF_KEYBOARD_F9 },
    { SDL_SCANCODE_F10, PF_KEYBOARD_F10 },
    { SDL_SCANCODE_F11, PF_KEYBOARD_F11 },
    { SDL_SCANCODE_F12, PF_KEYBOARD_F12 },
    { SDL_SCANCODE_PRINTSCREEN, PF_KEYBOARD_PRINT_SCREEN },
    { SDL_SCANCODE_SCROLLLOCK, PF_KEYBOARD_SCROLL_LOCK },
    { SDL_SCANCODE_PAUSE, PF_KEYBOARD_PAUSE },
    { SDL_SCANCODE_INSERT, PF_KEYBOARD_INSERT },
    { SDL_SCANCODE_HOME, PF_KEYBOARD_HOME },
    { SDL_SCANCODE_PAGEUP, PF_KEYBOARD_PAGE_UP },
    { SDL_SCANCODE_DELETE, PF_KEYBOARD_DELETE },
    { SDL_SCANCODE_END, PF_KEYBOARD_END },
    { SDL_SCANCODE_PAGEDOWN, PF_KEYBOARD_PAGE_DOWN },
    { SDL_SCANCODE_SPACE, PF_KEYBOARD_SPACE },
    { SDL_SCANCODE_BACKSPACE, PF_KEYBOARD_BACKSPACE },
    { SDL_SCANCODE_TAB, PF_KEYBOARD_TAB },
    { SDL_SCANCODE_RETURN, PF_KEYBOARD_ENTER },
    { SDL_SCANCODE_CAPSLOCK, PF_KEYBOARD_CAPS },
    { SDL_SCANCODE_NUMLOCKCLEAR, PF_KEYBOARD_NUM_LOCK },
    { SDL_SCANCODE_LSHIFT, "L" PF_KEYBOARD_SHIFT },
    { SDL_SCANCODE_RSHIFT, "R" PF_KEYBOARD_SHIFT },
};

static std::string keyboard_input_to_string(SDL_Scancode key) {
    if (scancode_codepoints.find(key) != scancode_codepoints.end()) {
        return scancode_codepoints[key];
    }
    return std::to_string(key);
}

static std::string controller_axis_to_string(int axis) {
    bool positive = axis > 0;
    SDL_GameControllerAxis actual_axis = SDL_GameControllerAxis(abs(axis) - 1);
    switch (actual_axis) {
        case SDL_GameControllerAxis::SDL_CONTROLLER_AXIS_LEFTX: return positive ? "\u21C0" : "\u21BC";
        case SDL_GameControllerAxis::SDL_CONTROLLER_AXIS_LEFTY: return positive ? "\u21C2" : "\u21BE";
        case SDL_GameControllerAxis::SDL_CONTROLLER_AXIS_RIGHTX: return positive ? "\u21C1" : "\u21BD";
        case SDL_GameControllerAxis::SDL_CONTROLLER_AXIS_RIGHTY: return positive ? "\u21C3" : "\u21BF";
        case SDL_GameControllerAxis::SDL_CONTROLLER_AXIS_TRIGGERLEFT: return positive ? "\u2196" : "\u21DC";
        case SDL_GameControllerAxis::SDL_CONTROLLER_AXIS_TRIGGERRIGHT: return positive ? "\u2197" : "\u21DD";
        default: return "Axis " + std::to_string(actual_axis) + (positive ? '+' : '-');
    }
}

} // namespace

std::string InputField::to_string() const {
    switch (input_type) {
        case field_key: return keyboard_input_to_string((SDL_Scancode)input_id);
        case field_mouse:
            switch (input_id) {
                case SDL_BUTTON_LEFT: return PF_MOUSE_1;
                case SDL_BUTTON_RIGHT: return PF_MOUSE_2;
                case SDL_BUTTON_MIDDLE: return PF_MOUSE_3;
                default: return PF_DEVICE_MOUSE + std::to_string(input_id);
            }
        case field_button: return controller_button_to_string((SDL_GameControllerButton)input_id);
        case field_axis: return controller_axis_to_string(input_id);
        default: return "";
    }
}

size_t recomp::get_num_inputs() { return std::size(inputs); }
const std::string& recomp::get_input_name(GameInput input) { return inputs[(size_t)input].name; }
const std::string& recomp::get_input_enum_name(GameInput input) { return inputs[(size_t)input].id; }

GameInput recomp::get_input_from_enum_name(const std::string& name) {
    size_t i = 0;
    while (i < std::size(inputs) && inputs[i].id != name) i++;
    return (GameInput)i;
}

InputField recomp::get_input_binding(GameInput input, size_t slot, InputDevice device) {
    if (input == GameInput::COUNT || slot >= bindings_per_input) return {};
    return to_field(settings.bindings[device_index(device)][inputs[(size_t)input].action][slot]);
}

void recomp::set_input_binding(GameInput input, size_t slot, InputDevice device, InputField value) {
    settings.bindings[device_index(device)][inputs[(size_t)input].action][slot] = to_binding(value);
    ut::post(ut::settings_changed);
}

void recomp::reset_input_bindings(InputDevice device) {
    settings.bindings[device_index(device)] = ut::default_bindings()[device_index(device)];
    ut::post(ut::settings_changed);
}

void recomp::reset_single_input_binding(InputDevice device, GameInput input) {
    ut::Action action = inputs[(size_t)input].action;
    settings.bindings[device_index(device)][action] = ut::default_bindings()[device_index(device)][action];
    ut::post(ut::settings_changed);
}

InputDevice recomp::get_last_input_device() { return last_device; }

void recomp::note_input_device(const SDL_Event& event) {
    if (event.type == SDL_KEYDOWN || event.type == SDL_MOUSEBUTTONDOWN) last_device = InputDevice::Keyboard;
    else if (event.type == SDL_CONTROLLERBUTTONDOWN ||
             (event.type == SDL_CONTROLLERAXISMOTION && std::abs((int)event.caxis.value) > 16384)) last_device = InputDevice::Controller;
}

void recomp::start_scanning_input(InputDevice device) { scanning = device; }
void recomp::stop_scanning_input() { scanning = InputDevice::COUNT; }
bool recomp::scanning_input() { return scanning != InputDevice::COUNT; }

bool recomp::scan_event(const SDL_Event& event) {
    if (!scanning_input()) {
        return false;
    }
    if (event.type == SDL_KEYDOWN && event.key.keysym.scancode == SDL_SCANCODE_ESCAPE) {
        cancel_scanning_input();
        return true;
    }
    InputField field{};
    if (scanning == InputDevice::Keyboard) {
        if (event.type == SDL_KEYDOWN && !event.key.repeat) field = { field_key, event.key.keysym.scancode };
        else if (event.type == SDL_MOUSEBUTTONDOWN) field = { field_mouse, event.button.button };
        else if (event.type == SDL_CONTROLLERBUTTONDOWN) cancel_scanning_input(); // there's only a controller at hand
    } else {
        if (event.type == SDL_CONTROLLERBUTTONDOWN) field = { field_button, event.cbutton.button };
        else if (event.type == SDL_CONTROLLERAXISMOTION && std::abs((int)event.caxis.value) > 20000) {
            field = { field_axis, event.caxis.value > 0 ? event.caxis.axis + 1 : -(event.caxis.axis + 1) };
        }
    }
    if (field.input_type != field_none) {
        stop_scanning_input();
        finish_scanning_input(field);
    }
    return true;
}

std::string recompui::bound_glyph(GameInput input, const char* fallback) {
    for (InputDevice device : { recomp::get_last_input_device(), InputDevice::Keyboard }) {
        for (size_t i = 0; i < recomp::bindings_per_input; i++) {
            std::string glyph = recomp::get_input_binding(input, i, device).to_string();
            if (!glyph.empty()) return glyph;
        }
    }
    return fallback;
}

// next to the program, wherever it was started from
std::filesystem::path tml::get_program_path() {
    static const std::filesystem::path path = [] {
        char* base = SDL_GetBasePath();
        std::filesystem::path result = base != nullptr ? base : "";
        SDL_free(base);
        return result;
    }();
    return path;
}

std::filesystem::path tml::get_asset_path(const char* asset) {
    return get_program_path() / "assets" / asset;
}
