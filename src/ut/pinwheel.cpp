// The mod "Endless Pinwheel" (assets/endless_pinwheel.rtz). Using the pinwheel while running gives Link a push that's gone
// after 15 frames, and allows more than the usual speed for 30 frames, which a timer counts. With the mod that timer doesn't
// run out until the pinwheel is used again, in the next area as well, and Link keeps running faster: twice as fast usually,
// that's what the original comes to over those 30 frames. A small wheel in Link's hair shows it, the model from the shop.

#include "game.h"
#include "link_model.h"
#include "ut.h"

using namespace game;

#define set_up_solid func_8008796C
extern "C" recomp_func_t set_up_solid; // (graphics context), light and fog for the solid things

namespace {
constexpr uint32_t link_wind = 0xB2C;
constexpr int item_pinwheel = 0, wind_frames = 30, sound_stop = 0x835, object_pinwheel = 0xC7;
bool on = false, shown = false;
} // namespace

void game::pinwheel_frame(uint8_t* rdram, uint32_t play, uint32_t link) {
    int left = MEM_BU(0, at(link + link_wind));
    if (!ut::pinwheel_on || MEM_H(0, at(save_health)) <= 0) {
        on = false;
        return;
    }
    if (left >= wind_frames - 1) on = true;
    if (on) MEM_B(0, at(link + link_wind)) = wind_frames;
}

float game::pinwheel_speed(uint8_t* rdram, uint32_t link) {
    constexpr uint32_t link_ground = 0x88, link_flags = 0x680, swims_or_rides_or_shield = 0x8C00000;
    constexpr float speeds[] = { 2.0f, 1.5f, 3.0f };
    if (!on || (MEM_HU(0, at(link + link_ground)) & 1) == 0 || (word(rdram, link + link_flags) & swims_or_rides_or_shield) != 0) return 1;
    return speeds[std::clamp(ut::mod_choice("endless_pinwheel", "speed"), 0, 2)];
}

// Before an item is used. True if that's all.
extern "C" int ut_pinwheel_use(uint8_t* rdram, const recomp_context* ctx, gpr link, int item) {
    if ((item & 0xFF) != item_pinwheel || !ut::pinwheel_on || !on) return 0;
    on = false;
    MEM_B(link_wind, link) = 0;
    play_sound(rdram, ctx, (uint32_t)link, sound_stop);
    return 1;
}

void game::pinwheel_draw(uint8_t* rdram, const recomp_context* ctx, uint32_t play, uint32_t link) {
    static uint32_t object = 0;
    static float angle = 0;
    bool wanted = on && MEM_BU(0, at(link + link_first_person)) == 0 && ut::mod_choice("endless_pinwheel", "show") == 0;
    bool appears = !shown;
    shown = false;
    if (!wanted) return;
    if (object == 0) object = load_object(rdram, ctx, object_pinwheel);
    if (object == 0) return;
    Call(rdram, ctx).args(at(word(rdram, play))).run(set_up_solid);
    List list(rdram, play, 0x2C0);
    if (!list.room(0x1000)) return;

    float head[16];
    if (!ut::link_limb(11, head)) return;
    auto axis = [&](int i) { return normal({ head[i], head[i + 1], head[i + 2] }); };
    Vec up = axis(4) * -1, ahead = axis(0), side = axis(8), place{ head[12], head[13], head[14] };
    constexpr float size = 0.13f;
    // stuck into the hair on one side, the wheel turns, faster when running
    Vec stick = normal(up + side * 0.35f), across = cross(stick, ahead);
    place = place + up * (ut::link_model_mod().empty() ? 12.5f : 10.5f) + side * (ut::link_model_mod().empty() ? 5.5f : 4.0f);
    angle -= 0.12f + std::min(std::fabs(real(rdram, link + link_speed)), 12.0f) * 0.045f;
    if (angle < -6.2831853f) angle += 6.2831853f;
    float s = std::sin(angle), c = std::cos(angle);
    Vec x = across * c + stick * s, y = stick * c - across * s, behind = ahead;
    uint32_t still = list.take(64), turning = list.take(64);
    write_matrix(rdram, still, { across * size, stick * size, behind * size, place });
    write_matrix(rdram, turning, { x * size, y * size, behind * size, place });
    ut::name_matrix(still, 0x184, appears, 11);
    ut::name_matrix(turning, 0x185, appears, 11);

    list.high_memory(true);
    list.add(0xDB060018, object);
    list.add(0xD9FFFFFF, 0x00020000);
    list.add(0xDA380003, still);
    for (uint32_t part : { 0x1610, 0x14E8 }) list.add(0xDE000000, 0x06000000 + part);
    list.add(0xDA380003, turning);
    for (uint32_t part : { 0x1510, 0xAF0, 0x1550, 0xE70, 0x1590, 0x1108, 0x15D0, 0x13A0 }) list.add(0xDE000000, 0x06000000 + part);
    list.add(0xE7000000, 0);
    list.high_memory(false);
    list.done();
    shown = true;
}
