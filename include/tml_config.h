#pragma once

#include <filesystem>
#include <string_view>
#include "ultramodern/config.hpp"
#include "recomp_input.h"
#include "game_info.h"

namespace tml {
    constexpr std::u8string_view program_id = game::program_id;
    constexpr std::string_view program_name = game::program_name;

    // TODO: Move loading configs to the runtime once we have a way to allow per-project customization.
    void load_config();
    void save_config();

    void reset_input_bindings();
    void reset_cont_input_bindings();
    void reset_kb_input_bindings();
    void reset_single_input_binding(recomp::InputDevice device, recomp::GameInput input);
    void reset_game_options();
    void reset_input_options();
    ultramodern::renderer::GraphicsConfig default_graphics_config();

    std::filesystem::path get_app_folder_path();

    enum class AutosaveMode { On, Off, OptionCount };

    NLOHMANN_JSON_SERIALIZE_ENUM(tml::AutosaveMode,
                                 { { tml::AutosaveMode::On, "On" }, { tml::AutosaveMode::Off, "Off" } });

    enum class TargetingMode { Switch, Hold, OptionCount };

    NLOHMANN_JSON_SERIALIZE_ENUM(tml::TargetingMode,
                                 { { tml::TargetingMode::Switch, "Switch" }, { tml::TargetingMode::Hold, "Hold" } });

    TargetingMode get_targeting_mode();
    void set_targeting_mode(TargetingMode mode);

    enum class CameraInvertMode { InvertNone, InvertX, InvertY, InvertBoth, OptionCount };

    NLOHMANN_JSON_SERIALIZE_ENUM(tml::CameraInvertMode, { { tml::CameraInvertMode::InvertNone, "InvertNone" },
                                                          { tml::CameraInvertMode::InvertX, "InvertX" },
                                                          { tml::CameraInvertMode::InvertY, "InvertY" },
                                                          { tml::CameraInvertMode::InvertBoth, "InvertBoth" } });

    CameraInvertMode get_analog_camera_invert_mode();
    void set_analog_camera_invert_mode(CameraInvertMode mode);

    AutosaveMode get_autosave_mode();
    void set_autosave_mode(AutosaveMode mode);

    void open_quit_game_prompt();
}; // namespace tml
