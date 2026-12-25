#pragma once

#include "play_state.h"
#include "scenes.h"

static inline s32 Tml_IsSariaGhost(const Actor* actor, const PlayState* play) {
    return actor->id == ACTOR_EN_M_THUNDER && (u16)actor->params == 0xBEEF &&
           (play->sceneId == SCENE_MONKTOWN_VALLEY || play->sceneId == SCENE_DEKU_GROVE);
}

typedef struct SariaEntrance {
    Vec3f bladeBase;
    Vec3f bladeTip;
    Vec3f center;
    Vec3f trailJoin;
    f32 unfurl;
} SariaEntrance;

static inline f32 saria_ease(f32 t) {
    t = CLAMP(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

Vec3f Saria_WorldDirectionToLocal(Vec3f direction, s16 yaw);
Gfx* Saria_DrawMagic(Gfx* gfx, PlayState* play, const SariaEntrance* entrance, s16 yaw, u32 age);
