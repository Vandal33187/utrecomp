#include "patches.h"

#include "actor.h"
#include "bgcheck.h"
#include "collision_check.h"
#include "play_state.h"
#include "z_lib.h"

// The platform in Monktown Sanctuary's main room that carries Link over the gap. TML put it on Bg_Jya_1flift's
// overlay (actor 0x18E) with its own update: it read the switch through code1's fixed play state address and moved
// Link with it by hand (code1_80606C00), through a fixed address for Link and without updating his previous
// position, so the wall check pulled him back. tml.toml sends the update here instead.
//
// It slides along z between its two ends, out to the far one while its switch is set (the timed torch next to it,
// actor 0x27) and back while it isn't. The game carries Link on it like any other moving platform.

typedef struct {
    /* 0x000 */ DynaPolyActor dyna;
    /* 0x164 */ ColliderCylinder collider;
} MonktownPlatform;

#define PLATFORM_NEAR_Z -197.0f
#define PLATFORM_FAR_Z 197.0f
#define PLATFORM_Y 233.0f
#define PLATFORM_SCALE_Y 0.15625f
#define PLATFORM_SPEED 4.0f
#define PLATFORM_ACCEL 0.2f

// TML's update (ovl_actor_18E_80800430)
void Tml_PlatformUpdate(Actor* thisx, PlayState* play) {
    MonktownPlatform* this = (MonktownPlatform*)thisx;
    f32 target = Flags_GetSwitch(play, PARAMS_GET_U(thisx->params, 0, 6)) ? PLATFORM_FAR_Z : PLATFORM_NEAR_Z;
    f32 left = target - thisx->world.pos.z;
    // max speed that still stops at the end
    f32 speed = sqrtf(2.0f * PLATFORM_ACCEL * fabsf(left));

    if (speed > PLATFORM_SPEED) {
        speed = PLATFORM_SPEED;
    }
    Math_StepToF(&thisx->velocity.z, (left < 0.0f) ? -speed : speed, PLATFORM_ACCEL);
    thisx->world.pos.z += thisx->velocity.z;
    if ((fabsf(left) < 0.5f) || ((target - thisx->world.pos.z) * left < 0.0f)) {
        thisx->world.pos.z = target;
        thisx->velocity.z = 0.0f;
    }
    thisx->world.pos.y = PLATFORM_Y;
    thisx->scale.y = PLATFORM_SCALE_Y;
    this->dyna.transformFlags |= DYNA_TRANSFORM_POS;

    Collider_UpdateCylinder(thisx, &this->collider);
    CollisionCheck_SetOC(play, &play->colChkCtx, &this->collider.base);
}
