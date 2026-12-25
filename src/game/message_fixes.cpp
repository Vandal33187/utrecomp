#include "message_fixes.h"

#include <algorithm>
#include <cctype>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>

// TML's own messages color highlighted words however each writer felt like, so the same name changes color from one
// message to the next. Use the original game's rule instead: names colored by where they belong (forest in green,
// fairies in Navi's light blue, the valley's spirits and gods in the yellow of the original's desert spirits) and
// everything else highlighted in red. Choices stay green, Navi's enemy notes stay light blue and the soul in the sword
// keeps its green voice. Buttons need no color since the textbox draws them as bound. Vanilla messages are untouched.

namespace {
    enum Color : uint8_t {
        white = 0x40,
        red = 0x41,
        green = 0x42,
        blue = 0x43,
        light_blue = 0x44,
        yellow = 0x46,
    };

    constexpr uint8_t newline = 0x01;
    constexpr uint8_t end = 0x02;
    constexpr uint8_t box_break = 0x04;
    constexpr uint8_t color_code = 0x05;
    constexpr uint8_t box_break_delayed = 0x0C;
    constexpr uint8_t two_choices = 0x1B;
    constexpr uint8_t three_choices = 0x1C;

    // Navi's text for the enemy she's on
    bool navi_note(uint16_t text_id) {
        return text_id >= 0x0600 && text_id <= 0x06FF;
    }

    // every TML message that colors anything
    constexpr uint16_t tml_messages[] = {
        0x0007, 0x0009, 0x0013, 0x0022, 0x0023, 0x0025, 0x0026, 0x0028, 0x0045, 0x0068, 0x007B, 0x0140, 0x0141,
        0x0238, 0x0301, 0x0302, 0x0303, 0x0305, 0x0306, 0x0307, 0x0308, 0x0309, 0x030A, 0x030B, 0x030C, 0x031F,
        0x0611, 0x0614, 0x064D, 0x064E, 0x1000, 0x1005, 0x1006, 0x100A, 0x100B, 0x100C, 0x100D, 0x100E, 0x1011,
        0x1012, 0x1017, 0x1018, 0x1019, 0x101B, 0x101C, 0x101D, 0x101E, 0x101F, 0x1020, 0x1021, 0x1022, 0x1023,
        0x1025, 0x1026, 0x1027, 0x1029, 0x102A, 0x102D, 0x102E, 0x102F, 0x1044, 0x1045, 0x1046, 0x1050, 0x1051,
        0x1052, 0x1065, 0x1067, 0x1068, 0x1069, 0x106A, 0x106B, 0x106C, 0x1095, 0x1096, 0x1099, 0x109E, 0x109F,
        0x10A0, 0x10A1, 0x10A2, 0x10A3, 0x10CE, 0x10CF, 0x10D7, 0x10D8, 0x10DC, 0x10DD, 0x204A, 0x204C, 0x204D,
        0x204E, 0x204F, 0x405E, 0x405F, 0x4069, 0x5036, 0x503B, 0x6019, 0x6026, 0x605F, 0x6061, 0x6062, 0x6063,
        0x6064, 0x6065, 0x6068, 0x6069, 0x7000, 0x704A, 0x704E, 0x709D, 0x7126, 0x7127,
    };

    struct TextFix {
        uint16_t text_id;
        std::string_view from;
        std::string_view to;
    };

    const TextFix text_fixes[] = {
        // vanilla Bombchu text
        { 0x0033, "new type bomb", "new type of bomb" },
        // Deep Woods spin attack sign spells out the B button
        { 0x031F, "Hold B for", "Hold \xA0 for" },
        // Monktown is Kasuto, Deku Road is Deku Crossing and Cluck Cluck Ranch is Cucco Ranch, as on the title cards
        { 0x0301, "Deku Road", "Deku Crossing" },
        { 0x0303, "Monktown Maze", "Kasuto Maze" },
        { 0x0303, "Monktown Valley", "Kasuto Canyon" },
        { 0x0306, "Monktown Sanctuary", "Kasuto Sanctuary" },
        { 0x0307, "Monktown Sanctuary", "Kasuto Sanctuary" },
        { 0x0307, "part of Monktown", "part of Kasuto" },
        { 0x101C, "Monktown Valley", "Kasuto Canyon" },
        // the old name was broken over two lines
        { 0x1025, "Cluck Cluck\x01Ranch\x05\x40? Too bad", "Cucco Ranch\x05\x40?\x01Too bad" },
        { 0x5036, "Cluck Cluck Ranch", "Cucco Ranch" },
        // the demon story: a typo, and the apostrophe was on the wrong "fairies"
        { 0x0025, "tranforming", "transforming" },
        { 0x0025, "fairies power", "fairies' power" },
        { 0x0025, "fairies' in", "fairies in" },
        // Deku Grove's opening cutscene startles Link with Twinrova's voice, so he gasps in his own
        { 0x1049, "\x12\x39\xB0", "\x12\x68\x36" },
    };

    // The get-item texts for ammo name no amount, so they read the same for one pack as for another. Here's where
    // the amount goes in each, with the name for more than one after it.
    struct AmmoText {
        uint16_t text_id;
        std::string_view from;
        std::string_view name;
    };

    const AmmoText ammo_texts[] = {
        { 0x0032,
          "got \x05\x41"
          "Bombs",
          "\x05\x41"
          "Bombs" },
        { 0x0033,
          "got \x05\x41"
          "Bombchu",
          "\x05\x41"
          "Bombchus" },
        { 0x0034,
          "got a \x05\x41"
          "Deku Nut",
          "\x05\x41"
          "Deku Nuts" },
        { 0x0037,
          "got a \x05\x41"
          "Deku Stick",
          "\x05\x41"
          "Deku Sticks" },
        { 0x00DC,
          "got \x05\x41"
          "Deku Seeds",
          "\x05\x41"
          "Deku Seeds" },
        { 0x00E6,
          "got a \x05\x46"
          "bundle of arrows",
          "\x05\x46"
          "arrows" },
    };

    struct AmmoGift {
        int8_t get_item;
        uint16_t text_id;
        int amount;
    };

    // What each gives, as Item_Give adds it. TML made the packs of 5 sticks, nuts and bombs give 3. One stick and one
    // bomb keep their text.
    const AmmoGift ammo_gifts[] = {
        { 0x01, 0x0032, 3 },  // GI_BOMBS_5
        { 0x02, 0x0034, 3 },  // GI_DEKU_NUTS_5
        { 0x03, 0x0033, 10 }, // GI_BOMBCHUS_10
        { 0x3C, 0x00DC, 5 },  // GI_DEKU_SEEDS
        { 0x49, 0x00E6, 5 },  // GI_ARROWS_5
        { 0x4A, 0x00E6, 10 }, // GI_ARROWS_10
        { 0x4B, 0x00E6, 30 }, // GI_ARROWS_30
        { 0x61, 0x0037, 3 },  // GI_DEKU_STICKS_5
        { 0x62, 0x0037, 10 }, // GI_DEKU_STICKS_10
        { 0x63, 0x0034, 3 },  // GI_DEKU_NUTS_5_2
        { 0x64, 0x0034, 10 }, // GI_DEKU_NUTS_10
        { 0x66, 0x0032, 10 }, // GI_BOMBS_10
        { 0x67, 0x0032, 20 }, // GI_BOMBS_20
        { 0x68, 0x0032, 30 }, // GI_BOMBS_30
        { 0x69, 0x00DC, 30 }, // GI_DEKU_SEEDS_30
        { 0x6A, 0x0033, 5 },  // GI_BOMBCHUS_5
        { 0x6B, 0x0033, 20 }, // GI_BOMBCHUS_20
    };

    // non-red names, lowercase
    const std::pair<std::string_view, uint8_t> term_colors[] = {
        { "saria", green },
        { "saria's", green },
        { "saria's song", green },
        { "her song", green },
        { "kokiris", green },
        { "mido", green },
        { "meeko", green },
        { "mykel", green },
        { "deku", green },
        { "deku brothers", green },
        { "deku guards", green },
        { "deku scrubs", green },
        { "deku code", green },
        { "deku grove", green },
        { "deku crossing", green },
        { "deku forest", green },
        { "deep woods", green },
        { "forest", green },
        // the soul in the sword, which speaks in green
        { "voice emanating from within the chest", green },
        { "navi", light_blue },
        { "fairy", light_blue },
        { "fairies", light_blue },
        { "ocarina of time", light_blue },
        { "select item subscreen", yellow },
        { "spirit", yellow },
        { "spirits", yellow },
        { "powerful god", yellow },
        { "gods who watch over the valley", yellow },
        { "golden goddesses", yellow },
        // Cojiro's color
        { "blue", blue },
    };

    int argument_bytes(uint8_t code) {
        switch (code) {
            case 0x05: // color
            case 0x06: // shift
            case 0x0C: // box break delayed
            case 0x0E: // fade
            case 0x13: // item icon
            case 0x14: // text speed
            case 0x1E: // high score
                return 1;
            case 0x07: // next message
            case 0x11: // fade2
            case 0x12: // sound
                return 2;
            case 0x15: // background
                return 3;
            default: return 0;
        }
    }

    bool is_button(uint8_t c) {
        return c >= 0x9F && c <= 0xAB;
    }

    // One run of a page in one color, from a color code to the next one or the end of the page. Every page starts
    // white.
    struct Run {
        size_t code = 0;
        uint8_t color = white;
        int page = 0;
        // line of its first character, -1 if empty
        int line = -1;
        std::string text;
        bool buttons = false;
        // where punctuation at the end of the run starts, 0 if it ends in a word
        size_t trail = 0;
    };

    struct Page {
        int lines = 1;
        int choices = 0;
    };

    // the run's words lowercase, single spaced, with surrounding spaces and punctuation stripped
    std::string term(const std::string& text) {
        std::string out;
        for (char c : text) {
            if (std::isspace(static_cast<unsigned char>(c))) {
                if (!out.empty() && out.back() != ' ') {
                    out += ' ';
                }
            } else {
                out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }
        }
        auto edge = [](char c) { return !std::isalnum(static_cast<unsigned char>(c)); };
        while (!out.empty() && edge(out.back())) {
            out.pop_back();
        }
        size_t start = 0;
        while (start < out.size() && edge(out[start])) {
            start++;
        }
        return out.substr(start);
    }

    uint8_t term_color(const std::string& text) {
        std::string key = term(text);
        for (const auto& [name, color] : term_colors) {
            if (key == name) {
                return color;
            }
        }
        return red;
    }

    void fix_text(uint16_t text_id, std::vector<uint8_t>& message) {
        for (const TextFix& fix : text_fixes) {
            if (fix.text_id != text_id) {
                continue;
            }
            auto at = std::search(message.begin(), message.end(), fix.from.begin(), fix.from.end());
            if (at != message.end()) {
                at = message.erase(at, at + fix.from.size());
                message.insert(at, fix.to.begin(), fix.to.end());
            }
        }
    }

    // Link keeps the item's id for a while around its text, so only that text gets the amount
    void add_ammo_amount(uint16_t text_id, int8_t get_item, std::vector<uint8_t>& message) {
        for (const AmmoGift& gift : ammo_gifts) {
            if (gift.get_item != get_item || gift.text_id != text_id) {
                continue;
            }
            for (const AmmoText& text : ammo_texts) {
                if (text.text_id != text_id) {
                    continue;
                }
                auto at = std::search(message.begin(), message.end(), text.from.begin(), text.from.end());
                if (at != message.end()) {
                    std::string to = "got " + std::to_string(gift.amount) + " " + std::string(text.name);
                    at = message.erase(at, at + text.from.size());
                    message.insert(at, to.begin(), to.end());
                }
            }
        }
    }

    void fix_colors(uint16_t text_id, std::vector<uint8_t>& message) {
        std::vector<Run> runs;
        std::vector<Page> pages(1);
        // run the text is in, -1 for a page's white start
        int run = -1;
        int line = 0;
        // color of the first character, and whether any is white
        int first_color = -1;
        bool white_text = false;

        for (size_t i = 0; i < message.size() && message[i] != end; i += 1 + argument_bytes(message[i])) {
            uint8_t c = message[i];
            if (c == color_code && i + 1 < message.size()) {
                runs.push_back({ i, message[i + 1], static_cast<int>(pages.size()) - 1 });
                run = static_cast<int>(runs.size()) - 1;
            } else if (c == box_break || c == box_break_delayed) {
                pages.emplace_back();
                line = 0;
                run = -1;
            } else if (c == newline) {
                line++;
                pages.back().lines = line + 1;
                if (run >= 0) {
                    runs[run].text += ' ';
                }
            } else if (c == two_choices || c == three_choices) {
                pages.back().choices = c == two_choices ? 2 : 3;
            } else if (c >= 0x20) {
                uint8_t color = run >= 0 ? runs[run].color : white;
                if (first_color < 0) {
                    first_color = color;
                }
                white_text |= color == white && c != ' ';
                if (run >= 0) {
                    Run& r = runs[run];
                    if (r.line < 0) {
                        r.line = line;
                    }
                    r.buttons |= is_button(c);
                    r.text += is_button(c) ? ' ' : static_cast<char>(c);
                    if (c == '!' || c == '?' || c == '.') {
                        if (r.trail == 0) {
                            r.trail = i;
                        }
                    } else if (c != ' ') {
                        r.trail = 0;
                    }
                }
            }
        }

        // a message all in one color, which its highlights return to, is a voice like Navi's
        int voice = !white_text && first_color != white ? first_color : -1;
        std::vector<size_t> trails;

        for (const Run& r : runs) {
            if (r.color == white || r.line < 0) {
                continue;
            }
            const Page& page = pages[r.page];
            bool choice = page.choices > 0 && r.line >= page.lines - page.choices;
            bool words = std::any_of(r.text.begin(), r.text.end(),
                                     [](char c) { return std::isalnum(static_cast<unsigned char>(c)); });
            uint8_t color = r.color;
            bool term = words && !choice && r.color != voice && !(navi_note(text_id) && r.color == light_blue);
            if (!words) {
                color = r.buttons ? white : r.color;
            } else if (term) {
                color = term_color(r.text);
            }
            message[r.code + 1] = color;
            // TML sometimes left the sentence's last mark in the highlight ("Kokiri Sword!"), the original never does
            if (term && color != white && r.trail != 0) {
                trails.push_back(r.trail);
            }
        }
        std::sort(trails.rbegin(), trails.rend());
        for (size_t at : trails) {
            const uint8_t reset[] = { color_code, white };
            message.insert(message.begin() + at, std::begin(reset), std::end(reset));
        }
    }
} // namespace

std::vector<uint8_t> tml::fix_message(uint16_t text_id, int8_t get_item, std::vector<uint8_t> message) {
    fix_text(text_id, message);
    add_ammo_amount(text_id, get_item, message);
    if (std::binary_search(std::begin(tml_messages), std::end(tml_messages), text_id)) {
        fix_colors(text_id, message);
    }
    return message;
}
