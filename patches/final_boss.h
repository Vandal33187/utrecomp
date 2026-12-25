#pragma once

#include "patch_helpers.h"

struct PlayState;

// patches/hourglass.c: cast state, and how many casts have carried Link all the way back
enum TmlHourglassCast {
    HOURGLASS_IDLE,
    HOURGLASS_RAISING, // taking it out and flipping it
    HOURGLASS_GLIDING, // carried back along his path
};
s32 Tml_HourglassCastState(void);
u32 Tml_HourglassArrivals(void);

// the boss fight camera owns the main camera (patches/final_boss.c)
s32 Tml_BossCameraActive(struct PlayState* play);
