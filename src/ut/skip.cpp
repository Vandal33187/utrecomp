// Skipping cutscenes. Start asks, a second Start skips.
//
// Nothing is left out: behind a black screen the game runs a few hundred steps a second until Link can move again, with
// messages clicked away. So everything the cutscene does still happens, whether it's a script of the game's or an actor
// that moves the camera. It stops early when there's a question to answer or something to play on the ocarina.
//
// The hooks are in the game's file in tools/recomp. Ultimate Trial and The Sealed Palace have the same file, except for the
// names right below.

#include <algorithm>
#include <chrono>
#include <cstdint>

#include "recomp.h"
#include "recomp_ui.h"

#include "hitch.h"
#include "menu.h"

// @game
#define play_update func_800AB690
#define message_state func_800ECA88
#define message_draw func_800EF340
constexpr uint32_t save_game_mode = 0x80149D90 + 0xA4C, registers = 0x8014A8C0;
constexpr uint32_t play_cutscene = 0x1D68, play_player = 0x1C40, player_cutscene = 0x448;
constexpr uint32_t play_transition_trigger = 0x11E41, play_transition = 0x1244B, play_game_over = 0x10A48;
// @end
extern "C" {
recomp_func_t play_update; // (play)
recomp_func_t message_state; // (message context)
recomp_func_t message_draw; // (play)
void text_with_b(uint8_t* rdram, const recomp_context* ctx);
}

namespace {
using Clock = std::chrono::steady_clock;

constexpr uint32_t play_running = 0x98, play_message = 0x20D8;
constexpr uint32_t input_start = 0x14, input_size = 0x18, input_pressed = 0xC; // the first controller's
constexpr int button_start = 0x1000, button_a = 0x8000, button_b = 0x4000;
constexpr uint32_t update_rate = 0x14 + (96 + 30) * 2; // in the registers, screen refreshes per frame
constexpr int trigger_start = 0x14;
constexpr int message_choice = 4, message_song_done = 7, message_ocarina = 8, message_9 = 9;

constexpr int cover_frames = 4; // until the screen is black
constexpr int steps = 8; // per frame that's drawn. What isn't in view isn't updated, and only drawing finds that out
constexpr int idle_steps = 3; // how long it may look like it's over
constexpr float longest = 25.0f; // seconds, for one that never ends
constexpr int question_frames = 3 * 20;

enum class State { Off, Asked, Covering, Skipping } state = State::Off;
int frames = 0, idle = 0;
Clock::time_point began;

gpr at(uint32_t address) { return (gpr)(int32_t)address; }

int message(uint8_t* rdram, const recomp_context* ctx, uint32_t play) {
    recomp_context c = *ctx;
    c.r29 = ADD32(c.r29, -0x40);
    c.r4 = at(play + play_message);
    message_state(rdram, &c);
    return (int)c.r2;
}

bool changing_area(uint8_t* rdram, uint32_t play) {
    return MEM_BU(0, at(play + play_transition_trigger)) == trigger_start || MEM_BU(0, at(play + play_transition)) != 0;
}

// Link isn't the player's
bool in_cutscene(uint8_t* rdram, uint32_t play) {
    if (MEM_W(0, at(save_game_mode)) != 0 || MEM_H(0, at(play + play_game_over)) != 0) return false;
    if (MEM_BU(0, at(play + play_cutscene)) != 0) return true;
    uint32_t player = (uint32_t)MEM_W(0, at(play + play_player));
    return player != 0 && MEM_BU(0, at(player + player_cutscene)) != 0;
}

bool needs_player(int message) {
    return message == message_choice || (message >= message_song_done && message <= message_9);
}

void clear_input(uint8_t* rdram, uint32_t play, int pressed) {
    for (uint32_t i = 0; i < input_size; i += 4) MEM_W(0, at(play + input_start + i)) = 0;
    MEM_H(0, at(play + input_start)) = pressed;
    MEM_H(0, at(play + input_start + input_pressed)) = pressed;
}

void set_rate(uint8_t* rdram, int rate) { MEM_H(0, at((uint32_t)MEM_W(0, at(registers)) + update_rate)) = rate; }

void stop(uint8_t* rdram) {
    if (state == State::Skipping) set_rate(rdram, 3);
    state = State::Off;
    recompui::show_skip(false, "");
}

void step(uint8_t* rdram, recomp_context* ctx, const recomp_context& start) {
    *ctx = start;
    play_update(rdram, ctx);
}

// Messages only go on when they're drawn, so they are, but the display lists forget about it
void draw_message(uint8_t* rdram, const recomp_context& start, uint32_t play) {
    constexpr uint32_t cursors[] = { 0x2B0, 0x2B4, 0x2C0, 0x2C4, 0x2D0, 0x2D4 };
    uint32_t graphics = (uint32_t)MEM_W(0, at(play));
    int32_t before[6];
    for (int i = 0; i < 6; i++) before[i] = MEM_W(0, at(graphics + cursors[i]));
    recomp_context c = start;
    c.r29 = ADD32(c.r29, -0x40);
    message_draw(rdram, &c);
    for (int i = 0; i < 6; i++) MEM_W(0, at(graphics + cursors[i])) = before[i];
}
} // namespace

// At the start of the game's update. Returns true if it ran that itself.
extern "C" int skip_update(uint8_t* rdram, recomp_context* ctx) {
    static bool inside = false;
    if (inside) return 0;
    uint32_t play = (uint32_t)ctx->r4;
    bool pressed = (MEM_HU(0, at(play + input_start + input_pressed)) & button_start) != 0;

    if (state == State::Off || state == State::Asked) {
        text_with_b(rdram, ctx);
        bool can = in_cutscene(rdram, play) && !changing_area(rdram, play);
        if (state == State::Asked && (!can || ++frames > question_frames)) {
            stop(rdram);
        }
        if (!can || !pressed || needs_player(message(rdram, ctx, play))) return 0;
        frames = 0;
        if (state == State::Off) {
            state = State::Asked;
            recompui::show_skip(false, "Press Start again to skip");
        } else {
            state = State::Covering;
            recompui::show_skip(true, "");
        }
        return 0;
    }
    if (state == State::Covering) {
        if (++frames < cover_frames) return 0;
        state = State::Skipping;
        idle = 0;
        began = Clock::now();
        ut::hitch_note("skipping a cutscene");
    }

    inside = true;
    recomp_context start = *ctx;
    set_rate(rdram, 3); // the speed of animations depends on it
    for (int i = 0; i < steps; i++) {
        int text = message(rdram, &start, play);
        if (needs_player(text) || std::chrono::duration<float>(Clock::now() - began).count() > longest) {
            if (i == 0) step(rdram, ctx, start);
            stop(rdram);
            break;
        }
        static bool odd = false;
        odd = !odd;
        clear_input(rdram, play, text != 0 && odd ? button_b | button_a : 0);
        step(rdram, ctx, start);
        if (MEM_W(0, at(play + play_running)) == 0) break; // a new area is next
        idle = in_cutscene(rdram, play) || changing_area(rdram, play) ? 0 : idle + 1;
        if (idle >= idle_steps) {
            clear_input(rdram, play, 0);
            stop(rdram);
            break;
        }
        if (i + 1 < steps && message(rdram, &start, play) != 0) draw_message(rdram, start, play);
    }
    if (state == State::Skipping) set_rate(rdram, 1); // don't wait for the screen
    inside = false;
    return 1;
}

// At the start of what plays a sound. Hundreds of them at once aren't nice.
extern "C" int skip_sound(void) { return state == State::Skipping; }
