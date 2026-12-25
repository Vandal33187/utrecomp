#pragma once

#include <span>

#include "SDL.h"

namespace recompui {
    // A UI piece with its own context: created once, updated every frame, and given keyboard and controller input before
    // the rest of the UI if it reads them itself. The order here is the order they're created, updated and offered events.
    struct Component {
        void (*init)();
        void (*update)();
        // whether it used the event, null for ones that don't read input themselves
        bool (*event)(const SDL_Event& event);
    };

    std::span<const Component> components();
} // namespace recompui
