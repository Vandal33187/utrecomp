// Talking to things that Ultimate Trial doesn't have: a sign nobody sees stands there, and the text is put over one of Laina's
// that the game doesn't use.

#include <string>

#include "addon.h"
#include "game.h"
#include "ut.h"

using namespace game;

#define message_close func_800E80EC
#define actor_kill func_80028C5C
extern "C" {
recomp_func_t message_close; // (play)
recomp_func_t actor_kill; // (actor)
}

namespace {
constexpr int scene_beds = 0x28, actor_sign = 0x39, category_props = 6;
constexpr uint32_t sign_text = 0x170, actor_text = 0x10E, actor_draw = 0x134;
constexpr uint32_t play_text = 0xFE88, play_text_id = 0x103D0, play_text_size = 0x103D8, play_message_mode = 0x103DC;
} // namespace

uint32_t game::find_sign(uint8_t* rdram, uint32_t play, int params) {
    uint32_t actor = word(rdram, play + play_actors + category_props * 8 + 0x10);
    for (int i = 0; i < 300 && actor >= 0x80000000u; i++, actor = word(rdram, actor + actor_next)) {
        if (MEM_H(0, at(actor + actor_id)) == actor_sign && MEM_H(0, at(actor + sign_text)) == params >> 8) return actor;
    }
    return 0;
}

// One sign for somebody who's there, none for others
uint32_t game::keep_sign(uint8_t* rdram, const recomp_context* ctx, uint32_t play, int params, bool wanted, Vec where, int facing_to) {
    uint32_t sign = find_sign(rdram, play, params);
    if (!wanted) {
        if (sign != 0) Call(rdram, ctx).args(at(sign)).run(actor_kill);
        return 0;
    }
    if (sign == 0 && word(rdram, play + play_frame) > 2) sign = spawn(rdram, ctx, play, actor_sign, where, facing_to, params);
    if (sign == 0) return 0;
    MEM_H(0, at(sign + actor_text)) = text_unused;
    MEM_W(0, at(sign + actor_draw)) = 0;
    return sign;
}

bool game::asked(uint8_t* rdram, uint32_t play) { return word(rdram, play + play_message_mode) >> 24 != 0 && MEM_HU(0, at(play + play_text_id)) == text_unused; }

void game::end_text(uint8_t* rdram, const recomp_context* ctx, uint32_t play) { Call(rdram, ctx).args(at(play)).run(message_close); }

std::string game::shown_text(uint8_t* rdram, uint32_t play) {
    std::string text;
    int size = std::clamp((int)MEM_W(0, at(play + play_text_size)), 0, 0x500);
    for (int i = 0; i < size; i++) text += (char)MEM_B(0, at(play + play_text + i));
    return text;
}
void game::show_text(uint8_t* rdram, uint32_t play, const std::string& now) {
    for (size_t i = 0; i < now.size(); i++) MEM_B(0, at(play + play_text + i)) = now[i];
    MEM_W(0, at(play + play_text_size)) = (int32_t)now.size();
}

// A text was loaded
extern "C" void ut_text_loaded(uint8_t* rdram, uint32_t play) {
    int id = MEM_HU(0, at(play + play_text_id));
    hearts_text(rdram, play, id);
    if (ut::beds_on && id == text_unused && MEM_H(0, at(play + play_scene)) == scene_beds) show_text(rdram, play, bed_text());
    for (ut::Addon* addon : ut::addons()) {
        if (addon->on && addon->text) addon->text(rdram, play, id);
    }
}

// The merchants in the trials' rest rooms: a room is set up, and one of them is to come
extern "C" void ut_rest_room(uint8_t* rdram) {
    for (ut::Addon* addon : ut::addons()) {
        if (addon->rest_room) addon->rest_room(rdram);
    }
}
extern "C" int ut_merchant(uint8_t* rdram, uint32_t merchants) {
    for (ut::Addon* addon : ut::addons()) {
        if (addon->on && addon->merchant && addon->merchant(rdram, merchants)) return 1;
    }
    return 0;
}
