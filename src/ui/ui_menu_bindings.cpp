#include "recomp_input.h"
#include "recomp_ui.h"
#include "ui_menu_input.h"

namespace {
    using recompui::MenuControl;

    recomp::GameInput game_input(MenuControl control) {
        switch (control) {
            case MenuControl::Start: return recomp::GameInput::START;
            case MenuControl::A: return recomp::GameInput::A;
            case MenuControl::B: return recomp::GameInput::B;
            case MenuControl::Z: return recomp::GameInput::Z;
            case MenuControl::L: return recomp::GameInput::L;
            case MenuControl::R: return recomp::GameInput::R;
            case MenuControl::CLeft: return recomp::GameInput::C_LEFT;
            case MenuControl::CDown: return recomp::GameInput::C_DOWN;
            case MenuControl::CRight: return recomp::GameInput::C_RIGHT;
            case MenuControl::CUp: return recomp::GameInput::C_UP;
            case MenuControl::Accept: return recomp::GameInput::ACCEPT_MENU;
            case MenuControl::Apply: return recomp::GameInput::APPLY_MENU;
            case MenuControl::Toggle: return recomp::GameInput::TOGGLE_MENU;
        }
        return recomp::GameInput::COUNT;
    }

    bool is_bound(MenuControl control, recompui::MenuDevice device, recompui::MenuBindingType type, int32_t id) {
        recomp::InputDevice input_device =
            device == recompui::MenuDevice::Keyboard ? recomp::InputDevice::Keyboard : recomp::InputDevice::Controller;
        recomp::GameInput input = game_input(control);
        for (size_t i = 0; i < recomp::bindings_per_input; i++) {
            const recomp::InputField& field = recomp::get_input_binding(input, i, input_device);
            if (field.input_type == static_cast<uint32_t>(type) && field.input_id == id) {
                return true;
            }
        }
        return false;
    }
} // namespace

void recompui::install_menu_bindings() {
    set_menu_binding_lookup(is_bound);
}
