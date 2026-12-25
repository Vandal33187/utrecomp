#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <string>
#include <vector>

#include "recomp_input.h"
#include "recomp_ui.h"

#include "RmlUi/Core.h"

#include "ui_easing.h"

// Shared by the textbox parts: page text, box background, and the item, marker and notes around it.

namespace textbox_view {
    using clock = std::chrono::steady_clock;

    // font em in N64 pixels, a 16px glyph cell drawn at 80% with a 14 unit em
    constexpr float n64_em = 16.0f * 0.8f * 14.0f / 16.0f;
    constexpr float open_time = 0.18f;
    constexpr float close_time = 0.11f;
    constexpr float item_dp = 104.0f;
    constexpr float item_gap_dp = 24.0f;
    // inside the padding
    constexpr float box_dp = 960.0f;
    // left and right together
    constexpr float box_padding_dp = 168.0f;
    constexpr float text_dp = 780.0f;
    constexpr float choice_gap_dp = 14.0f;
    constexpr float side_margin_dp = 16.0f;
    // box interior without padding
    // text line-height in textbox.rml
    constexpr float text_line_dp = 42.0f;
    constexpr float box_min_dp = 140.0f;
    constexpr float resize_time = 0.05f;
    constexpr float note_line_dp = 16.0f;
    // staff margins
    constexpr float staff_margin_dp = 38.0f;
    constexpr float note_time = 0.14f;
    // notes fall off the staff after a wrong song, speeding up
    constexpr float note_drop_time = 0.4f;
    constexpr float note_drop_dp = 260.0f;
    constexpr uint32_t ocarina_box = 3;
    constexpr float bottom_dp = 48.0f;
    // above the letterbox, where a bottom box would otherwise disappear into it
    constexpr float above_bars_dp = 20.0f;

    struct Box {
        recompui::Layer* layer = nullptr;
        Rml::ElementDocument* doc = nullptr;
        Rml::Element* row = nullptr;
        Rml::Element* group = nullptr;
        Rml::Element* box = nullptr;
        Rml::Element* item = nullptr;
        Rml::Element* text = nullptr;
        Rml::Element* marker = nullptr;
        Rml::Element* choices = nullptr;
        Rml::Element* staff = nullptr;
        struct Note {
            Rml::Element* el = nullptr;
            uint32_t button = 0xF;
            // a note of the song to play back, not one played yet
            bool ghost = false;
            std::string glyph;
            float shown = 0.0f;
        } notes[8];
        // note fall time
        float staff_drop = 0.0f;
        std::string choices_rml;
        float choices_open = 0.0f;
        // how much of the box they take, with the gap before them
        float choices_width = 0.0f;

        recompui::TextboxState state;
        std::string text_rml;
        float text_alpha = 0.0f;
        bool was_shown = false;
        // drawn typing progress, the game advances it once per tick and this follows smoothly
        float shown_pos = 0.0f;
        uint32_t pos_target = 0;
        // start of each centered line in px, measured with the whole page shown. -1 where the line wraps
        std::vector<float> line_offsets;
        uint32_t position = uint32_t(-1);
        uint32_t marker_icon = uint32_t(-1);
        double marker_start = 0.0;
        float open = 0.0f;
        // px, -1 until measured for the first page
        float box_height = -1.0f;
        std::vector<uint8_t> width_page;
        uint32_t width_box_type = uint32_t(-1);
        uint32_t width_item_size = 0;
        clock::time_point last_update{};

        std::vector<std::pair<std::string, int>> stale_images;

        std::vector<char> item_pixels;
        int item_count = 0;
        uint32_t item_id = ~0u;
        std::string item_name;
    };

    extern Box tb;

    // the game's TEXTBOX_TYPE_NONE_BOTTOM and TEXTBOX_TYPE_NONE_NO_SHADOW
    inline bool is_subtitle(uint32_t box_type) {
        return box_type == 4 || box_type == 5;
    }

    // text
    std::string build_text(const recompui::TextboxState& s, std::string& choices_out,
                           const std::vector<float>& offsets);

    // drops an image a few frames on, once nothing draws with it
    void retire_image(std::string& name);

    // item, marker and notes
    void update_item();
    void update_marker(double seconds, float fade);
    void update_notes(float delta, float fade);
} // namespace textbox_view
