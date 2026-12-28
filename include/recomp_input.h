#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

union SDL_Event;

namespace recomp {
// x-macros to build input enums and arrays.
// First parameter is the enum name, second is the action in src/ut/settings.h, third is the readable name.
#define DEFINE_N64_BUTTON_INPUTS()          \
    DEFINE_INPUT(A, act_a, "Action (A)")    \
    DEFINE_INPUT(B, act_b, "Attack (B)")    \
    DEFINE_INPUT(Z, act_z, "Target (Z)")    \
    DEFINE_INPUT(START, act_start, "Start") \
    DEFINE_INPUT(L, act_l, "Map (L)")       \
    DEFINE_INPUT(R, act_r, "Shield (R)")    \
    DEFINE_INPUT(C_UP, act_cu, "C Up")      \
    DEFINE_INPUT(C_LEFT, act_cl, "C Left")  \
    DEFINE_INPUT(C_DOWN, act_cd, "C Down")  \
    DEFINE_INPUT(C_RIGHT, act_cr, "C Right")

#define DEFINE_DPAD_INPUTS()                    \
    DEFINE_INPUT(DPAD_UP, act_du, "D-Pad Up")   \
    DEFINE_INPUT(DPAD_DOWN, act_dd, "D-Pad Down") \
    DEFINE_INPUT(DPAD_LEFT, act_dl, "D-Pad Left") \
    DEFINE_INPUT(DPAD_RIGHT, act_dr, "D-Pad Right")

#define DEFINE_EXTRA_INPUTS()                   \
    DEFINE_INPUT(EXTRA_1, act_extra1, "Extra 1") \
    DEFINE_INPUT(EXTRA_2, act_extra2, "Extra 2") \
    DEFINE_INPUT(EXTRA_3, act_extra3, "Extra 3") \
    DEFINE_INPUT(EXTRA_4, act_extra4, "Extra 4") \
    DEFINE_INPUT(EXTRA_5, act_extra5, "Extra 5") \
    DEFINE_INPUT(EXTRA_6, act_extra6, "Extra 6") \
    DEFINE_INPUT(EXTRA_7, act_extra7, "Extra 7") \
    DEFINE_INPUT(EXTRA_8, act_extra8, "Extra 8") \
    DEFINE_INPUT(EXTRA_9, act_extra9, "Extra 9") \
    DEFINE_INPUT(EXTRA_0, act_extra0, "Extra 0")

#define DEFINE_N64_AXIS_INPUTS()                \
    DEFINE_INPUT(Y_AXIS_POS, act_up, "Up")      \
    DEFINE_INPUT(Y_AXIS_NEG, act_down, "Down")  \
    DEFINE_INPUT(X_AXIS_NEG, act_left, "Left")  \
    DEFINE_INPUT(X_AXIS_POS, act_right, "Right")

#define DEFINE_RECOMP_UI_INPUTS()                      \
    DEFINE_INPUT(TOGGLE_MENU, act_menu, "Toggle Menu") \
    DEFINE_INPUT(ACCEPT_MENU, act_accept, "Accept (Menu)") \
    DEFINE_INPUT(APPLY_MENU, act_reset, "Reset (Menu)")

#define DEFINE_ALL_INPUTS()    \
    DEFINE_N64_BUTTON_INPUTS() \
    DEFINE_DPAD_INPUTS()       \
    DEFINE_N64_AXIS_INPUTS()   \
    DEFINE_RECOMP_UI_INPUTS() \
    DEFINE_EXTRA_INPUTS()

// Enum containing every recomp input.
#define DEFINE_INPUT(name, value, readable) name,
    enum class GameInput {
        DEFINE_ALL_INPUTS()

            COUNT
    };
#undef DEFINE_INPUT

    struct InputField {
        uint32_t input_type;
        int32_t input_id;
        std::string to_string() const;
        auto operator<=>(const InputField& rhs) const = default;
    };

    enum class InputDevice { Controller, Keyboard, COUNT };

    // Bindings are read and changed here, src/ut/ui_bindings.cpp keeps them in the port's settings
    void start_scanning_input(InputDevice device);
    void stop_scanning_input();
    bool scanning_input();
    // while scanning: takes what was pressed, returns whether the event was used
    bool scan_event(const SDL_Event& event);
    void finish_scanning_input(InputField scanned_field);
    void cancel_scanning_input();
    int get_scanned_input_index();

    constexpr size_t bindings_per_input = 2;

    size_t get_num_inputs();
    const std::string& get_input_name(GameInput input);
    const std::string& get_input_enum_name(GameInput input);
    GameInput get_input_from_enum_name(const std::string& name);
    InputField get_input_binding(GameInput input, size_t binding_index, InputDevice device);
    void set_input_binding(GameInput input, size_t binding_index, InputDevice device, InputField value);
    void reset_input_bindings(InputDevice device);
    void reset_single_input_binding(InputDevice device, GameInput input);

    // what the player used last, for the prompts
    InputDevice get_last_input_device();
    void note_input_device(const SDL_Event& event);
} // namespace recomp
