#include "promptfont.h"
#include "ui_textbox_view.h"

namespace textbox_view {
    namespace {
        // 0x80 to 0x9E in the PAL font
        const char* accented[] = {
            "À", "î", "Â", "Ä", "Ç", "È", "É", "Ê", "Ë", "Ï", "Ô", "Ö", "Ù", "Û", "Ü", "ß",
            "à", "á", "â", "ä", "ç", "è", "é", "ê", "ë", "ï", "ô", "ö", "ù", "û", "ü",
        };

        uint32_t text_color(uint8_t code, uint32_t box_type) {
            if (box_type == 1) {
                switch (code & 0xF) {
                    case 1: return 0xFF7800;
                    case 3: return 0x506EFF;
                    case 4: return 0x5AB4FF;
                    case 5: return 0xD264FF;
                    case 6: return 0xFFFF1E;
                    default: break;
                }
            }
            switch (code & 0xF) {
                case 1: return 0xFF3C3C;
                case 2: return 0x46FF50;
                case 3: return 0x505AFF;
                case 4: return 0x64B4FF;
                case 5: return 0xFF96B4;
                case 6: return 0xE1FF32;
                case 7: return 0x000000;
                default: return 0xFFFFFF;
            }
        }

        std::string css_color(uint32_t color) {
            char buf[16];
            snprintf(buf, sizeof(buf), "#%06X", color);
            return buf;
        }

        // one character, button glyph or shift on a page
        struct Token {
            enum class Kind { Char, Glyph, Shift } kind = Kind::Char;
            std::string html;
            uint32_t color = 0xFFFFFF;
            bool hidden = false;
            uint8_t raw = 0;
        };

        struct Line {
            std::vector<Token> tokens;
            int chars = 0;
            bool shift = false;
            // started with a shift, which on a sign means it's a centered line
            bool lead_shift = false;
            // how far the leading shift moved it, in game pixels
            uint8_t lead_amount = 0;
            // hand centered with shifts, now really centered
            bool own_center = false;
            char last = 0;
        };

        // min leading shift for the game to be centering a line
        constexpr uint8_t centering_shift = 0x20;

        // What the game's button codes (0x9F to 0xAB) stand for, shown as what the player has bound to each N64 button on
        // the last used device. C is all three of its buttons in a row.
        std::string button_glyphs(uint8_t code) {
            using G = recomp::GameInput;
            auto bound = [](G input, const char* fallback) { return recompui::bound_glyph(input, fallback); };
            std::string out;
            auto add = [&](const std::string& glyph) { out += "<span class=\"pf\">" + glyph + "</span>"; };
            if (code == 0x9F) {
                add(bound(G::A, "A"));
            } else if (code == 0xA0) {
                add(bound(G::B, "B"));
            } else if (code == 0xA1) {
                add(bound(G::C_LEFT, "C"));
                add(bound(G::C_DOWN, "C"));
                add(bound(G::C_RIGHT, "C"));
            } else if (code == 0xA2) {
                add(bound(G::L, "L"));
            } else if (code == 0xA3) {
                add(bound(G::R, "R"));
            } else if (code == 0xA4 || code == 0xA9) {
                add(bound(G::Z, "Z"));
            } else if (code == 0xA5) {
                add(bound(G::C_UP, "C"));
            } else if (code == 0xA6) {
                add(bound(G::C_DOWN, "C"));
            } else if (code == 0xA7) {
                add(bound(G::C_LEFT, "C"));
            } else if (code == 0xA8) {
                add(bound(G::C_RIGHT, "C"));
            } else if (code == 0xAB) {
                add(PF_DPAD);
            } else {
                // the stick is one glyph on a controller, and its four keys on a keyboard
                if (recomp::get_last_input_device() == recomp::InputDevice::Controller) {
                    add(PF_ANALOG_L);
                } else {
                    add(bound(G::Y_AXIS_POS, "Up"));
                    add(bound(G::X_AXIS_NEG, "Left"));
                    add(bound(G::Y_AXIS_NEG, "Down"));
                    add(bound(G::X_AXIS_POS, "Right"));
                }
            }
            return out;
        }

        // RmlUi drops text that's only spaces, so spaces go in as no-break spaces (same width in these fonts). Words are
        // inline blocks, so a line never breaks at them anyway.
        constexpr const char* space = "\u00A0";

        bool is_space(const Token& t) {
            return t.kind == Token::Kind::Char && t.raw == ' ';
        }

        // a first line all in one color (like a shop item and price) is a heading
        bool colored_heading(const Line& line) {
            bool any = false;
            for (const Token& t : line.tokens) {
                if (t.kind == Token::Kind::Shift || is_space(t)) {
                    continue;
                }
                if (t.color == 0xFFFFFF) {
                    return false;
                }
                any = true;
            }
            return any;
        }

        // Each word is its own inline block so it only wraps as a whole. Otherwise a line could break where the shown part
        // of a word ends and the hidden part starts, moving words between lines while the text types out. Spaces stay at
        // the end of the word before them.
        std::string words_rml(const std::vector<Token>& tokens, bool plain) {
            std::string out;
            bool word_open = false;
            bool span_open = false;
            bool after_space = false;
            uint32_t span_color = 0;
            bool span_hidden = false;

            auto close_span = [&]() {
                if (span_open) {
                    out += "</span>";
                    span_open = false;
                }
            };
            auto close_word = [&]() {
                close_span();
                if (word_open) {
                    out += "</span>";
                    word_open = false;
                }
            };

            for (const Token& t : tokens) {
                uint32_t color = plain ? 0xFFFFFF : t.color;
                if (t.kind == Token::Kind::Shift) {
                    close_word();
                    out += t.html;
                    after_space = false;
                    continue;
                }
                if (word_open && after_space && !is_space(t)) {
                    close_word();
                }
                if (!word_open) {
                    out += "<span class=\"w\">";
                    word_open = true;
                    after_space = false;
                }
                if (t.kind == Token::Kind::Glyph) {
                    close_span();
                    std::string html = t.html;
                    if (t.hidden) {
                        for (size_t at = 0; (at = html.find("class=\"", at)) != std::string::npos; at += 7) {
                            html.insert(html.find('"', at + 7), " hidden");
                        }
                    }
                    out += html;
                    continue;
                }
                // A space joins whatever is before it (its color and visibility don't matter), since RmlUi drops an element
                // that's only spaces.
                bool joins = span_open && is_space(t);
                if (!joins && (!span_open || span_color != color || span_hidden != t.hidden)) {
                    close_span();
                    out += "<span";
                    out += t.hidden ? " class=\"hidden\"" : "";
                    out += color != 0xFFFFFF ? " style=\"color: " + css_color(color) + "\"" : "";
                    out += ">";
                    span_open = true;
                    span_color = color;
                    span_hidden = t.hidden;
                }
                out += t.html;
                after_space = is_space(t);
            }
            close_word();
            return out;
        }
    } // namespace

    // Decoded page to RML, one div per line. Characters past the draw position are laid out but hidden so the box
    // doesn't resize while the text types out. Choices come out separately, as pills next to the box.
    std::string build_text(const recompui::TextboxState& s, std::string& choices_out,
                           const std::vector<float>& offsets) {
        std::vector<Line> lines(1);
        uint32_t color = 0xFFFFFF;
        int choices = 0;

        const std::vector<uint8_t>& page = s.page;
        for (size_t i = 0; i < page.size(); i++) {
            uint8_t c = page[i];
            bool hidden = i >= s.draw_pos;

            switch (c) {
                case 0x01: // newline
                    lines.emplace_back();
                    continue;
                case 0x05: // color
                    if (i + 1 < page.size()) {
                        color = text_color(page[++i], s.box_type);
                    }
                    continue;
                case 0x06: // shift
                    if (i + 1 < page.size()) {
                        char buf[96];
                        snprintf(buf, sizeof(buf), "<span class=\"shift\" style=\"width: %.3fem\"></span>",
                                 page[++i] / n64_em);
                        if (lines.back().tokens.empty()) {
                            lines.back().lead_amount = page[i];
                        }
                        lines.back().tokens.push_back({ Token::Kind::Shift, buf, color, hidden, 0x06 });
                        lines.back().shift = true;
                    }
                    continue;
                case 0x0C: // box break delayed
                case 0x0E: // fade
                case 0x13: // item icon
                case 0x14: // text speed
                    i++;
                    continue;
                case 0x07: // next text id
                case 0x11: // fade2
                case 0x12: // sfx
                    i += 2;
                    continue;
                case 0x1B: choices = 2; continue;
                case 0x1C: choices = 3; continue;
                default: break;
            }

            if (c >= 0x9F && c <= 0xAB) {
                lines.back().tokens.push_back({ Token::Kind::Glyph, button_glyphs(c), color, hidden, c });
                lines.back().chars++;
                lines.back().last = 'G';
                continue;
            }

            const char* str = nullptr;
            char ascii[2] = { 0, 0 };
            if (c == '&') {
                str = "&amp;";
            } else if (c == '<') {
                str = "&lt;";
            } else if (c == '>') {
                str = "&gt;";
            } else if (c == 0x5C) {
                str = "¥";
            } else if (c == ' ') {
                str = space;
            } else if (c >= 0x20 && c < 0x7F) {
                ascii[0] = static_cast<char>(c);
                str = ascii;
            } else if (c >= 0x80 && c <= 0x9E) {
                str = accented[c - 0x80];
            }
            if (str == nullptr) {
                continue;
            }
            lines.back().tokens.push_back({ Token::Kind::Char, str, color, hidden, c });
            lines.back().chars++;
            lines.back().last = static_cast<char>(c);
        }

        // The game pads lines with trailing spaces and sometimes doubles them, which makes off-center text and uneven
        // gaps. Lines aligned with shifts are left alone.
        for (Line& line : lines) {
            if (line.shift) {
                continue;
            }
            std::vector<Token> tidy;
            for (const Token& tok : line.tokens) {
                if (!(is_space(tok) && !tidy.empty() && is_space(tidy.back()))) {
                    tidy.push_back(tok);
                }
            }
            while (!tidy.empty() && is_space(tidy.back())) {
                tidy.pop_back();
            }
            line.tokens = std::move(tidy);
            line.chars = static_cast<int>(line.tokens.size());
            line.last = line.tokens.empty()                            ? 0
                        : line.tokens.back().kind == Token::Kind::Char ? static_cast<char>(line.tokens.back().raw)
                                                                       : 'G';
        }

        // Signs center lines by hand with a leading shift, which doesn't work in a wider box, so those get centered
        // for real. Text without a box (like cutscene narration) goes line by line, keeping its breaks, centered like
        // subtitles.
        bool subtitle = is_subtitle(s.box_type);
        bool centered = s.box_type == 1 || s.box_type == ocarina_box || subtitle;
        // the song name leaves the lines under it empty for the game's staff
        if (s.box_type == ocarina_box) {
            while (lines.size() > 1 && lines.back().tokens.empty()) {
                lines.pop_back();
            }
        }
        auto trim_start = [](Line& line) {
            auto& t = line.tokens;
            size_t n = 0;
            while (n < t.size() && (t[n].kind == Token::Kind::Shift || is_space(t[n]))) {
                n++;
            }
            line.lead_shift =
                std::any_of(t.begin(), t.begin() + n, [](const Token& tok) { return tok.kind == Token::Kind::Shift; });
            t.erase(t.begin(), t.begin() + n);
            line.shift =
                std::any_of(t.begin(), t.end(), [](const Token& tok) { return tok.kind == Token::Kind::Shift; });
        };
        if (centered) {
            for (Line& line : lines) {
                trim_start(line);
            }
        } else {
            // a line shifted to the middle of the game's narrow box (like a shop's "Welcome!") would sit left in this one
            for (Line& line : lines) {
                if (line.lead_amount >= centering_shift) {
                    Line trimmed = line;
                    trim_start(trimmed);
                    if (!trimmed.shift) {
                        line = trimmed;
                        line.own_center = true;
                    }
                }
            }
        }

        // The game breaks every line by hand to fit its narrow box. Join them back into paragraphs that wrap to the wider
        // box, except where the break matters: choices, lines aligned with shifts, blank lines, and a short title or item
        // name at the top of the page.
        int count = static_cast<int>(lines.size());
        int first_choice = choices > 0 ? std::max(0, count - choices) : count;

        auto keep_break = [&](int i) {
            if (subtitle) {
                return true;
            }
            if (i + 1 >= first_choice || lines[i].shift || lines[i + 1].shift || lines[i].lead_shift ||
                lines[i + 1].lead_shift || lines[i].chars == 0 || lines[i + 1].chars == 0) {
                return true;
            }
            // like "You got a Deku Nut!" next to the item
            bool sentence_end = lines[0].last == '!' || lines[0].last == '.' || lines[0].last == '?';
            if (i == 0 && (s.item_size != 0 ? sentence_end : lines[0].chars <= 16 && lines[0].last != ',')) {
                return true;
            }
            if (i == 0 && colored_heading(lines[0]) && !colored_heading(lines[1])) {
                return true;
            }
            return false;
        };

        std::string out;
        size_t line_index = 0;
        choices_out.clear();
        for (int i = 0; i < count; i++) {
            if (i >= first_choice) {
                // the game indents and colors choices for its cursor, the pills need neither
                Line line = lines[i];
                trim_start(line);
                choices_out += "<div class=\"choice\">";
                choices_out += line.tokens.empty() ? std::string(space) : words_rml(line.tokens, true);
                choices_out += "</div>";
                continue;
            }
            std::vector<Token> tokens = lines[i].tokens;
            while (i + 1 < first_choice && !keep_break(i)) {
                const std::vector<Token>& next = lines[i + 1].tokens;
                size_t from = 0;
                while (from < next.size() && is_space(next[from])) {
                    from++;
                }
                if (!tokens.empty() && from < next.size()) {
                    tokens.push_back({ Token::Kind::Char, space, 0xFFFFFF, next[from].hidden, ' ' });
                }
                tokens.insert(tokens.end(), next.begin() + from, next.end());
                i++;
            }
            // empty lines still take up a line
            std::string words = tokens.empty() ? std::string(space) : words_rml(tokens, false);
            if (!centered && !lines[i].own_center) {
                out += "<div class=\"line\">" + words + "</div>";
            } else if (line_index < offsets.size() && offsets[line_index] >= 0.0f) {
                // placed using the full line's width so it doesn't move while it types out
                out += "<div class=\"line\" style=\"margin-left: " + std::to_string(offsets[line_index]) +
                       "px\"><span class=\"fit\">" + words + "</span></div>";
            } else {
                out += "<div class=\"line center\"><span class=\"fit\">" + words + "</span></div>";
            }
            line_index++;
        }
        return out;
    }
} // namespace textbox_view
