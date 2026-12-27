#pragma once

#include <optional>

#include "recomp_input.h"

// What the settings screen edits, separate from the screen itself: the controls. The options are in
// src/ut/options.h.
namespace recompui::config {
    // device whose bindings are shown, and the binding being recorded
    recomp::InputDevice& binding_device();
    // shared: another control may have it too, which the overlay allows and the launcher's settings don't
    void begin_binding(recomp::GameInput input, int slot, bool shared = false);
    bool binding_active();
    int binding_slot();

    // a control pressed while binding that's already in use, so it wasn't bound
    struct BindingRefusal {
        recomp::InputField field;
        recomp::GameInput owner;
    };
    // the last one, for a few seconds
    std::optional<BindingRefusal> binding_refusal();
} // namespace recompui::config
