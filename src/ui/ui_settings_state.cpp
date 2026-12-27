#include "ui_settings_view.h"

// Key handling on the settings page.

namespace settings_view {
    std::vector<std::unique_ptr<View>> views;
    View* hosted = nullptr;

    Category& cur(View& view) {
        return view.cats[view.active];
    }

    Category& vis(View& view) {
        return view.cats[view.shown];
    }

    int visible_signature(const Category& cat) {
        int sig = 0;
        for (size_t i = 0; i < cat.rows.size(); i++) {
            if (row_visible(cat.rows[i])) {
                sig |= 1 << (i % 30);
            }
        }
        return sig;
    }

    // the renderer can't clip inside a transformed parent, so rows leaving the list fade out instead
    void cull_rows(Category& cat) {
        int index = 0;
        for (Row& row : cat.rows) {
            if (!row_visible(row)) {
                continue;
            }
            float y = index * row_dp - cat.scroll;
            index++;
            float outside = std::max(std::max(-y, y + row_dp - rows_dp), 0.0f);
            float alpha = std::clamp(1.0f - outside / (row_dp * 0.5f), 0.0f, 1.0f);
            if (alpha != row.cull) {
                row.cull = alpha;
                row.root->SetProperty("opacity", std::to_string(alpha));
                row.root->SetProperty("visibility", alpha > 0.0f ? "visible" : "hidden");
                // a row still sliding under the tabs must not take their clicks
                row.root->SetProperty("pointer-events", alpha >= 1.0f ? "auto" : "none");
            }
        }
    }

    void relayout(Category& cat) {
        int index = 0;
        for (Row& row : cat.rows) {
            bool visible = row_visible(row);
            if (visible) {
                row.root->SetProperty("top", to_dp(index * row_dp));
                index++;
            }
            row.root->SetProperty("display", visible ? "block" : "none");
        }
        cat.visible_count = index;
        cat.signature = visible_signature(cat);
        cat.applied_scroll = -1.0f;
        cat.content->SetProperty("height", to_dp(std::max(index * row_dp, rows_dp)));
    }

    // row index among the visible ones
    int visible_index(const Category& cat, int row) {
        int index = 0;
        for (int i = 0; i < row; i++) {
            if (row_visible(cat.rows[i])) {
                index++;
            }
        }
        return index;
    }

    bool selectable(const Row& row) {
        return row.kind != Kind::Header && row_visible(row) && row_enabled(row);
    }

    void play(recompui::UiSound sound) {
        recompui::play_ui_sound(sound);
    }

    void reveal_selection(Category& cat) {
        Row& row = cat.rows[cat.selected];
        if (!row_visible(row)) {
            return;
        }
        float y = visible_index(cat, cat.selected) * row_dp;
        float max_scroll = std::max(0.0f, cat.visible_count * row_dp - rows_dp);
        float target = cat.scroll_target;
        if (y < target) {
            target = y;
        } else if (y + row_dp > target + rows_dp) {
            target = y + row_dp - rows_dp;
        }
        cat.scroll_target = std::clamp(target, 0.0f, max_scroll);
        // a header sits above its first row, keep it in view when that row is at the top
        if (cat.selected > 0 && cat.rows[cat.selected - 1].kind == Kind::Header &&
            row_visible(cat.rows[cat.selected - 1]) && y - row_dp < cat.scroll_target) {
            cat.scroll_target = std::clamp(y - row_dp, 0.0f, max_scroll);
        }
    }

    void select(View& view, int index, bool sound) {
        Category& cat = cur(view);
        if (index == cat.selected || index < 0 || index >= static_cast<int>(cat.rows.size()) ||
            !selectable(cat.rows[index])) {
            return;
        }
        cat.selected = index;
        cat.slot = std::min(cat.slot, cat.rows[index].kind == Kind::Binding ? slots_per_binding - 1 : 0);
        view.confirming_reset = false;
        reveal_selection(cat);
        if (sound) {
            play(recompui::UiSound::Move);
        }
    }

    void settle_selection(View& view) {
        Category& cat = cur(view);
        if (cat.selected >= 0 && cat.selected < static_cast<int>(cat.rows.size()) &&
            selectable(cat.rows[cat.selected])) {
            return;
        }
        for (size_t i = 0; i < cat.rows.size(); i++) {
            if (selectable(cat.rows[i])) {
                cat.selected = static_cast<int>(i);
                reveal_selection(cat);
                return;
            }
        }
    }

    void move(View& view, int dir) {
        Category& cat = cur(view);
        int count = static_cast<int>(cat.rows.size());
        int i = cat.selected;
        for (int n = 0; n < count; n++) {
            i = (i + dir + count) % count;
            if (selectable(cat.rows[i])) {
                select(view, i, true);
                return;
            }
        }
    }

    // keys and clicks switch at once, the visible page catches up in update_view
    void switch_to(View& view, int index, bool sound) {
        int count = static_cast<int>(view.cats.size());
        index = std::clamp(index, 0, count - 1);
        if (index == view.active) {
            return;
        }
        view.active = index;
        view.confirming_reset = false;
        view.drag_row = -1;
        relayout(cur(view));
        settle_selection(view);
        reveal_selection(cur(view));
        if (sound) {
            play(recompui::UiSound::Page);
        }
    }

    void switch_category(View& view, int dir) {
        int count = static_cast<int>(view.cats.size());
        switch_to(view, (view.active + dir + count) % count, true);
    }

    void change_choice(View& view, Row& row, int dir, bool wrap) {
        int cur_index = clamp_option(row, row.get());
        int next = step_option(row, cur_index, dir, wrap);
        if (next == cur_index) {
            if (!wrap) {
                play(recompui::UiSound::Error);
            }
            return;
        }
        row.set(next);
        play(recompui::UiSound::Accept);
        (void)view;
    }

    void end_slider_hold(View& view) {
        view.slider_last = {};
    }

    // A step soon after the last one the same way is the same hold, whoever repeats it (the pad, the OS, the pause
    // menu), and the longer the hold the bigger the steps.
    void change_slider(View& view, Row& row, int dir) {
        auto now = clock::now();
        bool held = &row == view.slider_row && dir == view.slider_dir &&
                    now - view.slider_last < std::chrono::milliseconds(400);
        if (!held) {
            view.slider_held = now;
            view.slider_steps = 0;
        }
        view.slider_row = &row;
        view.slider_last = now;
        view.slider_dir = dir;

        float seconds = std::chrono::duration<float>(now - view.slider_held).count();
        int step = row.step * (seconds > 1.5f ? 5 : seconds > 0.8f ? 2 : 1);
        int value = row.get();
        int next = std::clamp(value + dir * step, row.min, row.max);
        if (next == value) {
            return;
        }
        row.set(next);
        // one tick per step is too much sound while held
        if (view.slider_steps++ % 4 == 0) {
            play(recompui::UiSound::Move);
        }
    }

    void clear_binding(Row& row) {
        recomp::InputDevice device = recompui::config::binding_device();
        if (binding_is_menu_input(row)) {
            recomp::reset_single_input_binding(device, row.input);
        } else {
            for (size_t i = 0; i < recomp::bindings_per_input; i++) {
                recomp::set_input_binding(row.input, i, device, recomp::InputField{});
            }
        }
    }

    bool handle(View& view, recompui::SettingsAction act) {
        using A = recompui::SettingsAction;
        Category& cat = cur(view);
        Row& row = cat.rows[cat.selected];

        if (recompui::config::binding_active()) {
            if (act == A::Back) {
                recomp::cancel_scanning_input();
            }
            return true;
        }

        if (view.confirming_reset) {
            view.confirming_reset = false;
            if (act == A::Accept && cat.reset) {
                cat.reset();
                relayout(cat);
                play(recompui::UiSound::Accept);
            } else {
                play(recompui::UiSound::Back);
            }
            return act == A::Accept || act == A::Back || act == A::Reset;
        }

        switch (act) {
            case A::Up: move(view, -1); return true;
            case A::Down: move(view, 1); return true;
            case A::Left:
            case A::Right: {
                int dir = act == A::Left ? -1 : 1;
                if (row.kind == Kind::Choice) {
                    change_choice(view, row, dir, true);
                } else if (row.kind == Kind::Slider) {
                    change_slider(view, row, dir);
                } else if (row.kind == Kind::Binding) {
                    int slot = std::clamp(cat.slot + dir, 0, slots_per_binding - 1);
                    if (slot != cat.slot) {
                        cat.slot = slot;
                        play(recompui::UiSound::Move);
                    }
                }
                return true;
            }
            case A::Accept:
                if (row.kind == Kind::Choice) {
                    change_choice(view, row, 1, true);
                } else if (row.kind == Kind::Binding) {
                    if (cat.slot < 2) {
                        play(recompui::UiSound::Accept);
                        recompui::config::begin_binding(row.input, cat.slot);
                    } else {
                        clear_binding(row);
                        play(recompui::UiSound::Accept);
                    }
                }
                return true;
            case A::Back: return false;
            case A::PrevTab:
                // in the pause menu the first category hands off to the page before settings, the overlay wraps
                if (view.active == 0 && &view == hosted) {
                    return false;
                }
                switch_category(view, -1);
                return true;
            case A::NextTab: switch_category(view, 1); return true;
            case A::Reset:
                if (cat.reset) {
                    view.confirming_reset = true;
                    play(recompui::UiSound::Move);
                }
                return true;
        }
        return false;
    }
} // namespace settings_view
