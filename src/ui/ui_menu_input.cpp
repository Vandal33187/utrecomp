#include <array>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <map>

#include "ui_menu_input.h"

namespace {
    using namespace recompui;

    MenuBindingLookup lookup = nullptr;

    // priority when one button is bound to several controls
    struct Mapping {
        MenuControl control;
        MenuKey key;
    };

    constexpr Mapping pause_mappings[] = {
        { MenuControl::Start, MenuKey::Start },   { MenuControl::Toggle, MenuKey::Start },
        { MenuControl::CLeft, MenuKey::CLeft },   { MenuControl::CDown, MenuKey::CDown },
        { MenuControl::CRight, MenuKey::CRight }, { MenuControl::CUp, MenuKey::CUp },
        { MenuControl::Accept, MenuKey::Accept }, { MenuControl::A, MenuKey::Accept },
        { MenuControl::B, MenuKey::Back },        { MenuControl::Z, MenuKey::Page },
        { MenuControl::L, MenuKey::PrevTab },     { MenuControl::R, MenuKey::NextTab },
        { MenuControl::Apply, MenuKey::Reset },
    };

    // Same, with accept ahead of Start, and reset ahead of Start too so a button put on both resets here instead of
    // leaving. B stays ahead of reset, so a button on both always leaves. With no pages, Z goes back a category like L,
    // the trigger opposite R. The C buttons aren't here: they're on the right stick and the face buttons, which do the usual
    // menu things instead.
    constexpr Mapping plain_mappings[] = {
        { MenuControl::Accept, MenuKey::Accept }, { MenuControl::B, MenuKey::Back },
        { MenuControl::Apply, MenuKey::Reset },   { MenuControl::Start, MenuKey::Start },
        { MenuControl::Toggle, MenuKey::Start },  { MenuControl::A, MenuKey::Accept },
        { MenuControl::Z, MenuKey::PrevTab },     { MenuControl::L, MenuKey::PrevTab },
        { MenuControl::R, MenuKey::NextTab },
    };

    bool bound(MenuControl control, MenuDevice device, MenuBindingType type, int32_t id) {
        return lookup != nullptr && lookup(control, device, type, id);
    }

    bool pause_style(MenuStyle style) {
        return style == MenuStyle::Pause || style == MenuStyle::PauseSettings;
    }

    bool settings_style(MenuStyle style) {
        return style == MenuStyle::Settings || style == MenuStyle::PauseSettings;
    }

    constexpr int32_t left_trigger = SDL_CONTROLLER_AXIS_TRIGGERLEFT + 1;
    constexpr int32_t right_trigger = SDL_CONTROLLER_AXIS_TRIGGERRIGHT + 1;

    // The category keys of the settings screens, ahead of what they do in game. The menu's own controls keep their
    // button.
    std::optional<MenuKey> category_key(MenuStyle style, MenuDevice device, MenuBindingType type, int32_t id,
                                        bool shift) {
        if (!settings_style(style)) {
            return std::nullopt;
        }
        bool left = false;
        bool right = false;
        if (type == MenuBindingType::Keyboard) {
            left = id == SDL_SCANCODE_Q || (id == SDL_SCANCODE_TAB && shift);
            right = id == SDL_SCANCODE_E || (id == SDL_SCANCODE_TAB && !shift);
        } else if (type == MenuBindingType::ControllerDigital) {
            left = id == SDL_CONTROLLER_BUTTON_LEFTSHOULDER;
            right = id == SDL_CONTROLLER_BUTTON_RIGHTSHOULDER;
        } else if (type == MenuBindingType::ControllerAnalog) {
            left = id == left_trigger;
            right = id == right_trigger;
        }
        if (!left && !right) {
            return std::nullopt;
        }
        for (MenuControl control : { MenuControl::Accept, MenuControl::Apply, MenuControl::Toggle }) {
            if (bound(control, device, type, id)) {
                return std::nullopt;
            }
        }
        if (style == MenuStyle::PauseSettings && id == left_trigger && type == MenuBindingType::ControllerAnalog &&
            bound(MenuControl::Z, device, type, id)) {
            return MenuKey::Page;
        }
        return left ? MenuKey::PrevTab : MenuKey::NextTab;
    }

    // what this key, button or axis is set to do, if anything
    std::optional<MenuKey> bound_key(MenuStyle style, MenuDevice device, MenuBindingType type, int32_t id,
                                     bool shift = false) {
        if (std::optional<MenuKey> category = category_key(style, device, type, id, shift)) {
            return category;
        }
        const Mapping* list = pause_style(style) ? pause_mappings : plain_mappings;
        size_t count = pause_style(style) ? std::size(pause_mappings) : std::size(plain_mappings);
        for (size_t i = 0; i < count; i++) {
            const Mapping& mapping = list[i];
            if (bound(mapping.control, device, type, id)) {
                return mapping.key;
            }
        }
        return std::nullopt;
    }

    constexpr float axis_on = 0.5f;
    constexpr float axis_off = 0.15f;

    // which way each axis is pushed past its threshold, negative and positive, for each pad: Steam can show the same one twice
    std::map<SDL_JoystickID, std::array<std::array<bool, 2>, SDL_CONTROLLER_AXIS_MAX>> axis_down;

    // The button or axis that holds a direction. Only that one lets go of it, a stick at rest still says so now and then.
    struct {
        SDL_JoystickID pad = -1;
        int button = -1, axis = -1;
    } holding;

    std::optional<MenuPress> key_press(const SDL_KeyboardEvent& key, MenuStyle style) {
        SDL_Scancode code = key.keysym.scancode;
        bool repeat = key.repeat != 0;
        auto press = [&](MenuKey k) { return MenuPress{ k, false, repeat }; };

        // arrows always move
        if (code == SDL_SCANCODE_UP)
            return press(MenuKey::Up);
        if (code == SDL_SCANCODE_DOWN)
            return press(MenuKey::Down);
        if (code == SDL_SCANCODE_LEFT)
            return press(MenuKey::Left);
        if (code == SDL_SCANCODE_RIGHT)
            return press(MenuKey::Right);

        bool shift = (key.keysym.mod & KMOD_SHIFT) != 0;
        if (std::optional<MenuKey> mapped =
                bound_key(style, MenuDevice::Keyboard, MenuBindingType::Keyboard, code, shift)) {
            // buttons don't repeat
            return repeat ? std::nullopt : std::optional<MenuPress>(press(*mapped));
        }

        // WASD move when they aren't bound to something else (they're the C buttons by default)
        if (code == SDL_SCANCODE_W)
            return press(MenuKey::Up);
        if (code == SDL_SCANCODE_S)
            return press(MenuKey::Down);
        if (code == SDL_SCANCODE_A)
            return press(MenuKey::Left);
        if (code == SDL_SCANCODE_D)
            return press(MenuKey::Right);
        if (repeat) {
            return std::nullopt;
        }
        if (code == SDL_SCANCODE_ESCAPE)
            return press(MenuKey::Start);
        if (code == SDL_SCANCODE_RETURN || code == SDL_SCANCODE_KP_ENTER)
            return press(MenuKey::Accept);
        if (code == SDL_SCANCODE_TAB)
            return press(shift ? MenuKey::PrevTab : MenuKey::NextTab);
        if (code == SDL_SCANCODE_Q)
            return press(MenuKey::PrevTab);
        if (code == SDL_SCANCODE_E)
            return press(MenuKey::NextTab);
        if (code == SDL_SCANCODE_F)
            return press(MenuKey::Reset);
        return std::nullopt;
    }

    std::optional<MenuPress> button_press(int button, MenuStyle style) {
        auto press = [](MenuKey k, bool held = false) { return MenuPress{ k, held, false }; };

        // the d-pad moves, whatever else it's bound to
        if (button == SDL_CONTROLLER_BUTTON_DPAD_UP)
            return press(MenuKey::Up, true);
        if (button == SDL_CONTROLLER_BUTTON_DPAD_DOWN)
            return press(MenuKey::Down, true);
        if (button == SDL_CONTROLLER_BUTTON_DPAD_LEFT)
            return press(MenuKey::Left, true);
        if (button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT)
            return press(MenuKey::Right, true);

        if (std::optional<MenuKey> mapped =
                bound_key(style, MenuDevice::Controller, MenuBindingType::ControllerDigital, button)) {
            return press(*mapped);
        }

        // unbound buttons do the usual menu thing
        if (button == SDL_CONTROLLER_BUTTON_START || button == SDL_CONTROLLER_BUTTON_BACK)
            return press(MenuKey::Start);
        if (button == SDL_CONTROLLER_BUTTON_A)
            return press(MenuKey::Accept);
        if (button == SDL_CONTROLLER_BUTTON_B)
            return press(MenuKey::Back);
        if (button == SDL_CONTROLLER_BUTTON_LEFTSHOULDER)
            return press(MenuKey::PrevTab);
        if (button == SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)
            return press(MenuKey::NextTab);
        if (button == SDL_CONTROLLER_BUTTON_Y)
            return press(MenuKey::Reset);
        return std::nullopt;
    }

    // a trigger or the right stick, in one direction. Unbound triggers page like the bumpers.
    std::optional<MenuKey> axis_key(MenuStyle style, int32_t id) {
        if (std::optional<MenuKey> mapped =
                bound_key(style, MenuDevice::Controller, MenuBindingType::ControllerAnalog, id)) {
            return mapped;
        }
        if (id == left_trigger) {
            return MenuKey::PrevTab;
        }
        if (id == right_trigger) {
            return MenuKey::NextTab;
        }
        return std::nullopt;
    }

    bool is_dpad(int button) {
        return button == SDL_CONTROLLER_BUTTON_DPAD_UP || button == SDL_CONTROLLER_BUTTON_DPAD_DOWN ||
               button == SDL_CONTROLLER_BUTTON_DPAD_LEFT || button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT;
    }

    // An axis crossing its threshold. The left stick moves the cursor and stays down until released, the triggers and
    // right stick are one press each time.
    std::optional<MenuPress> axis_press(const SDL_ControllerAxisEvent& axis_event, MenuStyle style) {
        int axis = axis_event.axis;
        if (axis < 0 || axis >= SDL_CONTROLLER_AXIS_MAX) {
            return std::nullopt;
        }
        float value = axis_event.value * (1.0f / 32768.0f);
        std::optional<MenuPress> result;

        for (int side = 0; side < 2; side++) {
            float signed_value = side == 0 ? -value : value;
            bool& down = axis_down[axis_event.which][axis][side];
            if (signed_value > axis_on && !down) {
                down = true;
                if (result) {
                    continue;
                }
                bool positive = side == 1;
                if (axis == SDL_CONTROLLER_AXIS_LEFTX) {
                    result = MenuPress{ positive ? MenuKey::Right : MenuKey::Left, true, false };
                } else if (axis == SDL_CONTROLLER_AXIS_LEFTY) {
                    result = MenuPress{ positive ? MenuKey::Down : MenuKey::Up, true, false };
                } else if (std::optional<MenuKey> mapped = axis_key(style, (axis + 1) * (positive ? 1 : -1))) {
                    result = MenuPress{ *mapped, false, false };
                }
            } else if (signed_value < axis_off) {
                down = false;
            }
        }
        return result;
    }
} // namespace

void recompui::set_menu_binding_lookup(MenuBindingLookup new_lookup) {
    lookup = new_lookup;
}

void recompui::observe_menu_input(const SDL_Event& event) {
    if (event.type == SDL_CONTROLLERAXISMOTION) {
        // only the effect on which axes are down matters
        axis_press(event.caxis, MenuStyle::Pause);
    }
}

std::optional<recompui::MenuPress> recompui::menu_press(const SDL_Event& event, MenuStyle style) {
    std::optional<MenuPress> result;
    switch (event.type) {
        case SDL_KEYDOWN: result = key_press(event.key, style); break;
        case SDL_CONTROLLERBUTTONDOWN: result = button_press(event.cbutton.button, style); break;
        case SDL_CONTROLLERAXISMOTION: result = axis_press(event.caxis, style); break;
        default: break;
    }
    if (result && result->held) {
        if (event.type == SDL_CONTROLLERBUTTONDOWN) {
            holding = { event.cbutton.which, event.cbutton.button, -1 };
        } else {
            holding = { event.caxis.which, -1, event.caxis.axis };
        }
    }
    return result;
}

std::optional<recompui::MenuKey> recompui::menu_key_of(MenuBindingType type, int32_t id, MenuStyle style) {
    std::optional<MenuKey> key;
    if (type == MenuBindingType::Keyboard) {
        SDL_KeyboardEvent event{};
        event.keysym.scancode = static_cast<SDL_Scancode>(id);
        if (std::optional<MenuPress> press = key_press(event, style)) {
            key = press->key;
        }
    } else if (type == MenuBindingType::ControllerDigital) {
        if (std::optional<MenuPress> press = button_press(id, style)) {
            key = press->key;
        }
    } else if (type == MenuBindingType::ControllerAnalog && id != 0) {
        // the left stick moves
        int axis = std::abs(id) - 1;
        if (axis == SDL_CONTROLLER_AXIS_LEFTX) {
            key = id > 0 ? MenuKey::Right : MenuKey::Left;
        } else if (axis == SDL_CONTROLLER_AXIS_LEFTY) {
            key = id > 0 ? MenuKey::Down : MenuKey::Up;
        } else {
            key = axis_key(style, id);
        }
    }
    return key;
}

std::optional<recompui::MenuKey> recompui::dpad_binding(const SDL_Event& event, MenuStyle style) {
    if (event.type != SDL_CONTROLLERBUTTONDOWN || !is_dpad(event.cbutton.button)) {
        return std::nullopt;
    }
    std::optional<MenuKey> key =
        bound_key(style, MenuDevice::Controller, MenuBindingType::ControllerDigital, event.cbutton.button);
    return key;
}

std::optional<recompui::MenuRelease> recompui::menu_release(const SDL_Event& event) {
    if (event.type == SDL_CONTROLLERBUTTONUP) {
        int button = event.cbutton.button;
        if (event.cbutton.which != holding.pad || button != holding.button) {
            return std::nullopt;
        }
        if (button == SDL_CONTROLLER_BUTTON_DPAD_UP || button == SDL_CONTROLLER_BUTTON_DPAD_DOWN) {
            return MenuRelease{ false, true };
        }
        if (button == SDL_CONTROLLER_BUTTON_DPAD_LEFT || button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT) {
            return MenuRelease{ true, false };
        }
        return std::nullopt;
    }
    if (event.type == SDL_CONTROLLERAXISMOTION) {
        int axis = event.caxis.axis;
        if (event.caxis.which != holding.pad || axis != holding.axis) {
            return std::nullopt;
        }
        float value = event.caxis.value * (1.0f / 32768.0f);
        if (std::abs(value) < axis_off) {
            return MenuRelease{ axis == SDL_CONTROLLER_AXIS_LEFTX, axis == SDL_CONTROLLER_AXIS_LEFTY };
        }
    }
    return std::nullopt;
}

void recompui::MenuRepeater::hold(MenuKey new_key, std::chrono::steady_clock::time_point now) {
    held = true;
    key = new_key;
    count = 0;
    next = now + std::chrono::milliseconds(350);
}

void recompui::MenuRepeater::release(bool horizontal, bool vertical) {
    bool is_horizontal = key == MenuKey::Left || key == MenuKey::Right;
    if ((is_horizontal && horizontal) || (!is_horizontal && vertical)) {
        held = false;
    }
}

std::optional<recompui::MenuKey> recompui::MenuRepeater::poll(std::chrono::steady_clock::time_point now) {
    if (!held || now < next) {
        return std::nullopt;
    }
    // short delay, then a steady rate
    count++;
    next = now + std::chrono::milliseconds(count < 3 ? 120 : 80);
    return key;
}
