#pragma once

#include <optional>

#include "ultramodern/config.hpp"
#include "recomp_input.h"

// What the settings screen edits, separate from the screen itself. Graphics options change here and the screen
// applies them immediately.
namespace recompui::config {
    ultramodern::renderer::GraphicsConfig& staged_graphics();
    bool graphics_changed();
    void apply_graphics();
    void discard_graphics();

    // device whose bindings are shown, and the binding being recorded
    recomp::InputDevice& binding_device();
    void begin_binding(recomp::GameInput input, int slot);
    bool binding_active();

    // a control pressed while binding that's already in use, so it wasn't bound
    struct BindingRefusal {
        recomp::InputField field;
        recomp::GameInput owner;
    };
    // the last one, for a few seconds
    std::optional<BindingRefusal> binding_refusal();
} // namespace recompui::config
