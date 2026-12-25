#include "ui_launcher_view.h"

// File names and text for the front end.

namespace launcher_view {

    // The game's name characters: digits from 0, then capitals, lowercase, a space, a dash and a period.
    constexpr uint8_t upper_a = 0x0A;
    constexpr uint8_t lower_a = 0x24;
    constexpr uint8_t space = 0x3E;
    constexpr uint8_t dash = 0x3F;
    constexpr uint8_t period = 0x40;

    char decode_char(uint8_t c) {
        if (c <= 9) {
            return static_cast<char>('0' + c);
        }
        if (c >= upper_a && c < upper_a + 26) {
            return static_cast<char>('A' + (c - upper_a));
        }
        if (c >= lower_a && c < lower_a + 26) {
            return static_cast<char>('a' + (c - lower_a));
        }
        if (c == space) {
            return ' ';
        }
        if (c == dash) {
            return '-';
        }
        if (c == period) {
            return '.';
        }
        return '?';
    }

    uint8_t encode_char(char c) {
        if (c >= '0' && c <= '9') {
            return static_cast<uint8_t>(c - '0');
        }
        if (c >= 'A' && c <= 'Z') {
            return static_cast<uint8_t>(upper_a + (c - 'A'));
        }
        if (c >= 'a' && c <= 'z') {
            return static_cast<uint8_t>(lower_a + (c - 'a'));
        }
        if (c == '-') {
            return dash;
        }
        if (c == '.') {
            return period;
        }
        return space;
    }

    std::string file_name(const recompui::FrontendFile& file) {
        std::string name;
        for (uint8_t c : file.name) {
            name += decode_char(c);
        }
        while (!name.empty() && name.back() == ' ') {
            name.pop_back();
        }
        return name;
    }

    // or the spaces get dropped from the RML
} // namespace launcher_view
