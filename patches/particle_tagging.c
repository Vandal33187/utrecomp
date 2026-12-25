#include "patches.h"
#include "transform_ids.h"

#include "array_count.h"
#include "effect.h"
#include "gfx.h"
#include "play_state.h"

// Particle slots get reused, so a particle that was just spawned into a slot shouldn't be
// interpolated from whatever was in it before.

#define MAX_PARTICLES 256

extern EffectSsInfo sEffectSsInfo;

static u8 sParticleReset[MAX_PARTICLES];

RECOMP_PATCH void EffectSs_Reset(EffectSs* effectSs) {
    u32 i;
    u32 index;

    effectSs->type = EFFECT_SS_TYPE_MAX;
    effectSs->accel.x = effectSs->accel.y = effectSs->accel.z = 0;
    effectSs->velocity.x = effectSs->velocity.y = effectSs->velocity.z = 0;
    effectSs->vec.x = effectSs->vec.y = effectSs->vec.z = 0;
    effectSs->pos.x = effectSs->pos.y = effectSs->pos.z = 0;
    effectSs->life = -1;
    effectSs->flags = 0;
    effectSs->priority = 128;
    effectSs->draw = NULL;
    effectSs->update = NULL;
    effectSs->gfx = NULL;
    effectSs->actor = NULL;

    for (i = 0; i < ARRAY_COUNT(effectSs->regs); i++) {
        effectSs->regs[i] = 0;
    }

    index = effectSs - sEffectSsInfo.table;
    if (index < MAX_PARTICLES) {
        sParticleReset[index] = true;
    }
}

RECOMP_PATCH void EffectSs_Draw(PlayState* play, s32 index) {
    EffectSs* effectSs = &sEffectSsInfo.table[index];
    u32 id = PARTICLE_TRANSFORM_ID_START + index;

    if (index >= MAX_PARTICLES) {
        if (effectSs->draw != NULL) {
            effectSs->draw(play, index, effectSs);
        }
        return;
    }

    OPEN_DISPS(play->state.gfxCtx, "", 0);

    if (sParticleReset[index]) {
        gEXMatrixGroupDecomposedSkipAll(POLY_OPA_DISP++, id, G_EX_PUSH, G_MTX_MODELVIEW, G_EX_EDIT_NONE);
        gEXMatrixGroupDecomposedSkipAll(POLY_XLU_DISP++, id, G_EX_PUSH, G_MTX_MODELVIEW, G_EX_EDIT_NONE);
    } else {
        gEXMatrixGroupDecomposedNormal(POLY_OPA_DISP++, id, G_EX_PUSH, G_MTX_MODELVIEW, G_EX_EDIT_ALLOW);
        gEXMatrixGroupDecomposedNormal(POLY_XLU_DISP++, id, G_EX_PUSH, G_MTX_MODELVIEW, G_EX_EDIT_ALLOW);
    }
    sParticleReset[index] = false;

    if (effectSs->draw != NULL) {
        effectSs->draw(play, index, effectSs);
    }

    gEXPopMatrixGroup(POLY_OPA_DISP++, G_MTX_MODELVIEW);
    gEXPopMatrixGroup(POLY_XLU_DISP++, G_MTX_MODELVIEW);

    CLOSE_DISPS(play->state.gfxCtx, "", 0);
}
