#pragma once

#include <deque>
#include <string>

union SDL_Event;

// Between the window on the main thread and the menus, which run on RT64's (src/ui). They get every event, and tell
// when they have the controls.
namespace ut {
    enum MenuTab { tab_general, tab_controls, tab_graphics, tab_sound, tab_mods, tab_archipelago, tab_debug, num_tabs };

    // On the main thread. True if the event was for the menus.
    bool menu_event(const SDL_Event* event);
    // from any thread: a menu or the launcher is up
    bool menu_open();
    // the pointer should show over it
    bool menu_pointer();
    // The launcher is up until the game starts, with the menus over it
    bool launcher_open();
    void set_launcher(bool open);

    // from the menus
    void set_menu_state(bool open, bool pointer);
    void set_menu_typing(bool typing); // a text field has the keyboard
    // messages, newest first, for the Archipelago page. The number goes up with each one.
    std::deque<std::string> message_history(int* number);
} // namespace ut
