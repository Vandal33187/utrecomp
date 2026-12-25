#include "recomp_pause.h"
#include "recomp_settings.h"
#include "recomp_ui.h"
#include "ui_components.h"

namespace {
    using recompui::Component;

    // the launcher also sets up the file select
    constexpr Component list[] = {
        { recompui::init_dialog, recompui::update_dialog, recompui::dialog_event },
        { recompui::init_settings, recompui::update_settings_overlay, recompui::settings_overlay_event },
        { recompui::init_letterbox, recompui::update_letterbox, nullptr },
        { recompui::init_title_card, recompui::update_title_card, nullptr },
        { recompui::init_credits, recompui::update_credits, nullptr },
        { recompui::init_ending, recompui::update_ending, nullptr },
        { recompui::init_frontend, recompui::update_frontend, recompui::frontend_event },
        { recompui::init_hud, recompui::update_hud, nullptr },
        { recompui::init_pause, recompui::update_pause, recompui::pause_event },
        { recompui::init_toast, recompui::update_toast, nullptr },
        { recompui::init_textbox, recompui::update_textbox, nullptr },
    };
} // namespace

std::span<const recompui::Component> recompui::components() {
    return list;
}
