#pragma once

#include "patch_helpers.h"

// what patches/saria_ending.c sends src/ui/ui_ending.cpp every frame around Saria's farewell, indexed by these
enum TmlSariaWord {
    SARIA_WORD_SHOWN,  // 1 while she's on screen around her farewell
    SARIA_WORD_FADE,   // float, frames into her fade, below 0 before it
    SARIA_WORD_LENGTH, // fade length in frames
    SARIA_WORD_X,      // floats, her feet and head on screen, -1 to 1 across the 4:3 picture
    SARIA_WORD_FEET_Y,
    SARIA_WORD_HEAD_Y,
    SARIA_WORD_COUNT
};

DECLARE_FUNC(void, recomp_update_saria_farewell, u32* words);
