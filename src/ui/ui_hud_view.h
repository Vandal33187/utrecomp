#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>
#include <vector>

#include "game_info.h"
#include "recomp_input.h"
#include "recomp_ui.h"

#include "RmlUi/Core.h"

#include "ui_easing.h"

// Shared by the HUD parts: hearts and counters, targeting prompts and C buttons. Each part keeps its own animation
// state, this is what init fills in and the parts read.

namespace hud_view {
    using clock = std::chrono::steady_clock;

    constexpr int max_hearts = 20;
    constexpr float heart_dp = 36.0f;
    // sizes in assets/hud, the closest to the on-screen size gets used
    constexpr int heart_sizes[] = { 16, 20, 24, 28, 32, 40, 48, 56, 64, 80, 96, 112, 128 };
    // targeting pieces are bigger
    constexpr int target_sizes[] = { 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256 };
    constexpr int hearts_per_row = 10;
    // the heart fills about 31dp of its 36dp box, this leaves a small gap so the rims don't overlap
    constexpr float heart_step_dp = 35.0f;
    // beating heart at full size, the others at 0.68
    constexpr float beat_scale = 1.0f / 0.68f;

    // a hitch (loading, dragging the window) shouldn't play a whole animation in one frame
    constexpr float delta_max = 0.1f;
    constexpr float heart_lose_pop = 0.15f;
    constexpr float heart_lose_time = 0.2f;
    constexpr float heart_heal_pop = 0.08f;
    constexpr float heart_heal_time = 0.16f;
    // hearts filled by one heal pop one after another
    constexpr float heart_heal_stagger = 0.04f;
    constexpr float heart_appear_time = 0.25f;
    constexpr float heart_scale_tau = 0.08f;
    // the game heals in its own tick steps, this spreads them over frames
    constexpr float heal_tau = 0.05f;
    // counter speed for big differences, and the minimum speed
    constexpr float counter_time = 0.35f;
    constexpr float counter_min_speed = 40.0f;
    constexpr float counter_pop = 0.12f;
    constexpr float counter_pop_time = 0.1f;
    constexpr float counter_tint_time = 0.3f;
    constexpr float item_swap_time = 0.1f;
    constexpr float ammo_pop_time = 0.1f;
    constexpr float label_swap_time = 0.09f;
    constexpr float action_out_rate = 18.0f;
    constexpr float pi = 3.14159265f;
    // one heartbeat, the game's also takes a second
    constexpr double beat_period = 1.0;

    // how fast prompts catch up to what they follow, in seconds, so they glide instead of jittering
    inline constexpr float action_follow_time = 0.09f;
    inline constexpr float hearts_top_dp = 30.0f;
    inline constexpr float rupee_dp = game::hud_rupee_dp;
    inline constexpr float key_dp = 32.0f;
    inline constexpr float digit_image_dp = 52.0f;
    inline constexpr float digit_height_dp = 44.0f;

    struct Sample {
        recompui::HudState state;
        clock::time_point time{};
    };

    // counts toward the game's number, pops on change and tints briefly
    struct Counter {
        float shown = -1.0f;
        int value = -1;
        float pop_age = 1e9f;
        float tint_age = 1e9f;
        int tint_dir = 0;
        bool popping = false;
        bool tinting = false;
        // resting digit state: 0 normal, 1 full, 2 empty
        int state = 0;
    };

    // a targeting piece: glow in the game's color with a pale core over it
    struct Glowing {
        Rml::Element* glow = nullptr;
        Rml::Element* core = nullptr;
        std::string src;
        uint32_t color = 0xFFFFFFFF;
    };

    struct Slot {
        Rml::Element* disc = nullptr;
        Rml::Element* item = nullptr;
        Rml::Element* bind = nullptr;
        Rml::Element* ammo = nullptr;
        std::string src;
        std::string glyph;
        std::string ammo_rml;
        // 0 normal, 1 full, 2 empty
        int ammo_state = 0;
        std::vector<char> pixels;
        float swap_age = 1e9f;
        float ammo_age = 1e9f;
        bool swapping = false;
        bool ammo_popping = false;
    };

    // everything one HUD frame works from
    struct Frame {
        const Sample& prev;
        const Sample& next;
        clock::time_point now;
        // blend between the previous and latest sample
        float t;
        float dt;
        float dp;
        float heart_px;
        Rml::Vector2i dims;
        // eased amounts for this frame's length
        float step;
        float follow;
        // heart alpha, shared by the target prompt
        float alpha;
        // heartbeat pulse 0 to 1 and back, on the UI's own clock
        float beat;

        const recompui::HudState& s() const { return next.state; }
        float lerp(float a, float b) const { return a + (b - a) * t; }
        // the game's projection is 4:3, widescreen just shows more on the sides
        float screen_x(float x) const { return dims.x * 0.5f + x * dims.y * (4.0f / 3.0f) * 0.5f; }
        float screen_y(float y) const { return dims.y * 0.5f - y * dims.y * 0.5f; }
    };

    // elements, looked up when the document is created
    extern Rml::Element* hearts[max_hearts];
    extern Rml::Element* rupees;
    extern Rml::Element* rupee_icon;
    extern Rml::Element* rupee_count;
    extern Rml::Element* keys;
    extern Rml::Element* boss_key_icon;
    extern Rml::Element* key_icon;
    extern Rml::Element* key_count;
    extern Rml::Element* action;
    extern Rml::Element* action_button;
    extern Rml::Element* action_label;
    extern Rml::Element* reticle;
    extern Rml::Element* reticle_arrows[4];
    extern Glowing reticle_art[4];
    extern Rml::Element* attention;
    extern Glowing attention_art;
    extern Rml::Element* target;
    extern Rml::Element* target_button;
    extern Rml::Element* target_label;
    extern Slot c_slots[3];
    extern Rml::Element* c_slot_elements[3];
    extern Rml::Element* minimap;

    // which images there are, checked in init
    extern float digit_aspect[10];
    extern int digit_size;

    // false until the first frame after the HUD comes back, which shows the current state without animating
    extern bool hud_ready;

    // 0 at rest, up and back down once over its duration
    inline float pop_curve(float age, float time) {
        return age >= time ? 0.0f : std::sin(pi * age / time);
    }

    int heart_size(float px);
    int target_size(float px);
    std::string digits_rml(const char* digits, float height_dp = digit_image_dp);
    void step_counter(Counter& counter, float target, float dt);
    // sets new digits, which start unpainted
    void set_digits(Rml::Element* element, const std::string& rml);
    // resting digit color for a state: white, green when full, gray when empty
    const char* count_color(int state);
    // paints each digit, skipped if already that color
    void paint_digits(Rml::Element* element, const char* color);
    void update_counter_fx(Rml::Element* element, Counter& counter, float dt);

    // the parts, one frame at a time
    void update_hearts(const Frame& f);
    void update_counters(const Frame& f);
    void update_targeting(const Frame& f);
    void update_c_buttons(const Frame& f);
    void init_minimap(Rml::ElementDocument* doc);
    void update_minimap(const Frame& f);
    void init_shop(Rml::ElementDocument* doc);
    void update_shop(const Frame& f);
    // back to showing the current state
    void reset_hearts();
    void reset_counters();
    void reset_minimap();
} // namespace hud_view
