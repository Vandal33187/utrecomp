#pragma once

#include "ultra64.h"
#include "color.h"
#include "gfx.h"

struct Actor;
struct PlayState;

// The leaves' display list to draw for a tree this frame with its current matrix, with any leaf sheet right in front of
// the camera faded out.
Gfx* Tree_FadedLeaves(struct PlayState* play, struct Actor* actor, Gfx* leaves, Color_RGBA8* env);
