#include "recomp_settings.h"
#include "recomp_ui.h"
#include "ui_booklet.h"
#include "ui_components.h"
#include "ui_launcher.h"
#include "ui_overlay.h"

namespace {
    using recompui::Component;

    constexpr Component list[] = {
        { recompui::init_dialog, recompui::update_dialog, recompui::dialog_event },
        { recompui::init_booklet, recompui::update_booklet, recompui::booklet_event },
        { recompui::init_overlay, recompui::update_overlay, recompui::overlay_event },
        { recompui::init_launcher, recompui::update_launcher, recompui::launcher_event },
        { recompui::init_toast, recompui::update_toast, nullptr },
    };
} // namespace

std::span<const recompui::Component> recompui::components() {
    return list;
}
