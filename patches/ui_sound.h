#pragma once

#include "patch_helpers.h"

// the next sound the interface asked for (src/ui/ui_sound.cpp), 0 once there are none
DECLARE_FUNC(s32, recomp_get_ui_sound);

// Plays what's queued, once per Graph_Update, also while Play_Update is frozen.
void Tml_PlayUiSounds(void);
