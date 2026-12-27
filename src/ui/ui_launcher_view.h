#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <deque>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "RmlUi/Core.h"

#include "recomp_settings.h"
#include "recomp_ui.h"
#include "ui_assets.h"
#include "ui_easing.h"
#include "ui_menu_input.h"
#include "ui_noise.h"
#include "ui_overlay.h"
#include "ui_rml.h"

// Front end internals shared by its files: title effects, screen markup, actions and selection movement.
// ui_launcher.cpp has the public side, the events and the update.

namespace launcher_view {
    using recompui::to_dp;
    using recompui::prompt_rml;

    // without a ROM and with one
    enum class Screen { Title, Menu };

    // cover lift, and the max wait for the art
    constexpr float cover_lift_time = 0.8f;
    constexpr float cover_wait_max = 4.0f;
    constexpr float logo_box_dp = 860.0f;
    // logo shadow offset below it, and the shadow image padding per side, in logo pixels
    constexpr float logo_shadow_drop_dp = 5.0f;
    constexpr float logo_shadow_pad = 48.0f;

    enum class Move { Up, Down, Left, Right };

    // one pickable item on a screen, in build order
    struct Selectable {
        std::string action;
    };

    struct FrontEnd {
        Screen screen = Screen::Title;
        std::deque<std::string> actions;
        std::string markup;
        Rml::Element* screen_el = nullptr;
        Rml::Element* hints = nullptr;
        Rml::ElementDocument* doc = nullptr;
        std::string hints_markup;
        // single selection owned here instead of by the focus chain, so the pointer and buttons move the same thing
        int sel = 0;
        std::vector<Selectable> sels;
        std::vector<Rml::Element*> sel_els;
        std::deque<Move> moves;
        // a direction held on a pad or stick
        recompui::MenuRepeater repeater;
        bool layout_dirty = false;
        // the title effects (ui_launcher_fx.cpp), loaded on another thread
        std::atomic<bool> fx_ready{ false };
        bool fx_built = false;
        // black over everything each time it opens, lifted once the art is ready
        Rml::Element* cover = nullptr;
        float cover_start = -1.0f;
        // how much of the screen the cover still hides. Buttons wait for it, or they'd pick things nobody can see
        float cover_opacity = 1.0f;
        float logo_dp_per_px = 1.0f;
        int logo_px_w = 1;
        int logo_px_h = 1;
        std::chrono::steady_clock::time_point shown_time{};
    };

    struct Rect {
        float x, y, w, h;
    };

    extern FrontEnd fe;
    extern recompui::Layer* layer;
    extern std::thread art_thread;
    extern std::vector<Selectable> build_sels;

    // ui_launcher.cpp
    Rml::Element* add_image(Rml::Element* parent, const std::string& src);

    // The title effects: the logo with its glow, embers and leaves (ui_launcher_fx.cpp). Art loads on art_thread, which
    // sets fe.fx_ready; build_fx then runs once, and animate_fx every frame while the front end is up with t in seconds
    // since it came up.
    void load_logo_art();
    void build_fx();
    void animate_fx(float t);

    // ui_launcher_flame.cpp: the glow behind the logo and the embers, called from ui_launcher_fx.cpp. The art is
    // assets/frontend/core.png and ember.png.
    void load_flame_art();
    void build_flame();
    void animate_flame(float t, float fade);

    // ui_launcher_screens.cpp: screen text
    std::string hints_rml();
    std::string screen_rml();

    // ui_launcher_actions.cpp: what the choices do
    void do_action(const std::string& action);

    // ui_launcher_nav.cpp: selection movement
    int neighbor(Move move);
    void fix_selection();
    void update_selection();
    void update_hints();
} // namespace launcher_view
