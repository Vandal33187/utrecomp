#pragma once
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstring>

// The clock advances independently of the game's frame rate and of RT64 interpolation.
struct HudFade {
    using Clock = std::chrono::steady_clock;
    Clock::time_point started{};
    double from = 1.0;
    bool hiding = false;

    double level(Clock::time_point now) const {
        const double ms = std::chrono::duration<double, std::milli>(now - started).count();
        const double duration = hiding ? 1000.0 : 500.0;
        const double t = std::clamp(ms / duration, 0.0, 1.0);
        return hiding ? from * (1.0 - t) : from + (1.0 - from) * t;
    }

    double update(bool automatic, bool hide, Clock::time_point now = Clock::now()) {
        if (!automatic) {
            hiding = hide;
            started = now;
            return from = hide ? 0.0 : 1.0;
        }
        const double current = level(now);
        if (hide != hiding) {
            started = now;
            from = current;
            hiding = hide;
        }
        return current;
    }
};

// Scale only HUD draw commands. Do not modify the game's own interface state.
// The low byte of an RDP primitive or environment color is its alpha.
static void fade_hud_commands(uint8_t* rdram, uint32_t start, uint32_t end, double opacity) {
    if (opacity >= 1.0 || start < 0x80000000u || end > 0x80800000u ||
        end <= start || end - start > 0x10000 || ((start | end) & 7)) return;
    for (uint32_t pos = start; pos < end; pos += 8) {
        const gpr address = (gpr)(int32_t)pos;
        const unsigned op = (uint32_t)MEM_W(0, address) >> 24;
        if (op == 0xFA || op == 0xFB) {
            const uint32_t color = MEM_W(4, address);
            const unsigned alpha = (unsigned)((color & 255) * opacity + 0.5);
            MEM_W(4, address) = (int32_t)((color & 0xFFFFFF00u) | alpha);
        } else if (op == 0xE4 || op == 0xE5) {
            pos += 16; // texture rectangle continuation words
        }
    }
}

// The hearts and the magic bar, which stay with the automatic HUD hidden while they aren't full, and the rupees, which
// show while something's being bought: their icon and their number, the small keys are drawn between them. The hooks
// around what the game draws say which commands are theirs.
struct HudMeter {
    uint32_t start = 0, end = 0;
    double opacity = 1.0;
    HudFade fade;
};
enum { meter_hearts, meter_magic, meter_rupee, meter_rupees, num_meters };
static HudMeter hud_meters[num_meters];

// Someone names a price or asks to buy, until they're done talking, or the number of rupees changed in the last seconds.
// text and length are where the play state has the message on the screen.
static bool hud_spending(uint8_t* rdram, gpr play, int text, int length, gpr rupees) {
    using Clock = HudFade::Clock;
    static bool asked = false;
    static int last = -1;
    static Clock::time_point changed{};
    const int now = MEM_H(0, rupees);
    if (last != -1 && now != last) changed = Clock::now();
    last = now;
    const int size = std::min<int>(MEM_W(length, play), 1280);
    if (size <= 0) {
        asked = false;
    } else if (!asked) {
        auto at = [&](int i) { return i >= 0 && i < size ? std::tolower(MEM_BU(text + i, play)) : 0; };
        auto says = [&](int i, const char* word) {
            for (; *word; word++, i++) {
                if (at(i) != *word) return false;
            }
            return true;
        };
        for (int i = 0; i < size && !asked; i++) {
            asked = says(i, "rupee") || (says(i, "buy") && !std::isalpha(at(i - 1)) && !std::isalpha(at(i + 3)));
        }
    }
    return asked || (changed != Clock::time_point{} && Clock::now() - changed < std::chrono::seconds(3));
}

// Where the save has the most hearts there can be, the hearts, 1 or 2 for a magic bar, and the magic in it
static void update_hud_meters(uint8_t* rdram, bool automatic, bool hide, gpr hearts_most, bool spending) {
    const int level = MEM_B(4, hearts_most);
    const bool needed[num_meters] = { MEM_H(2, hearts_most) < MEM_H(0, hearts_most),
                                      level > 0 && MEM_B(5, hearts_most) < level * 0x30, spending, spending };
    for (int i = 0; i < num_meters; i++) {
        hud_meters[i].opacity = hud_meters[i].fade.update(automatic, hide && !(automatic && needed[i]));
    }
}

static void mark_hud_meter(int which, uint32_t cursor, bool end) {
    auto begin = [&](HudMeter& meter) { meter.start = cursor, meter.end = 0; };
    auto finish = [&](HudMeter& meter) {
        if (meter.start && meter.end == 0 && cursor > meter.start) meter.end = cursor;
    };
    // they come right after each other: the hearts, the rupee, the keys, the number of rupees, the magic
    if (!end && which == meter_rupees) finish(hud_meters[meter_rupee]);
    if (!end && which == meter_magic) finish(hud_meters[meter_rupees]);
    if (!end) begin(hud_meters[which]);
    else finish(hud_meters[which]);
    if (end && which == meter_hearts) begin(hud_meters[meter_rupee]);
}

// Takes out what draws something and leaves the settings that later commands count on
static void remove_hud_commands(uint8_t* rdram, uint32_t start, uint32_t end) {
    for (uint32_t pos = start; pos < end; pos += 8) {
        const gpr address = (gpr)(int32_t)pos;
        const uint32_t w0 = MEM_W(0, address), w1 = MEM_W(4, address);
        const unsigned op = w0 >> 24;
        int commands = 0;
        if (op == 0xE4 || op == 0xE5) commands = 3; // texture rectangle and its continuation words
        else if (op == 0xF6 || (op >= 0x05 && op <= 0x07)) commands = 1; // rectangle, triangles
        else if (op == 0xDE && ((w0 >> 16) & 0xFF) == 0 && w1 >> 28 != 8) commands = 1; // a model, the others only change settings
        for (int i = 0; i < commands && pos + i * 8 < end; i++) {
            MEM_W(i * 8, address) = (int32_t)0xE7000000;
            MEM_W(i * 8 + 4, address) = 0;
        }
        if (commands) pos += (commands - 1) * 8;
    }
}

// All of the HUD, false if there's nothing left of it
static bool fade_hud(uint8_t* rdram, uint32_t start, uint32_t end, double opacity) {
    bool visible = opacity > 0.0;
    auto part = [&](uint32_t from, uint32_t to, double level) {
        if (from >= to) return;
        if (level <= 0.0) remove_hud_commands(rdram, from, to);
        else fade_hud_commands(rdram, from, to, level);
    };
    for (HudMeter& meter : hud_meters) {
        const bool drawn = meter.end > meter.start && meter.start >= start && meter.end <= end;
        if (!drawn) meter.start = meter.end = 0;
        else visible |= meter.opacity > 0.0;
    }
    if (visible) {
        uint32_t at = start;
        for (int which : { meter_hearts, meter_rupee, meter_rupees, meter_magic }) { // in the order they're drawn
            const HudMeter& meter = hud_meters[which];
            if (meter.end == 0) continue;
            part(at, meter.start, opacity);
            part(meter.start, meter.end, meter.opacity);
            at = meter.end;
        }
        part(at, end, opacity);
    }
    for (HudMeter& meter : hud_meters) meter.start = meter.end = 0;
    return visible;
}

// Where the games keep what the automatic HUD looks at
struct HudLayout {
    int player;       // in the play state: the first actor of the list for the player
    int player_focus; // in the player: the actor that's locked on
    int actor_next, actor_draw;
    int pause; // in the play state: what the pause menu is doing
};

// The pause menu is open, something is locked on, or an enemy is within 5 m. Link is about 68 units tall, which makes 200 of them 5 m.
static bool hud_needed(uint8_t* rdram, gpr play, const HudLayout& layout) {
    constexpr float near_by = 200, gone = 240; // so that it doesn't flicker at the edge
    constexpr int list_player = 2, list_enemies = 5, list_bosses = 9, flag_hostile = 4;
    static bool close = false;
    auto valid = [](gpr address) { return (uint32_t)address >= 0x80000000u && (uint32_t)address < 0x80800000u; };
    auto real = [&](int offset, gpr address) {
        const int32_t bits = MEM_W(offset, address);
        float value;
        std::memcpy(&value, &bits, sizeof(value));
        return value;
    };
    const int pause = MEM_HU(layout.pause, play);
    if (pause > 0 && pause < 8) return true; // from 8 on it's the game over screen
    const gpr player = MEM_W(layout.player, play);
    if (!valid(player)) return close = false;
    const float reach = close ? gone : near_by;
    close = false;
    for (int list : { list_enemies, list_bosses }) {
        gpr actor = MEM_W(layout.player + (list - list_player) * 8, play);
        for (int i = 0; i < 256 && valid(actor); i++, actor = MEM_W(layout.actor_next, actor)) {
            // the ones without a model only watch over others
            if ((MEM_W(4, actor) & flag_hostile) == 0 || MEM_W(layout.actor_draw, actor) == 0) continue;
            const float x = real(0x24, actor) - real(0x24, player), y = real(0x28, actor) - real(0x28, player),
                        z = real(0x2C, actor) - real(0x2C, player);
            if (x * x + y * y + z * z <= reach * reach) close = true;
        }
    }
    return close || MEM_W(layout.player_focus, player) != 0;
}
