// Items and equipment on the D-pad and on ten extra buttons, numbered 1 to 9 and 0. On the item and equipment pages of the
// pause menu one of these takes what's under the cursor, the same way the C buttons do. The same one again takes it off.
//
// The game only knows three item buttons. While Link updates, these items stand in for C buttons that aren't
// needed right then, and everything is put back afterwards. So the game's own code does all the work, and the HUD, the
// menu and the save never see it. What's allowed where is asked from the game the same way. Equipment is put on right away.
//
// The hooks are in the game's file in tools/recomp. All the ports have the same file, except for what's right below.

#include <algorithm>
#include <iterator>
#include <cmath>
#include <cstdint>

#include "recomp.h"

// @game
#define link_update ovl_player_actor_80845334
#define magic_update func_80079668
#define item_to_action ovl_player_actor_8082E658
#define set_allowed func_80075954
#define load_item_icon func_80076E64
#define draw_item_icon func_8007B89C
#define draw_ammo_count func_8007BAD0
#define draw_texture_ia8 func_80076718
#define draw_quad_ia8 ovl_kaleido_scope_8081C1E0
#define load_from_rom func_80001814
#define play_sound func_800DB72C
#define change_gear func_8008B280
#define show_gear func_80082DA8
#define in_cutscene func_80082AE8
extern "C" int dpad_mode(void); // the setting: 0 the hack's own D-pad, 1 items, 2 items and the hack's menus when held down
constexpr uint32_t dpad_menu = 0x8010B338, message_mode = 0x103DC; // which of its menus is open, and in play, whether there's text
constexpr int menu_types[4] = { 0, 3, 1, 2 }; // up, down, left, right: swords, boots, shields, tunics
constexpr int hold_frames = 6; // of 20 a second
constexpr int pad_x = 282, pad_y = 90;
constexpr bool masks_come_off = true; // when they aren't on a button
constexpr int first_mask_action = 0x3C + 1;
constexpr uint32_t save = 0x80149D90;
constexpr uint32_t save_items = save + 0x56, save_slots = save + 0x5A, save_inventory = save + 0x60;
constexpr uint32_t save_status = save + 0xAD0; // five of them, then what fades the HUD, 14 bytes together
constexpr uint32_t save_game_mode = save + 0xA4C;
// Kept in the save, in the word of each scene's flags that nothing uses: the scene for each four places, the next one is for
// the other age
constexpr uint32_t save_scenes = save + 0x9C;
constexpr int place_scenes[4] = { 8, 76, 2, 4 }; // 6 has the lost hearts; 0, 1 and 5 are for add-ons
constexpr uint32_t registers = 0x8014A8C0;
constexpr uint32_t play_alphas = 0x104F0 + 0x24C, pause_menu = 0x10768;
constexpr uint32_t player_held_button = 0x154, player_action = 0x158, player_mask = 0x163;
constexpr uint32_t icon_rom = 0x80F000;
constexpr uint32_t sound_position[3] = { 0x8011940C, 0x80119418, 0x80119424 }; // and frequency and volume, and reverb
constexpr int arrow_items[] = { 0x2B, 0x04, 0x0D, 0x15 }, item_bow_fire = 0x3A; // with these arrows on the bow, in this order
constexpr int item_sold_out = 0x2F;
constexpr int kept_items[] = { 0x11, 7 }; // the Eye of Truth goes off and the other spell costs more when not on a C button
constexpr uint32_t save_worn = save + 0x5E, save_owned = save_inventory + 0x28, save_health = save + 0x30;
constexpr uint32_t save_biggoron = save + 0x3D, save_sword_health = save + 0x36, save_swordless = save + 0x9BE;
constexpr uint32_t cutscene_state = 0x1D68; // in play, if in_cutscene leaves it out
constexpr int item_sword = 0x3E, item_broken_sword = 0x58;
constexpr bool shields_swapped = true; // the first two pictures
// @end

namespace host {
uint32_t take_item_buttons(); // held: 1 to 9 and 0, and from bit 16 what was pressed since the last time
void set_item_buttons(uint32_t used); // which of them have something, they don't do anything else then
}

extern "C" {
int show_extra_items(void); // the setting
recomp_func_t link_update; // (player, play)
recomp_func_t magic_update; // (play)
recomp_func_t item_to_action; // (item)
recomp_func_t set_allowed; // (play), sets which buttons can be used
recomp_func_t load_item_icon; // (play, button)
recomp_func_t draw_item_icon; // (play, texture, button)
recomp_func_t draw_ammo_count; // (play, button, alpha)
recomp_func_t draw_quad_ia8; // (list, texture, width, height, first vertex)
recomp_func_t draw_texture_ia8; // (list, texture, width, height, left, top, width, height, dsdx, dtdy)
recomp_func_t load_from_rom; // (to, from, size), and in some a file name and line
recomp_func_t play_sound; // (id, position, token, frequency, volume, reverb)
recomp_func_t change_gear; // (type, value), in the save
recomp_func_t show_gear; // (play, player), what's in the save
recomp_func_t in_cutscene; // (play)
}

namespace {
constexpr uint32_t save_age = save + 0x4;
constexpr uint32_t play_player = 0x1C40, play_frame = 0x9C, input_held = 0x14, input_pressed = 0x20;

constexpr int item_buttons = 0x4007, c_buttons[4] = { 0, 0x2, 0x4, 0x1 };
constexpr int dpad_buttons[4] = { 0x800, 0x400, 0x200, 0x100 }; // up, down, left, right
constexpr int first_extra = 4, extras = 10, places = first_extra + extras; // the D-pad's, then 1 to 9 and 0
int first_place() { return dpad_mode() != 0 ? 0 : first_extra; }
constexpr int all_extras = (1 << extras) - 1;

constexpr int none = 0xFF, disabled = 0xFF, slot_bow = 3;
constexpr int item_bow = 0x03, num_arrows = sizeof(arrow_items) / sizeof(int);
constexpr int sound_decide = 0x4808, sound_error = 0x4806, sound_put_on = 0x877;
constexpr int gear_sword = 0, gear_tunic = 2, gear_types = 4, gear_code = 25; // swords, shields, tunics, boots, with three of each

// Between the game's memory and the mods': textures
constexpr uint32_t icons = 0x80F80000, icon_size = 0x1000, plate = icons + (places + first_extra) * 2 * icon_size,
                   slot_plate = plate + 0x400, digits = plate + 0x800, frames = digits + (extras + first_extra) * 0x100, labels = frames + places * 0x100;
constexpr uint32_t memory_size = 0x80000318;

gpr at(uint32_t address) { return (gpr)(int32_t)address; }
#define U8(a) MEM_BU(0, at(a))
#define S8(a) MEM_B(0, at(a))
#define U16(a) MEM_HU(0, at(a))
#define S16(a) MEM_H(0, at(a))
#define W32(a) MEM_W(0, at(a))

struct Call { // of a game function, from a hook
    uint8_t* rdram;
    recomp_context c;
    Call(uint8_t* rdram, const recomp_context* ctx) : rdram(rdram), c(*ctx) { c.r29 = ADD32(c.r29, -0x60); }
    Call& args(gpr a0 = 0, gpr a1 = 0, gpr a2 = 0, gpr a3 = 0) {
        c.r4 = a0;
        c.r5 = a1;
        c.r6 = a2;
        c.r7 = a3;
        return *this;
    }
    Call& stack(int offset, int32_t value) {
        MEM_W(offset, c.r29) = value;
        return *this;
    }
    gpr run(recomp_func_t* f) {
        f(rdram, &c);
        return c.r2;
    }
};

// ---- what's on them ----

uint32_t stored(uint8_t* rdram, int d) {
    // 5 to 0 were the only ones at first and are still where they were
    int index = d < first_extra ? d : d < first_extra + 4 ? d + 8 : d - 4;
    return save_scenes + (place_scenes[index / 4] + (W32(save_age) != 0 ? 0 : 1)) * 0x1C + 0x10 + index % 4;
}

// Equipment: which type from gear_code on, and in the upper bits which of the three
bool is_gear(int code) { return (code & 31) >= gear_code && (code & 31) < gear_code + gear_types && (code >> 5) >= 1 && (code >> 5) <= 3; }
int gear_type(int code) { return (code & 31) - gear_code; }
bool owned(uint8_t* rdram, int type, int value) { return value > 0 && (U16(save_owned) >> (type * 4 + value - 1) & 1); }
int worn(uint8_t* rdram, int type) { return U16(save_worn) >> (type * 4) & 15; }

// 0 is nothing, otherwise the inventory slot + 1, and in the upper bits which magic arrows are on the bow
int code_at(uint8_t* rdram, int d) {
    if (d < first_place()) return 0;
    int code = U8(stored(rdram, d));
    if (is_gear(code)) return code;
    int slot = (code & 31) - 1;
    return slot < 0 || slot >= 24 || ((code >> 5) != 0 && ((code >> 5) > num_arrows || slot != slot_bow)) ? 0 : code;
}
int slot_of(int code) { return code == 0 ? none : (code & 31) - 1; }

int item_of(uint8_t* rdram, int code) {
    if (code == 0 || is_gear(code)) return none;
    int item = U8(save_inventory + slot_of(code));
    return item == item_bow && (code >> 5) != 0 ? item_bow_fire + (code >> 5) - 1 : item;
}
int code_of(int item, int slot) {
    if (item >= 0xF0 || slot >= 24) return 0;
    bool arrows = item >= item_bow_fire && item < item_bow_fire + num_arrows;
    return (slot + 1) | (arrows ? (item - item_bow_fire + 1) << 5 : 0);
}

int statuses[places] = {}; // like the game's for its buttons, whether the item can be used right now
int c_status_before[3] = {};

int item_at(uint8_t* rdram, int d) { return item_of(rdram, code_at(rdram, d)); }

// also with equipment, which the C buttons never get to see
int shown_at(uint8_t* rdram, int d) {
    int code = code_at(rdram, d);
    if (!is_gear(code)) return item_of(rdram, code);
    int type = gear_type(code), value = code >> 5;
    if (!owned(rdram, type, value)) return none; // a shield can burn
    int item = type * 3 + value - 1;
    if (shields_swapped && (item == 3 || item == 4)) item = 7 - item;
    return item_sword + item;
}

bool any(uint8_t* rdram, int first = 0, int end = places) {
    for (int d = first; d < end; d++) {
        if (item_at(rdram, d) != none) return true;
    }
    return false;
}

bool any_shown(uint8_t* rdram, int first = 0, int end = places) {
    for (int d = first; d < end; d++) {
        if (shown_at(rdram, d) != none) return true;
    }
    return false;
}

struct Presses { // a bit for each place
    int held, pressed;
};
// The N64 controller has no bits left for the extra buttons, so they don't come with the game's input
// While choosing items none of the buttons for them do anything else. C up is one of those things, and opens the options in
// Ultimate Trial's pause menu.
struct Pad {
    int held = 0, pressed = 0; // for the items
    int menu = 0; // buttons the hack's own D-pad gets to see
    bool own = false; // it's the one that is drawn
} pad;

bool same_action(uint8_t* rdram, recomp_context* ctx, int item, int action) {
    return item < 0xFE && (int)(int32_t)Call(rdram, ctx).args(item).run(item_to_action) == action;
}

// Who gets the D-pad in this frame. With both, a short press is for the item, when it's let go, and a long one opens the menu.
// Nothing has to be waited for if there's only one of them, or if Link has the item out already, to aim with it.
void read_pad(uint8_t* rdram, recomp_context* ctx, uint32_t play) {
    static uint32_t frame_before = 0;
    enum { idle, waiting, item, menu };
    static int state[4] = {}, since[4] = {};
    uint32_t frame = (uint32_t)W32(play + play_frame);
    if (frame == frame_before) return;
    frame_before = frame;
    int held = U16(play + input_held), pressed = U16(play + input_pressed), mode = dpad_mode();
    bool paused = U16(play + pause_menu + 0x1D4) != 0, both = mode == 2 && W32(save_age) == 0 && !paused; // a child has no menus
    pad = {};
    if (mode == 0) return;
    if (!both) U8(dpad_menu) = 0;
    pad.own = both && U8(dpad_menu) != 0;
    uint32_t player = (uint32_t)W32(play + play_player);
    for (int d = 0; d < 4; d++) {
        bool down = held & dpad_buttons[d], start = pressed & dpad_buttons[d];
        if (start) {
            int action = player != 0 ? S8(player + player_action) : 0, there = shown_at(rdram, d);
            state[d] = !both ? item : pad.own || there == none ? menu : waiting;
            if (state[d] == waiting && action >= 2 && same_action(rdram, ctx, item_at(rdram, d), action)) state[d] = item;
            since[d] = 0;
            if (state[d] == item) pad.pressed |= 1 << d;
            if (state[d] == menu) pad.menu |= dpad_buttons[d];
        } else if (state[d] == waiting) {
            if (paused || pad.own) {
                state[d] = idle;
            } else if (!down) {
                pad.pressed |= 1 << d;
                pad.held |= 1 << d;
            } else if (++since[d] >= hold_frames) {
                pad.menu |= dpad_buttons[d];
                state[d] = menu;
            }
        }
        if (down && state[d] == item) pad.held |= 1 << d;
        if (!down) state[d] = idle;
    }
    if (pad.menu != 0) pad.own = true;
}

Presses read_presses(uint8_t* rdram, recomp_context* ctx, uint32_t play, bool choosing = false) {
    static uint32_t frame_before = 0;
    static int back_held = 0, back_pressed = 0;
    uint32_t frame = (uint32_t)W32(play + play_frame);
    if (frame != frame_before) {
        uint32_t back = host::take_item_buttons();
        back_held = back & all_extras;
        back_pressed = frame - frame_before <= 2 ? back >> 16 & all_extras : 0; // not what was pressed when nobody asked
        frame_before = frame;
        uint32_t used = 0;
        for (int d = first_extra; d < places; d++) used |= (shown_at(rdram, d) != none ? 1u : 0u) << (d - first_extra);
        host::set_item_buttons(choosing ? all_extras : used);
    }
    Presses p{ back_held << first_extra, back_pressed << first_extra };
    read_pad(rdram, ctx, play);
    p.held |= pad.held;
    p.pressed |= pad.pressed;
    return p;
}

// ---- using them ----

struct Swap {
    int direction = -1; // -1 while the C button is itself
    int item, slot, status, inventory; // the C button's
    int shown;
} swaps[4];

void put(uint8_t* rdram, int button, int d) {
    Swap& s = swaps[button];
    s.direction = d;
    s.item = U8(save_items + button);
    s.slot = U8(save_slots + button - 1);
    s.status = U8(save_status + button);
    s.inventory = s.slot < 24 ? U8(save_inventory + s.slot) : none;
    s.shown = item_at(rdram, d);
    U8(save_items + button) = s.shown;
    U8(save_slots + button - 1) = slot_of(code_at(rdram, d));
    U8(save_status + button) = statuses[d];
}

int button_with(int d) {
    for (int b = 1; b < 4; b++) {
        if (swaps[b].direction == d) return b;
    }
    return 0;
}

void before_link(uint8_t* rdram, recomp_context* ctx, uint32_t player, uint32_t play, Presses on) {
    for (Swap& s : swaps) s.direction = -1;
    int held_button = U8(player + player_held_button);
    int held = held_button >= 4 && held_button < 4 + places ? held_button - 4 : -1;
    if (held >= 0 && held < first_place()) held = -1;
    int pressed_bits = U16(play + input_pressed), held_bits = U16(play + input_held);

    int pressed = -1;
    if ((pressed_bits & item_buttons) == 0) {
        for (int d = 0; d < places && pressed < 0; d++) {
            if ((on.pressed >> d & 1) && statuses[d] != disabled && item_at(rdram, d) != none) pressed = d;
        }
    }
    bool holding = pressed < 0 && held >= 0 && (on.held >> held & 1) && (pressed_bits & item_buttons) == 0;

    // The C buttons that have to stay what they are: pressed, or with the item or mask Link has
    int action = S8(player + player_action), mask = U8(player + player_mask);
    int mask_action = first_mask_action - 1 + mask;
    bool action_found = action < 2, mask_found = !masks_come_off || mask == 0;
    bool keep[4] = {}, keep_mask[4] = {};
    if (!action_found && same_action(rdram, ctx, U8(save_items), action)) action_found = true;
    for (int b = 1; b < 4; b++) {
        int item = U8(save_items + b);
        if (pressed < 0 && !holding && ((pressed_bits | held_bits) & c_buttons[b])) keep[b] = true;
        if (action >= 2 && U8(save_status + b) != disabled && same_action(rdram, ctx, item, action)) keep[b] = action_found = true;
        if (masks_come_off && mask != 0 && same_action(rdram, ctx, item, mask_action)) keep_mask[b] = mask_found = true;
    }
    auto place = [&](int d) {
        if (int b = button_with(d)) return b;
        for (int pass = 0; pass < 3; pass++) {
            for (int b = 3; b > 0; b--) {
                if (swaps[b].direction >= 0 || (pass < 2 && keep_mask[b]) || (pass < 1 && keep[b])) continue;
                put(rdram, b, d);
                return b;
            }
        }
        return 0;
    };

    if (held >= 0) U8(player + player_held_button) = place(held);
    int use = pressed >= 0 ? pressed : holding ? held : -1;
    if (use >= 0) {
        int bit = c_buttons[place(use)];
        U16(play + input_held) = (held_bits & ~item_buttons) | bit;
        U16(play + input_pressed) = (pressed_bits & ~item_buttons) | (pressed >= 0 ? bit : 0);
    }
    for (int d = 0; d < places; d++) {
        int item = item_at(rdram, d);
        if (item == none) continue;
        if (!action_found && statuses[d] != disabled && same_action(rdram, ctx, item, action)) {
            action_found = true;
            place(d);
        }
        if (!mask_found && same_action(rdram, ctx, item, mask_action)) {
            mask_found = true;
            place(d);
        }
    }
}

void after_link(uint8_t* rdram, recomp_context* ctx, uint32_t player, uint32_t play, int held_bits, int pressed_bits) {
    U16(play + input_held) = held_bits;
    U16(play + input_pressed) = pressed_bits;
    int held_button = U8(player + player_held_button);
    if (held_button > 0 && held_button < 4 && swaps[held_button].direction >= 0) {
        U8(player + player_held_button) = 4 + swaps[held_button].direction;
    }
    for (int b = 1; b < 4; b++) {
        Swap& s = swaps[b];
        if (s.direction < 0) continue;
        int now = U8(save_items + b);
        // the C button's item may have become another one meanwhile, a better hookshot for example
        int inventory = s.slot < 24 ? U8(save_inventory + s.slot) : none;
        if (inventory != s.inventory && s.item == s.inventory) s.item = inventory;
        U8(save_items + b) = s.item;
        U8(save_slots + b - 1) = s.slot;
        U8(save_status + b) = s.status;
        if ((now != s.shown || inventory != s.inventory) && s.item < 0xF0) { // the game loaded another picture for it
            Call(rdram, ctx).args(at(play), b).run(load_item_icon);
        }
        s.direction = -1;
    }
}

// ---- equipment ----

void sound(uint8_t* rdram, recomp_context* ctx, int id) {
    Call(rdram, ctx).args(id, at(sound_position[0]), 4, at(sound_position[1])).stack(0x10, (int32_t)sound_position[1])
        .stack(0x14, (int32_t)sound_position[2]).run(play_sound);
}

// Puts it on, or what was worn before if it's on already. The same as the game's equipment page does.
void put_on(uint8_t* rdram, recomp_context* ctx, uint32_t player, uint32_t play, int code) {
    static int before[gear_types] = {};
    int type = gear_type(code), value = code >> 5, now = worn(rdram, type);
    if (message_mode != 0 && U8(play + message_mode) != 0) return;
    if (S16(save_health) <= 0 || (cutscene_state != 0 && U8(play + cutscene_state) != 0) || (int32_t)Call(rdram, ctx).args(at(play)).run(in_cutscene) != 0) return;
    if (now == value) {
        value = before[type] != now && owned(rdram, type, before[type]) ? before[type] : type >= gear_tunic ? 1 : 0;
    }
    int button = U8(save_items); // B has something else in some minigames and while riding
    bool sword_there = button == none || button == item_broken_sword || (button >= item_sword && button < item_sword + 3);
    if (value == now || !owned(rdram, type, value) || (type == gear_sword && !sword_there)) {
        sound(rdram, ctx, sound_error);
        return;
    }
    before[type] = now;
    Call(rdram, ctx).args(type, value).run(change_gear);
    if (type == gear_sword) {
        int item = item_sword + value - 1;
        U16(save_swordless) = 0;
        if (value == 3 && U8(save_biggoron) != 0) {
            U16(save_sword_health) = 8;
        } else if (value == 3 && (U16(save_owned) & 8)) { // the Giant's Knife broke
            item = item_broken_sword;
        }
        U8(save_items) = item;
        Call(rdram, ctx).args(at(play), 0).run(load_item_icon);
    }
    Call(rdram, ctx).args(at(play), at(player)).run(show_gear);
    sound(rdram, ctx, sound_put_on);
}

// ---- where they can be used ----

struct Buttons {
    uint8_t items[8], status[14];
};
Buttons read_buttons(uint8_t* rdram) {
    Buttons b;
    for (int i = 0; i < 8; i++) b.items[i] = U8(save_items + i);
    for (int i = 0; i < 14; i++) b.status[i] = U8(save_status + i);
    return b;
}
void write_buttons(uint8_t* rdram, const Buttons& b) {
    for (int i = 0; i < 8; i++) U8(save_items + i) = b.items[i];
    for (int i = 0; i < 14; i++) U8(save_status + i) = b.status[i];
}

// ---- the picture ----

uint32_t icon_of(uint8_t* rdram, recomp_context* ctx, int d, int item) {
    static int loaded[places + first_extra][2] = {}; // item + 1
    static int current[places + first_extra] = {};
    int& c = current[d];
    if (loaded[d][c] != item + 1) c ^= 1; // the last one may still be drawn
    uint32_t to = icons + (d * 2 + c) * icon_size;
    if (loaded[d][c] != item + 1) {
        int32_t size = W32(memory_size); // the game doesn't load anything past it
        W32(memory_size) = 0x1000000;
        Call(rdram, ctx).args(at(to), at(icon_rom + item * icon_size), icon_size).stack(0x10, 0).run(load_from_rom);
        W32(memory_size) = size;
        loaded[d][c] = item + 1;
    }
    return to;
}

// Brightness and alpha with 4 bits each: a cross, a square for one of the extra ones (32x32), and the numbers (16x16)
void make_plates(uint8_t* rdram) {
    static bool made = false;
    if (made) return;
    made = true;
    auto outside = [](float a, float b, float half_a, float half_b) { // of a bar with rounded ends, in pixels
        float dx = std::max(std::fabs(a) - (half_a - 3.0f), 0.0f), dy = std::max(std::fabs(b) - (half_b - 3.0f), 0.0f);
        return std::hypot(dx, dy) - 3.0f;
    };
    auto set = [&](uint32_t to, int x, int y, float edge) {
        float alpha = std::clamp(0.5f - edge, 0.0f, 1.0f);
        float light = edge > -1.6f ? 0.45f : 0.8f - 0.01f * (x + y - 31);
        int i = std::clamp((int)std::lround(light * 15), 0, 15), a = (int)std::lround(alpha * 15);
        U8(to + y * 32 + x) = i << 4 | a;
    };
    for (int y = 0; y < 32; y++) {
        for (int x = 0; x < 32; x++) {
            float px = x - 15.5f, py = y - 15.5f;
            set(plate, x, y, std::min(outside(px, py, 15.5f, 5.5f), outside(py, px, 15.5f, 5.5f)));
            set(slot_plate, x, y, outside(px, py, 15.5f, 15.5f));
        }
    }
    // 1 to 9 and 0, five rows of three
    constexpr uint16_t shapes[extras] = { 026227, 071747, 071717, 055711, 074717, 074757, 071111, 075757, 075717, 075557 };
    for (int n = 0; n < extras; n++) {
        auto filled = [&](int x, int y) { // each part is 3x2 pixels
            if (x < 3 || y < 3 || x >= 12 || y >= 13) return false;
            return (shapes[n] >> (14 - ((y - 3) / 2 * 3 + (x - 3) / 3)) & 1) != 0;
        };
        for (int y = 0; y < 16; y++) {
            for (int x = 0; x < 16; x++) {
                bool near = false;
                for (int i = 0; i < 25; i++) near = near || filled(x + i % 5 - 2, y + i / 5 - 2);
                U8(digits + n * 0x100 + y * 16 + x) = filled(x, y) ? 0xFF : near ? 0x0F : 0;
            }
        }
    }
    for (int d = 0; d < first_extra; d++) { // arrows for the D-pad
        auto filled = [&](int x, int y) {
            int along = d == 0 ? y : d == 1 ? 15 - y : d == 2 ? x : 15 - x, across = d < 2 ? x : y;
            return along >= 4 && along <= 11 && std::abs(across * 2 - 15) <= (along - 3) * 1.5f;
        };
        for (int y = 0; y < 16; y++) {
            for (int x = 0; x < 16; x++) {
                bool near = false;
                for (int i = 0; i < 25; i++) near = near || filled(x + i % 5 - 2, y + i / 5 - 2);
                U8(digits + (extras + d) * 0x100 + y * 16 + x) = filled(x, y) ? 0xFF : near ? 0x0F : 0;
            }
        }
    }
}

struct Out { // to the overlay display list
    uint8_t* rdram;
    uint32_t cursor;
    void put(uint32_t w0, uint32_t w1) {
        uint32_t to = (uint32_t)W32(cursor);
        W32(to) = (int32_t)w0;
        W32(to + 4) = (int32_t)w1;
        W32(cursor) = (int32_t)(to + 8);
    }
};

uint32_t game_register(uint8_t* rdram, int group, int index) {
    return (uint32_t)W32(registers) + 0x14 + (group * 96 + index) * 2;
}

void draw(uint8_t* rdram, recomp_context* ctx, uint32_t play) {
    auto menu_picture = [&](int d) { // what's worn of what the menu there has
        int type = menu_types[d], value = worn(rdram, type);
        return value >= 1 && value <= 3 ? item_sword + (shields_swapped && type == 1 && value < 3 ? 5 - value : type * 3 + value - 1) : none;
    };
    // On the D-pad, what's worn where there's no item and the hack's menu opens
    const bool on_pad = dpad_mode() != 0 && !pad.own, menus = dpad_mode() == 2 && W32(save_age) == 0;
    auto picture = [&](int d) {
        if (d < first_extra ? !on_pad : !show_extra_items()) return none;
        int item = shown_at(rdram, d);
        if (d >= first_extra || item != none || !menus) return item;
        return menu_picture(d);
    };
    bool pad_there = false, there = false;
    for (int d = 0; d < places; d++) {
        if (picture(d) == none) continue;
        there = true;
        if (d < first_extra) pad_there = true;
    }
    if (W32(save_game_mode) != 0 || !there) return;
    if (U16(play + pause_menu + 0x1D4) != 0) return; // the pause menu has the numbers on the items themselves
    // The C buttons' brightness, without what's darker because it can't be used
    int alpha = 0;
    for (int b = 1; b < 4; b++) {
        int a = U16(play + play_alphas + b * 2);
        if (U8(save_status + b) == disabled) a = std::min(a * 255 / 70, 255);
        alpha = std::max(alpha, std::min(a, 255));
    }
    if (alpha == 0) return;
    make_plates(rdram);

    constexpr int x = pad_x, y = pad_y, size = 16; // of the D-pad
    constexpr int bar_y = 229, bar_step = 19; // the extra ones, in a row in the middle at the bottom
    int count = 0;
    for (int d = first_extra; d < places; d++) count += picture(d) != none;
    Out out{ rdram, (uint32_t)W32(play) + 0x2B0 };
    auto draw_part = [&](uint32_t texture, int from, int to, int left, int top, uint32_t color) {
        out.put(0xE7000000, 0);
        out.put(0xFC119623, 0xFF2FFFFF); // texture times color
        out.put(0xFA000000, color);
        int step = (from << 10) / to;
        gpr end = Call(rdram, ctx).args(W32(out.cursor), at(texture), from, from).stack(0x10, left).stack(0x14, top)
            .stack(0x18, to).stack(0x1C, to).stack(0x20, step).stack(0x24, step).run(draw_texture_ia8);
        W32(out.cursor) = (int32_t)end;
    };
    uint32_t plate_color = 0x78787800 | (alpha * 3 / 4);
    if (pad_there) draw_part(plate, 32, 32, x - 16, y - 16, plate_color);

    // The game's functions for the C right button, with another place and item
    uint32_t spots[6] = { game_register(rdram, 10, 85), game_register(rdram, 10, 89), game_register(rdram, 10, 93),
                           game_register(rdram, 20, 79), game_register(rdram, 20, 67), game_register(rdram, 20, 71) };
    int before[6], item_before = U8(save_items + 3);
    for (int i = 0; i < 6; i++) before[i] = S16(spots[i]);
    constexpr int offsets[first_extra][2] = { { 0, -14 }, { 0, 14 }, { -14, 0 }, { 14, 0 } };
    int bar_x = 160 - (count * bar_step) / 2;
    for (int d = 0; d < places; d++) {
        int item = picture(d);
        if (item >= 0xF0) continue;
        bool extra = d >= first_extra, gear = item_at(rdram, d) == none;
        int left = extra ? bar_x + 1 : x - size / 2 + offsets[d][0], top = extra ? bar_y - size / 2 : y - size / 2 + offsets[d][1];
        if (extra) {
            draw_part(slot_plate, 32, 18, left - 1, top - 1, plate_color);
            bar_x += bar_step;
        }
        int now[6] = { left, top, 1 << 10, size, left + 1, top + 9 };
        for (int i = 0; i < 6; i++) S16(spots[i]) = now[i];
        U8(save_items + 3) = item;
        int a = !gear && statuses[d] == disabled ? std::min(alpha, 70) : alpha;
        out.put(0xE7000000, 0);
        out.put(0xFA000000, 0xFFFFFF00 | a);
        out.put(0xFC119623, 0xFF2FFFFF);
        Call(rdram, ctx).args(at(play), at(icon_of(rdram, ctx, d, item)), 3).run(draw_item_icon);
        out.put(0xE7000000, 0);
        out.put(0xFC309661, 0x552EFF7F); // color from the primitive, shape from the texture
        if (!gear) Call(rdram, ctx).args(at(play), 3, a).run(draw_ammo_count);
        if (extra) draw_part(digits + (d - first_extra) * 0x100, 16, 8, left - 2, top - 3, 0xFFFFFF00 | alpha);
    }
    // The hack's menus have a small picture further out than the item, on the same arm of the cross
    constexpr int small = 11, outside[first_extra][2] = { { -5, -32 }, { -5, 23 }, { -32, -5 }, { 21, -5 } };
    for (int d = 0; d < first_extra && on_pad && menus; d++) {
        int item = menu_picture(d);
        if (item == none || shown_at(rdram, d) == none) continue;
        int now[6] = { x + outside[d][0], y + outside[d][1], (16 << 10) / small, small, 0, 0 };
        for (int i = 0; i < 4; i++) S16(spots[i]) = now[i];
        U8(save_items + 3) = item;
        out.put(0xE7000000, 0);
        out.put(0xFA000000, 0xFFFFFF00 | alpha);
        out.put(0xFC119623, 0xFF2FFFFF);
        Call(rdram, ctx).args(at(play), at(icon_of(rdram, ctx, places + d, item)), 3).run(draw_item_icon);
    }
    out.put(0xE7000000, 0);
    for (int i = 0; i < 6; i++) S16(spots[i]) = before[i];
    U8(save_items + 3) = item_before;
}

// ---- the pause menu ----

int c_code(uint8_t* rdram, int button) { return code_of(U8(save_items + button), U8(save_slots + button - 1)); }

void set_c(uint8_t* rdram, recomp_context* ctx, uint32_t play, int button, int code) {
    int item = item_of(rdram, code);
    U8(save_items + button) = item;
    U8(save_slots + button - 1) = item == none ? none : slot_of(code);
    if (item < 0xF0) Call(rdram, ctx).args(at(play), button).run(load_item_icon);
}

// The one pressed while the menu is open and idle on this page with the cursor on something, otherwise places
int chosen_place(uint8_t* rdram, recomp_context* ctx, uint32_t play, int page) {
    uint32_t menu = play + pause_menu;
    bool idle = U16(menu + 0x1D4) == 6 && U16(menu + 0x1D6) == 0 && U16(menu + 0x1E4) == 0 && S16(menu + 0x238) == 0;
    int now = U16(menu + 0x1E8);
    int pressed = read_presses(rdram, ctx, play, idle && (now == 0 || now == 3)).pressed, d = 0;
    if (!idle || now != page || (U16(play + input_pressed) & 0x7)) return places;
    while (d < places && !(pressed >> d & 1)) d++;
    return d;
}

void assign(uint8_t* rdram, recomp_context* ctx, uint32_t play, int d, int code) {
    bool wrong_age = U16(play + pause_menu + 0x25E) == 1;
    if (code == 0 || wrong_age) {
        sound(rdram, ctx, sound_error);
        return;
    }
    // the arrows on the bow don't make it another thing
    auto same = [](int a, int b) { return is_gear(a) || is_gear(b) ? a == b : slot_of(a) == slot_of(b); };
    int old = code_at(rdram, d);
    if (old == code) {
        U8(stored(rdram, d)) = 0;
    } else {
        int back = same(old, code) ? 0 : old; // to where it was
        for (int other = first_place(); other < places; other++) {
            if (other != d && same(code_at(rdram, other), code)) U8(stored(rdram, other)) = back;
        }
        for (int b = 1; b < 4 && !is_gear(code); b++) {
            if (slot_of(c_code(rdram, b)) == slot_of(code)) set_c(rdram, ctx, play, b, is_gear(back) ? 0 : back);
        }
        U8(stored(rdram, d)) = code;
        statuses[d] = 0;
    }
    sound(rdram, ctx, sound_decide);
}

void item_page(uint8_t* rdram, recomp_context* ctx, uint32_t play) {
    // An item from here that was just put on a C button changes places with what was there, like between C buttons
    static int c_before[4] = {};
    static uint32_t frame_before = 0;
    uint32_t frame = (uint32_t)W32(play + play_frame);
    bool in_a_row = frame - frame_before <= 2;
    frame_before = frame;
    for (int b = 1; b < 4; b++) {
        int now = c_code(rdram, b);
        if (!in_a_row || now == 0 || now == c_before[b]) continue;
        for (int d = first_place(); d < places; d++) {
            if (slot_of(code_at(rdram, d)) != slot_of(now)) continue;
            int back = c_before[b];
            for (int other = 1; other < 4; other++) {
                if (slot_of(c_code(rdram, other)) == slot_of(back)) back = 0;
            }
            U8(stored(rdram, d)) = back;
        }
    }
    auto remember = [&] {
        for (int b = 1; b < 4; b++) c_before[b] = c_code(rdram, b);
    };
    remember();

    uint32_t menu = play + pause_menu;
    int d = chosen_place(rdram, ctx, play, 0);
    int slot = S16(menu + 0x218);
    if (d == places || slot < 0 || slot >= 24) return;
    int item = U8(save_inventory + slot);
    if (item == none) return;
    int code = code_of(item, slot);
    for (int arrows = 0; arrows < num_arrows; arrows++) { // magic ones go on the bow
        if (item != arrow_items[arrows]) continue;
        code = U8(save_inventory + slot_bow) == item_bow ? code_of(item_bow_fire + arrows, slot_bow) : 0;
    }
    if (item == item_sold_out) code = 0;
    assign(rdram, ctx, play, d, code);
    remember();
}

void gear_page(uint8_t* rdram, recomp_context* ctx, uint32_t play) {
    int d = chosen_place(rdram, ctx, play, 3);
    if (d == places) return;
    int value = S16(play + pause_menu + 0x228), type = S16(play + pause_menu + 0x232);
    if (type < 0 || type >= gear_types || value > 3) return;
    if (value > 0 && !owned(rdram, type, value)) return;
    assign(rdram, ctx, play, d, value > 0 ? (gear_code + type) | value << 5 : 0); // the first column is what's always carried
}

// The white frame around items that are on one of these, like the game's around those on C buttons, which it has just drawn
void draw_frames(uint8_t* rdram, recomp_context* ctx, uint32_t graphics, uint32_t menu) {
    static int next = 0;
    uint32_t to = frames + (next++ & 3) * places * 0x40; // the last ones may still be drawn
    uint32_t vertices = (uint32_t)W32(menu + 0x158), cursor = graphics + 0x2C0;
    constexpr uint32_t frame_texture = 0x02000E00;
    for (int d = first_place(); d < places; d++, to += 0x40) {
        int slot = slot_of(code_at(rdram, d));
        if (item_at(rdram, d) == none || slot < 0 || slot >= 24) continue;
        int left = S16(vertices + slot * 0x40) - 2, top = S16(vertices + slot * 0x40 + 2) + 2;
        for (int v = 0; v < 4; v++) {
            uint32_t vertex = to + v * 0x10;
            for (int i = 0; i < 16; i += 4) W32(vertex + i) = W32(vertices + slot * 0x40 + v * 0x10 + i);
            S16(vertex) = left + (v & 1 ? 32 : 0);
            S16(vertex + 2) = top - (v & 2 ? 32 : 0);
            S16(vertex + 8) = v & 1 ? 32 << 5 : 0;
            S16(vertex + 10) = v & 2 ? 32 << 5 : 0;
        }
        Out{ rdram, cursor }.put(0x01004008, to);
        gpr end = Call(rdram, ctx).args(W32(cursor), at(frame_texture), 32, 32).stack(0x10, 0).run(draw_quad_ia8);
        W32(cursor) = (int32_t)end;
    }
}

// The number in the corner of what's on one of the extra ones. Both pages' pictures are quads in the same order as the slots.
void draw_labels(uint8_t* rdram, recomp_context* ctx, uint32_t play, bool gear) {
    static int next = 0;
    make_plates(rdram);
    uint32_t to = labels + (next++ & 7) * places * 0x40; // the last ones may still be drawn
    uint32_t vertices = (uint32_t)W32(play + pause_menu + (gear ? 0x15C : 0x158));
    Out out{ rdram, (uint32_t)W32(play) + 0x2C0 };
    if (vertices == 0) return;
    for (int d = first_place(); d < places; d++, to += 0x40) {
        int code = code_at(rdram, d);
        if (shown_at(rdram, d) == none || is_gear(code) != gear) continue;
        uint32_t from = vertices + (gear ? gear_type(code) * 4 + (code >> 5) : slot_of(code)) * 0x40;
        int left = S16(from) - 1, top = S16(from + 2) + 1;
        for (int v = 0; v < 4; v++) {
            uint32_t vertex = to + v * 0x10;
            for (int i = 0; i < 16; i += 4) W32(vertex + i) = W32(from + v * 0x10 + i);
            S16(vertex) = left + (v & 1 ? 12 : 0);
            S16(vertex + 2) = top - (v & 2 ? 12 : 0);
            S16(vertex + 8) = v & 1 ? 16 << 5 : 0;
            S16(vertex + 10) = v & 2 ? 16 << 5 : 0;
        }
        out.put(0xE7000000, 0);
        out.put(0xFC119623, 0xFF2FFFFF);
        out.put(0xFA000000, 0xFFFFFF00 | (U16(play + pause_menu + 0x208) & 0xFF));
        out.put(0x01004008, to);
        gpr end = Call(rdram, ctx).args(W32(out.cursor), at(digits + (d < first_extra ? extras + d : d - first_extra) * 0x100), 16, 16).stack(0x10, 0).run(draw_quad_ia8);
        W32(out.cursor) = (int32_t)end;
    }
    out.put(0xE7000000, 0);
}
uint32_t page_play = 0; // the page functions' argument, for the hooks at their end
} // namespace

// The hooks. The first two are at the start of a function and return true if they ran it themselves.

extern "C" int dpad_link(uint8_t* rdram, recomp_context* ctx) {
    static bool inside = false;
    if (inside) return 0;
    uint32_t player = (uint32_t)ctx->r4, play = (uint32_t)ctx->r5;
    Presses on = read_presses(rdram, ctx, play);
    for (int d = first_place(); d < places; d++) {
        if (!(on.pressed >> d & 1) || !is_gear(code_at(rdram, d)) || shown_at(rdram, d) == none) continue;
        recomp_context c = *ctx;
        put_on(rdram, &c, player, play, code_at(rdram, d));
        break;
    }
    if (!any(rdram)) {
        if (U8(player + player_held_button) >= 4) U8(player + player_held_button) = 0;
        return 0;
    }
    inside = true;
    recomp_context start = *ctx;
    int held_bits = U16(play + input_held), pressed_bits = U16(play + input_pressed);
    before_link(rdram, &start, player, play, on);
    link_update(rdram, ctx);
    after_link(rdram, &start, player, play, held_bits, pressed_bits);
    inside = false;
    return 1;
}

extern "C" int dpad_allowed(uint8_t* rdram, recomp_context* ctx) {
    static bool inside = false;
    if (inside) return 0;
    if (!any(rdram)) {
        for (int& s : statuses) s = 0;
        return 0;
    }
    inside = true;
    recomp_context start = *ctx;
    Buttons before = read_buttons(rdram);
    // All of them set to the same by something else, a new area for example
    const uint8_t* c = before.status + 1;
    bool changed = c[0] != c_status_before[0] || c[1] != c_status_before[1] || c[2] != c_status_before[2];
    if (changed && c[0] == c[1] && c[1] == c[2]) {
        for (int& s : statuses) s = c[0];
    }
    set_allowed(rdram, ctx);
    Buttons after = read_buttons(rdram);
    for (int first = 0; first < places; first += 3) {
        write_buttons(rdram, before);
        for (int b = 1; b < 4; b++) {
            int d = first + b - 1;
            U8(save_items + b) = d < places ? item_at(rdram, d) : none;
            U8(save_status + b) = d < places ? statuses[d] : 0;
        }
        recomp_context again = start;
        set_allowed(rdram, &again);
        for (int b = 1; b < 4 && first + b - 1 < places; b++) statuses[first + b - 1] = U8(save_status + b);
    }
    write_buttons(rdram, after);
    for (int i = 0; i < 3; i++) c_status_before[i] = after.status[i + 1];
    inside = false;
    return 1;
}

// Looks for some items on the C buttons, so those with extra bindings are there meanwhile
extern "C" int dpad_magic(uint8_t* rdram, recomp_context* ctx) {
    static bool inside = false;
    if (inside) return 0;
    int before[4];
    for (int c = 1; c < 4; c++) before[c] = U8(save_items + c);
    bool changed = false;
    for (int item : kept_items) {
        bool bound = false, there = false;
        for (int d = first_place(); d < places; d++) bound |= item_at(rdram, d) == item;
        for (int c = 1; c < 4; c++) there |= U8(save_items + c) == item;
        for (int c = 1; c < 4 && bound && !there; c++) {
            int now = U8(save_items + c);
            if (std::find(std::begin(kept_items), std::end(kept_items), now) != std::end(kept_items)) continue;
            U8(save_items + c) = item;
            there = changed = true;
        }
    }
    if (!changed) return 0;
    inside = true;
    magic_update(rdram, ctx);
    for (int c = 1; c < 4; c++) U8(save_items + c) = before[c];
    inside = false;
    return 1;
}

// Around the hack's own D-pad. Returns true if it has nothing to do, otherwise it only sees what's meant for it.
extern "C" int dpad_own_menu(uint8_t* rdram, recomp_context* ctx, gpr play_address, int end) {
    static int pressed = -1;
    uint32_t play = (uint32_t)play_address;
    if (end != 0) {
        if (pressed >= 0) U16(play + input_pressed) = pressed;
        pressed = -1;
        return 0;
    }
    if (dpad_mode() == 0) return 0;
    read_pad(rdram, ctx, play);
    if (!pad.own) {
        W32(dpad_menu + 4) = 0; // it has seen the last press, the hack only forgets that itself while this isn't skipped
        return 1;
    }
    pressed = U16(play + input_pressed);
    U16(play + input_pressed) = (pressed & ~0xF00) | pad.menu;
    return 0;
}

extern "C" void dpad_draw(uint8_t* rdram, recomp_context* ctx, gpr play) { draw(rdram, ctx, (uint32_t)play); }

extern "C" void dpad_item_page(uint8_t* rdram, recomp_context* ctx) {
    page_play = (uint32_t)ctx->r4;
    item_page(rdram, ctx, page_play);
}

extern "C" void dpad_gear_page(uint8_t* rdram, recomp_context* ctx) {
    page_play = (uint32_t)ctx->r4;
    gear_page(rdram, ctx, page_play);
}

extern "C" void dpad_labels(uint8_t* rdram, recomp_context* ctx, int gear) { draw_labels(rdram, ctx, page_play, gear != 0); }

extern "C" void dpad_frames(uint8_t* rdram, recomp_context* ctx, gpr graphics, gpr menu) {
    draw_frames(rdram, ctx, (uint32_t)graphics, (uint32_t)menu);
}
