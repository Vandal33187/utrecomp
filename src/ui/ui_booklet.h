#pragma once

#include "SDL.h"

// Ultimate Trial's instruction booklet, page by page over whatever opened it
namespace recompui {
    void init_booklet();
    void update_booklet();
    bool booklet_event(const SDL_Event& event);
    bool booklet_open();
    void open_booklet();
} // namespace recompui
