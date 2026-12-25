#pragma once

#include "patch_helpers.h"

DECLARE_FUNC(float, recomp_get_bgm_volume);
DECLARE_FUNC(void, recomp_set_title_music, u32 playing, f32 volume, u32 held);
DECLARE_FUNC(u32, recomp_get_low_health_beeps_enabled);
