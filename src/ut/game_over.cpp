// The short way back after Link dies (mod "Gameplay Extras"): soon after the last hit it fades to black, instead of once he
// has fallen over and lain there. A fairy is asked for before any of this and still helps.

#include "game.h"
#include "ut.h"

using namespace game;

namespace {
constexpr uint32_t play_game_over = 0x10A48; // 2 while Link falls, 3 for the last moments before the fade
constexpr uint32_t moments_left = 0x80130B28;
constexpr int time_to_see = 22; // game frames, twenty a second
}

// Every frame, where the game looks after Link's death
extern "C" void ut_game_over(uint8_t* rdram, uint32_t play) {
    static int frames = 0;
    if (MEM_HU(0, at(play + play_game_over)) != 2) {
        frames = 0;
        return;
    }
    if (!ut::short_death_on || ++frames < time_to_see) return;
    MEM_H(0, at(moments_left)) = 1;
    MEM_H(0, at(play + play_game_over)) = 3;
}
