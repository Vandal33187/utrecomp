#pragma once

#include "ultra64.h"

struct Actor;

#define CAMERA_TRANSFORM_ID 0x10U
#define TEXTBOX_PROJECTION_ID 0x22U
#define TEXTBOX_TRANSFORM_ID 0x23U
#define SUN_TRANSFORM_ID 0x40U
#define MOON_TRANSFORM_ID 0x41U
#define LENS_FLARE_TRANSFORM_ID 0x42U
#define HOURGLASS_ROAD_TRANSFORM_ID 0x48U
#define HOURGLASS_DIAL_TRANSFORM_ID 0x49U
#define HOURGLASS_SAND_TRANSFORM_ID 0x4BU

#define SKYBOX_TRANSFORM_ID_START 0x100U
#define PARTICLE_TRANSFORM_ID_START 0x200U
#define EFFECT_TRANSFORM_ID_START 0x10000U
#define EFFECT_SPARK_ID_START (EFFECT_TRANSFORM_ID_START + 0x000U)
#define EFFECT_BLURE_ID_START (EFFECT_TRANSFORM_ID_START + 0x100U)
#define EFFECT_SHIELD_ID_START (EFFECT_TRANSFORM_ID_START + 0x200U)
#define EFFECT_XLU_ID_OFFSET 0x80U

// Each actor gets a block of ids. Skeletons drawn by the actor take 0x200 each (a limb and a post-limb id per limb),
// the actor's own matrix tags go at the end.
#define ACTOR_TRANSFORM_ID_START 0x1000000U
#define ACTOR_TRANSFORM_ID_COUNT 0x1000U
#define ACTOR_SKELETON_ID_COUNT 0x200U
#define ACTOR_SKELETON_MAX 7
#define ACTOR_POST_LIMB_OFFSET 0x100U
#define ACTOR_OPA_ID_OFFSET 0xF00U
#define ACTOR_XLU_ID_OFFSET 0xF01U
// Link's post-limb draws on the translucent list (the bow and slingshot strings), one per limb
#define ACTOR_POST_LIMB_XLU_OFFSET 0xF02U
#define ACTOR_POST_LIMB_XLU_MAX 0x40

// actor id, stored in the struct padding after sfx. 0 for none.
#define ACTOR_TAG(actor) (*(u16*)((u8*)(actor) + 0x22))

u32 actor_transform_id(struct Actor* actor);
// An actor draw that tags its own matrices pushes a group per matrix (index 0 to 0xFF, past the skeleton ids), which
// keeps the automatic tag off that draw. Pop each with gEXPopMatrixGroup.
#define ACTOR_SELF_ID_OFFSET 0xE00U
union Gfx;
union Gfx* actor_push_self_group(union Gfx* gfx, struct Actor* actor, u32 index, s32 verts);
union Gfx* actor_push_self_group_jumped(union Gfx* gfx, struct Actor* actor, u32 index);
// every actor drawn this frame skips interpolation, for when the whole world moves under the camera
struct PlayState;
void actors_skip_interpolation(struct PlayState* play);
void actor_assign_transform_id(struct Actor* actor);
