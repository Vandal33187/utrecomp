#include <cctype>
#include <cmath>
#include <string>

#include "ui_pause_art.h"
#include "ui_rml.h"
#include "ui_runes.h"

namespace {
    using recompui::to_dp;

    constexpr float margin_dp = 6.0f;
    constexpr float font_dp = 23.0f;
    // glyphs are 0.6em wide
    constexpr float glyph_dp = 0.6f * font_dp;
    constexpr float advance_dp = glyph_dp + 2.2f;

    // Hylian 64 maps a-z onto the Hylian alphabet, so this is what the tablet says. Spaces and punctuation are dropped.
    constexpr const char* inscription =
        "Long ago the goddesses shaped this land and hid their power within it. The forest remembers every child who "
        "has walked its paths, and the great tree watches over them still. Whoever holds the hourglass may turn back "
        "the sand, but time cannot return what the heart has lost. Follow the song through the deep woods and the "
        "lost will find their way home.";

    std::string letters() {
        std::string out;
        for (const char* c = inscription; *c != '\0'; c++) {
            if (std::isalpha(static_cast<unsigned char>(*c))) {
                out += static_cast<char>(std::tolower(static_cast<unsigned char>(*c)));
            }
        }
        return out;
    }
} // namespace

void recompui::build_rune_rows(Rml::ElementDocument* doc, Rml::Element* runes) {
    float width = pause_art::tablet_width_dp;
    float height = pause_art::tablet_height_dp;
    float wx0 = pause_art::rune_band_x;
    float wy0 = pause_art::rune_band_y;
    int rows = static_cast<int>((height - 2 * margin_dp) / pause_art::rune_row + 0.01f);
    std::string text = letters();
    size_t pos = 0;

    auto make_row = [&](float left, float top, float span, int count) {
        // one span per letter so space-between spreads them evenly
        std::string spans;
        for (int i = 0; i < count; i++) {
            spans += "<span>";
            spans += text[pos];
            spans += "</span>";
            pos = (pos + 1) % text.size();
        }
        Rml::ElementPtr row = doc->CreateElement("div");
        row->SetProperty("position", "absolute");
        row->SetProperty("display", "flex");
        row->SetProperty("flex-direction", "row");
        row->SetProperty("justify-content", "space-between");
        row->SetProperty("font-family", "\"Hylian 64\"");
        row->SetProperty("font-size", to_dp(font_dp));
        row->SetClass("inscription", true);
        row->SetProperty("white-space", "nowrap");
        row->SetProperty("left", to_dp(left));
        row->SetProperty("top", to_dp(top));
        row->SetProperty("width", to_dp(span));
        row->SetProperty("height", to_dp(pause_art::rune_row));
        row->SetProperty("line-height", to_dp(pause_art::rune_row));
        row->SetInnerRML(spans);
        runes->AppendChild(std::move(row));
    };
    // the rows beside the window keep the full rows' spacing so the letters stay in columns
    float full_span = width - 2 * margin_dp;
    int full_count = static_cast<int>(std::lround(full_span / advance_dp));
    float pitch = (full_span - glyph_dp) / (full_count - 1);
    int side_count = static_cast<int>((wx0 - 2 * margin_dp - glyph_dp) / pitch) + 1;
    float side_span = (side_count - 1) * pitch + glyph_dp;
    for (int row = 0; row < rows; row++) {
        float top = margin_dp + row * pause_art::rune_row;
        bool beside = top + pause_art::rune_row > wy0 + 0.5f && top < height - wy0 - 0.5f;
        if (!beside) {
            make_row(margin_dp, top, full_span, full_count);
        } else {
            make_row(margin_dp, top, side_span, side_count);
            make_row(width - margin_dp - side_span, top, side_span, side_count);
        }
    }
}
