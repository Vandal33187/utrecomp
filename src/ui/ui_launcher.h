#pragma once

#include "SDL.h"

// The screen before the game, in the manner of Zelda 64: Recompiled: it asks for the ROM and the patch, starts the game and
// opens the settings. It's up until the ROM is there, or at every start if the player wants that.
namespace recompui {
    void init_launcher();
    void update_launcher();
    bool launcher_event(const SDL_Event& event);
    bool launcher_shown();
} // namespace recompui
