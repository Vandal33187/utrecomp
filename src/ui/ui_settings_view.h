#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <future>
#include <memory>
#include <string>
#include <vector>
#include "recomp_ui.h"
#include "recomp_input.h"
#include "recomp_settings.h"
#include "tml_config.h"
#include "tml_sound.h"
#include "tml_support.h"
#include "ultramodern/config.hpp"
#include "ultramodern/ultramodern.hpp"
#include "RmlUi/Core.h"
#include "ui_config.h"
#include "ui_assets.h"
#include "ui_menu_input.h"
#include "ui_runes.h"
#include "ui_pause_art.h"
#include "ui_easing.h"
#include "ui_rml.h"

// Settings screen internals shared by its files: rows, page building, key handling, per-frame drawing and the mouse.
// ui_settings.cpp has the public side and the overlay.

namespace settings_view {
    using recompui::to_dp;
    using recompui::prompt_rml;
    using recompui::rml_escape;
    using recompui::rml_text;

    using clock = std::chrono::steady_clock;
    namespace gfx = ultramodern::renderer;

    constexpr float row_dp = 44.0f;
    constexpr float tabs_dp = 56.0f;
    constexpr float rows_top_dp = 64.0f;
    constexpr int rows_visible = 7;
    constexpr float rows_dp = rows_visible * row_dp;
    constexpr float foot_top_dp = rows_top_dp + rows_dp;
    constexpr float side_dp = 28.0f;
    constexpr float tab_w_dp = 190.0f;
    constexpr float out_time = 0.07f;
    constexpr float in_time = 0.11f;
    constexpr float cursor_tau = 0.035f;
    constexpr float scroll_tau = 0.05f;
    constexpr float choice_w_dp = 250.0f;
    constexpr float arrow_w_dp = 44.0f;
    constexpr float bar_w_dp = 260.0f;
    constexpr float value_w_dp = 72.0f;
    constexpr float chip_w_dp = 150.0f;
    constexpr float clear_w_dp = 34.0f;
    constexpr float pill_w_dp = 150.0f;
    constexpr int slots_per_binding = 3;

    enum class Kind {
        Choice,
        Slider,
        Binding,
        Header,
    };

    struct Row {
        Kind kind = Kind::Choice;
        // visible fraction of the row while it scrolls out of the list, -1 until set
        float cull = -1.0f;
        std::string label;
        std::vector<std::string> options;
        std::function<int()> get;
        std::function<void(int)> set;
        std::function<bool(int)> option_ok;
        int min = 0;
        int max = 100;
        int step = 1;
        std::string unit;
        std::function<bool()> visible;
        std::function<bool()> enabled;
        // options laid out as side by side buttons instead of arrow cycling
        bool pills = false;
        recomp::GameInput input{};

        Rml::Element* root = nullptr;
        Rml::Element* label_el = nullptr;
        Rml::Element* value = nullptr;
        Rml::Element* arrow_left = nullptr;
        Rml::Element* arrow_right = nullptr;
        Rml::Element* tri_left = nullptr;
        Rml::Element* tri_right = nullptr;
        Rml::Element* bar = nullptr;
        Rml::Element* fill = nullptr;
        Rml::Element* slots[slots_per_binding] = {};
        Rml::Element* pill_els[2] = {};
        std::string shown[slots_per_binding];
        std::string shown_pill[2];
        std::string tri_shown[2];
        float shown_fill = -1.0f;
        int shown_state = -1;
    };

    struct Category {
        std::string name;
        std::vector<Row> rows;
        std::function<void()> reset;
        Rml::Element* page = nullptr;
        Rml::Element* tab = nullptr;
        Rml::Element* content = nullptr;
        int selected = 0;
        int slot = 0;
        float scroll = 0.0f;
        float scroll_target = 0.0f;
        int visible_count = 0;
        int signature = -1;
        float applied_scroll = -1.0f;
    };

    struct View {
        float tabs_left = 0.0f;
        int id = 0;
        Rml::ElementDocument* doc = nullptr;
        Rml::Element* root = nullptr;
        Rml::Element* info = nullptr;
        Rml::Element* pill_a = nullptr;
        Rml::Element* pill_b = nullptr;
        Rml::Element* scroll_bar = nullptr;
        Rml::Element* underline = nullptr;
        Rml::Element* cursor = nullptr;
        Rml::Element* slot_cursor = nullptr;
        std::vector<Category> cats;
        // page the keys act on and the page on screen, which differ while one fades out and the next in
        int active = 0;
        int shown = 0;
        float alpha = 1.0f;
        // the opacity the host gives the whole view. RmlUi opacity doesn't stack, an element setting its own replaces
        // its parent's, so each one here that sets one multiplies this in
        float outer = 1.0f;
        std::string page_opacity;
        std::string underline_opacity;
        std::string scroll_opacity;
        float width = 1000.0f;
        float height = 420.0f;
        float cursor_y = 0.0f;
        float cursor_alpha = 0.0f;
        float slot_x = 0.0f;
        float slot_w = 0.0f;
        float underline_x = -1.0f;
        bool cursor_placed = false;
        bool confirming_reset = false;
        // a slider held one way: which, when its steps started and the last one, which way and how many
        const Row* slider_row = nullptr;
        clock::time_point slider_held{};
        clock::time_point slider_last{};
        int slider_dir = 0;
        int slider_steps = 0;
        int drag_row = -1;
        clock::time_point drag_sound{};
        std::string info_shown;
        std::string pills_shown;
        clock::time_point last{};
        bool entered = false;
    };

    class Listener : public Rml::EventListener {
    public:
        void ProcessEvent(Rml::Event& event) override;
    };

    extern std::vector<std::unique_ptr<View>> views;
    extern View* hosted;
    extern Listener listener;
    extern bool building_overlay;
    extern View* overlay_view;

    template <typename T> int index_of(T value) {
        return static_cast<int>(value);
    }

    // ui_settings_rows.cpp: the settings
    Row choice(const char* label, std::vector<std::string> options, std::function<int()> get,
               std::function<void(int)> set);
    Row slider(const char* label, int min, int max, int step, const char* unit, std::function<int()> get,
               std::function<void(int)> set);
    Row header(const char* label);
    Row toggle(const char* label, std::function<bool()> get, std::function<void(bool)> set);
    void add_game_rows(Category& cat);
    bool binding_device_is_controller();
    void add_control_rows(Category& cat);
    void add_sound_rows(Category& cat);
    bool row_visible(const Row& row);
    bool row_enabled(const Row& row);
    int clamp_option(const Row& row, int index);
    int step_option(const Row& row, int from, int dir, bool wrap);
    std::string binding_text(const Row& row, int slot, bool& glyph);
    std::string binding_name(recomp::GameInput input);
    bool binding_is_menu_input(const Row& row);

    // ui_settings_build.cpp: building the page
    Rml::Element* make(Rml::ElementDocument* doc, Rml::Element* parent, const char* classes, const std::string& style,
                       const std::string& text = "");
    std::string abs_style(float left, float top, float width, float height);
    View* find_view(int id);
    void tag(Rml::Element* el, const View& view, const char* kind, int cat = -1, int row = -1,
             const std::string& act = "");
    Rml::Element* make_arrow(View& view, Rml::Element* parent, int cat, int row, float left, bool right,
                             Rml::Element*& triangle);
    void build_row(View& view, Category& cat, int cat_index, int row_index, Row& row);
    void build_view(View& view, Rml::Element* parent, float width, float height);

    // ui_settings_state.cpp: key handling
    Category& cur(View& view);
    Category& vis(View& view);
    int visible_signature(const Category& cat);
    void cull_rows(Category& cat);
    void relayout(Category& cat);
    int visible_index(const Category& cat, int row);
    bool selectable(const Row& row);
    void play(recompui::UiSound sound);
    void reveal_selection(Category& cat);
    void select(View& view, int index, bool sound);
    void settle_selection(View& view);
    void move(View& view, int dir);
    void switch_to(View& view, int index, bool sound);
    void switch_category(View& view, int dir);
    void change_choice(View& view, Row& row, int dir, bool wrap);
    void change_slider(View& view, Row& row, int dir);
    // the next slider step starts over at the smallest
    void end_slider_hold(View& view);
    void clear_binding(Row& row);
    bool handle(View& view, recompui::SettingsAction act);

    // ui_settings_draw.cpp: per-frame drawing
    void update_text(View& view);
    void update_rows(View& view, float dt);
    void update_cursor(View& view, float dt);
    void update_view(View& view, float dt, float outer);
    void enter_view(View& view);
    void leave_view(View& view);

    // ui_settings_events.cpp: mouse
    void slider_to_mouse(View& view, Row& row, Rml::Event& event, bool sound);
    void end_drags();
    View& add_view();
} // namespace settings_view
