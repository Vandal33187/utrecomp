#pragma once

#include "SDL.h"

// The menu over the game: the tabbed config menu of Zelda 64: Recompiled, with this port's options. Escape or the menu
// button of the controller opens it, and the launcher does for the mods.
namespace recompui {
    void init_overlay();
    void update_overlay();
    bool overlay_event(const SDL_Event& event);
    bool overlay_open();
    // tab is one of ut::MenuTab, or -1 for the one it was on
    void open_overlay(int tab = -1);
    void close_overlay();

    void ask_to_quit();
} // namespace recompui
