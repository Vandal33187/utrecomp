// Text boxes with B held down. One press of B only finishes the text or goes to the next box, as in the original game. With
// the setting on, holding it keeps pressing, except for questions and what's played on the ocarina.
//
// It's the same file in every port, except for the names right below.

#include <cstdint>

#include "recomp.h"

// @game
#define message_state func_800ECA88
constexpr uint32_t play_message = 0x20D8;
// @end

extern "C" {
int hold_b_for_text(void); // the setting
recomp_func_t message_state; // (message context)
}

// At the start of the game's update, 20 times a second
extern "C" void text_with_b(uint8_t* rdram, const recomp_context* ctx) {
    constexpr int input_held = 0x14, input_pressed = 0x20, button_b = 0x4000;
    constexpr int first = 6, every = 3; // updates until it goes on by itself, and between two presses
    constexpr int choice = 4, song_done = 7, last_ocarina = 9;
    static int held = 0;
    const gpr play = ctx->r4;
    if (!hold_b_for_text() || !(MEM_HU(input_held, play) & button_b)) {
        held = 0;
        return;
    }
    recomp_context c = *ctx;
    c.r29 = ADD32(c.r29, -0x40);
    c.r4 = ADD32(play, play_message);
    message_state(rdram, &c);
    const int state = (int)c.r2;
    if (state == 0 || state == choice || (state >= song_done && state <= last_ocarina)) {
        held = 0;
        return;
    }
    if (++held >= first && (held - first) % every == 0) MEM_H(input_pressed, play) = MEM_HU(input_pressed, play) | button_b;
}

// Ultimate Trial only goes to the next box with A and C up, the hack took B out. It counts again with the setting on. The hooks
// are where the game looks at what's pressed.
extern "C" int text_buttons(uint8_t* rdram, const recomp_context* ctx, gpr play, int pressed) {
    constexpr int button_a = 0x8000, button_b = 0x4000, choice = 4;
    if (!hold_b_for_text() || !(pressed & button_b)) return pressed;
    recomp_context c = *ctx;
    c.r29 = ADD32(c.r29, -0x40);
    c.r4 = ADD32(play, play_message);
    message_state(rdram, &c);
    return (int)c.r2 == choice ? pressed : pressed | button_a;
}
