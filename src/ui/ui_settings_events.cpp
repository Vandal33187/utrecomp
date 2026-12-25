#include "ui_settings_view.h"

// Mouse on the settings page.

namespace settings_view {

    // slider value from the mouse position on its bar
    void slider_to_mouse(View& view, Row& row, Rml::Event& event, bool sound) {
        Rml::Vector2f point{ event.GetParameter<float>("mouse_x", 0.0f), event.GetParameter<float>("mouse_y", 0.0f) };
        if (!row.bar->Project(point)) {
            return;
        }
        float dp = view.doc->GetContext()->GetDensityIndependentPixelRatio();
        float frac = std::clamp((point.x / dp - 3.0f) / (bar_w_dp - 6.0f), 0.0f, 1.0f);
        int value = row.min + static_cast<int>(std::lround(frac * (row.max - row.min)));
        if (value == row.get()) {
            return;
        }
        row.set(value);
        auto now = clock::now();
        if (sound && now - view.drag_sound > std::chrono::milliseconds(70)) {
            view.drag_sound = now;
            play(recompui::UiSound::Move);
        }
    }

    void end_drags() {
        for (auto& v : views) {
            v->drag_row = -1;
        }
    }

    void Listener::ProcessEvent(Rml::Event& event) {
        Rml::Element* el = event.GetCurrentElement();
        std::string type = event.GetType();
        if (type == "mouseup") {
            end_drags();
            return;
        }
        View* view = find_view(el->GetAttribute<int>("sview", -1));
        if (view == nullptr) {
            return;
        }
        std::string kind = el->GetAttribute<Rml::String>("skind", "");
        std::string act = el->GetAttribute<Rml::String>("act", "");

        if (kind == "close") {
            recompui::close_settings();
            return;
        }

        if (kind == "dim") {
            recompui::close_settings();
            return;
        }

        if (kind == "tab") {
            int index = el->GetAttribute<int>("scat", -1);
            if (type == "click" && !recompui::config::binding_active()) {
                switch_to(*view, index, true);
            }
            return;
        }

        if (kind == "pill") {
            if (type == "click" && !recompui::config::binding_active()) {
                if (act == "reset") {
                    handle(*view, recompui::SettingsAction::Reset);
                } else if (act == "confirm" && view->confirming_reset) {
                    handle(*view, recompui::SettingsAction::Accept);
                } else if (act == "cancel" && view->confirming_reset) {
                    handle(*view, recompui::SettingsAction::Back);
                }
            }
            return;
        }

        if (kind == "root") {
            // slider drags continue while the pointer leaves the bar
            if (type == "mousemove" && view->drag_row >= 0) {
                if ((SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_LMASK) == 0) {
                    view->drag_row = -1;
                } else {
                    Category& cat = cur(*view);
                    if (view->drag_row < static_cast<int>(cat.rows.size()) &&
                        cat.rows[view->drag_row].kind == Kind::Slider) {
                        slider_to_mouse(*view, cat.rows[view->drag_row], event, true);
                    }
                }
            }
            return;
        }

        if (recompui::config::binding_active()) {
            return;
        }
        int cat_index = el->GetAttribute<int>("scat", -1);
        int row_index = el->GetAttribute<int>("srow", -1);

        if (kind == "viewport") {
            // wheel scrolls the list
            if (type == "mousescroll") {
                float wheel = event.GetParameter<float>("wheel_delta_y", 0.0f);
                Category& cat = cur(*view);
                float max_scroll = std::max(0.0f, cat.visible_count * row_dp - rows_dp);
                cat.scroll_target =
                    std::clamp(cat.scroll_target + std::clamp(wheel, -3.0f, 3.0f) * row_dp, 0.0f, max_scroll);
            }
            return;
        }

        if (cat_index != view->active || row_index < 0) {
            return;
        }
        Category& cat = cur(*view);
        if (row_index >= static_cast<int>(cat.rows.size())) {
            return;
        }
        Row& row = cat.rows[row_index];

        if (type == "mousescroll") {
            // over a slider bar the wheel changes the value, anywhere else it scrolls the list
            float wheel = event.GetParameter<float>("wheel_delta_y", 0.0f);
            if (act == "bar" && row.kind == Kind::Slider) {
                select(*view, row_index, true);
                end_slider_hold(*view);
                change_slider(*view, row, wheel < 0.0f ? 1 : -1);
                event.StopPropagation();
            } else {
                float max_scroll = std::max(0.0f, cat.visible_count * row_dp - rows_dp);
                cat.scroll_target =
                    std::clamp(cat.scroll_target + std::clamp(wheel, -3.0f, 3.0f) * row_dp, 0.0f, max_scroll);
                // the list's own handler is next and would scroll again
                event.StopPropagation();
            }
            return;
        }

        if (type == "mousemove" && view->drag_row >= 0) {
            return;
        }
        select(*view, row_index, true);
        if (cat.selected != row_index) {
            return;
        }

        if (type == "mousemove") {
            // over a binding's boxes the highlight follows the pointer box to box
            if (row.kind == Kind::Binding && act.rfind("slot", 0) == 0) {
                int slot = act.back() - '0';
                if (slot != cat.slot) {
                    cat.slot = slot;
                }
            }
            return;
        }

        end_slider_hold(*view);
        if (type == "mousedown") {
            if (act == "bar" && row.kind == Kind::Slider && event.GetParameter<int>("button", 0) == 0) {
                view->drag_row = row_index;
                slider_to_mouse(*view, row, event, true);
            }
            return;
        }

        // a click on whatever part of the row was under it. The parts handle their own, the row mustn't act again
        if (!act.empty()) {
            event.StopPropagation();
        }
        if (act == "prev" || act == "next") {
            handle(*view, act == "prev" ? recompui::SettingsAction::Left : recompui::SettingsAction::Right);
            return;
        }
        if (act == "bar") {
            return;
        }
        if (act.rfind("opt", 0) == 0 && row.kind == Kind::Choice) {
            int option = act.back() - '0';
            if (option != clamp_option(row, row.get()) && (!row.option_ok || row.option_ok(option))) {
                row.set(option);
                play(recompui::UiSound::Accept);
            }
            return;
        }
        if (act.rfind("slot", 0) == 0 && row.kind == Kind::Binding) {
            int slot = act.back() - '0';
            if (slot == 2 && row.shown[2].empty()) {
                return;
            }
            cat.slot = slot;
            handle(*view, recompui::SettingsAction::Accept);
            return;
        }
        if (row.kind != Kind::Binding) {
            handle(*view, recompui::SettingsAction::Accept);
        }
    }

    View& add_view() {
        views.push_back(std::make_unique<View>());
        views.back()->id = static_cast<int>(views.size());
        return *views.back();
    }

    bool building_overlay = false;

    View* overlay_view = nullptr;
} // namespace settings_view
