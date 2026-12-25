#include <cstdint>

// TML's horse race clock isn't in the HUD anymore, so its countdown beeps go too

namespace {
    constexpr uint32_t sfx_timer_normal = 0x4819;
    constexpr uint32_t sfx_timer_urgent = 0x481A;
} // namespace

// start of Audio_PlaySfxGeneral, after TML's own filter
extern "C" int tml_skip_sfx(uint32_t sfx_id) {
    return sfx_id == sfx_timer_normal || sfx_id == sfx_timer_urgent;
}
