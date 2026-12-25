#pragma once

#include "play_state.h"

// sunlight amount on a point of the title room, 0 and up, baked into its vertex colors on load
// (patches/title_light.c)
f32 Tml_TitleLightAt(f32 x, f32 y, f32 z);
