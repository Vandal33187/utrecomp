#pragma once

#include <chrono>
#include <cstdint>
#include <optional>

#include "SDL.h"

// Keyboard and controller as a menu sees them, in terms of the player's bindings. Every menu that reads input
// itself (pause menu, settings, dialogs) goes through this, so the same button does the same thing in all of them.
//
// A player binding wins over what a menu would do with that button by default, except for changing categories in the
// settings. Triggers and the right stick are axes, so they're turned into presses here too.
namespace recompui {
    // controls menus care about
    enum class MenuControl {
        Start,
        A,
        B,
        Z,
        L,
        R,
        CLeft,
        CDown,
        CRight,
        CUp,
        // menu only: accept, apply (reset), and toggle (Escape, controller Back)
        Accept,
        Apply,
        Toggle,
    };

    enum class MenuDevice {
        Keyboard,
        Controller,
    };

    // binding storage, same as recomp::InputField
    enum class MenuBindingType : uint32_t {
        None = 0,
        Keyboard,
        Mouse,
        ControllerDigital,
        // axis plus one, negative for the other direction
        ControllerAnalog,
    };

    // whether the player has this control on that key, button or axis
    using MenuBindingLookup = bool (*)(MenuControl control, MenuDevice device, MenuBindingType type, int32_t id);
    void set_menu_binding_lookup(MenuBindingLookup lookup);
    // reads the game's bindings once they're loaded
    void install_menu_bindings();

    enum class MenuKey {
        Up,
        Down,
        Left,
        Right,
        Accept,
        Back,
        Start,
        Page,
        PrevTab,
        NextTab,
        CLeft,
        CDown,
        CRight,
        CUp,
        Reset,
    };

    struct MenuPress {
        MenuKey key;
        // pad or stick directions stay down until released, the OS repeats keys itself
        bool held = false;
        // repeated by the keyboard
        bool repeat = false;
    };

    // How a menu uses the controls. The pause menu is the game's own, so Start closes it and the C buttons equip items. A
    // plain menu (dialog, settings) treats the accept key as accept even if it's also Start, and the C buttons do menu
    // things: right backs out, down resets.
    //
    // The settings screens can always be paged through, or moving L, R or Z to another button there could cut off the
    // rest of the screen. The left bumper and trigger go back a category and the right ones forward whatever they're
    // bound to in game, and so do Shift+Tab and Tab. L, R and Z do it too wherever they are.
    enum class MenuStyle {
        Pause,
        Plain,
        // the pause menu's settings page, where Z on the left trigger still turns the page
        PauseSettings,
        // settings over the title screen and the game
        Settings,
    };

    // menu press for an event, if any
    std::optional<MenuPress> menu_press(const SDL_Event& event, MenuStyle style = MenuStyle::Pause);

    // what a bound key, button or axis does in a menu, if anything
    std::optional<MenuKey> menu_key_of(MenuBindingType type, int32_t id, MenuStyle style);

    // The control the player has on a d-pad press. The d-pad always moves in menus, so this is what it would do
    // otherwise (C buttons by default).
    std::optional<MenuKey> dpad_binding(const SDL_Event& event, MenuStyle style);

    struct MenuRelease {
        bool horizontal = false;
        bool vertical = false;
    };

    // stick or d-pad direction released
    std::optional<MenuRelease> menu_release(const SDL_Event& event);

    // Every event comes through here after the menus, so a trigger held before a menu opened is known to be down and
    // doesn't count as a press when it moves a little
    void observe_menu_input(const SDL_Event& event);

    // a held direction repeats after a short delay
    class MenuRepeater {
    public:
        void hold(MenuKey key, std::chrono::steady_clock::time_point now);
        // a direction was released, drop the held one if it was on that axis
        void release(bool horizontal, bool vertical);
        // key to act on this frame, if the delay is up
        std::optional<MenuKey> poll(std::chrono::steady_clock::time_point now);
        bool holding() const { return held; }

    private:
        bool held = false;
        MenuKey key = MenuKey::Up;
        std::chrono::steady_clock::time_point next{};
        int count = 0;
    };
} // namespace recompui
