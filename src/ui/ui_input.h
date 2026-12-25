#pragma once

#include "RmlUi/Core.h"

namespace recompui {
    // input target for the UI context, and current input state
    struct InputTarget {
        Rml::Context* context;
        bool* mouse_is_active;
        int* last_mouse_position;
        // a stick pushed over, until it returns
    };

    struct InputFrame {
        bool mouse_moved = false;
        bool mouse_clicked = false;
        bool non_mouse_interacted = false;
        bool cont_interacted = false;
        bool kb_interacted = false;
    };

    // Processes everything since last call: menus that read input themselves get each event first, then RmlUi gets what
    // its screens use. Returns what was used, for focus.
    InputFrame process_ui_events(const InputTarget& target);
} // namespace recompui
