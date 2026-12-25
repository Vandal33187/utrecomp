#include "patches.h"

#include "array_count.h"
#include "camera.h"
#include "collision_check.h"
#include "kaleido_manager.h"
#include "play_state.h"
#include "player.h"
#include "z_lib.h"

// Fixes for glitches in OoT itself, most called from hooks in tml.toml

// player overlay functions, wherever the kaleido manager loaded it
#define PLAYER_OVL_ADDR(vram) ((uintptr_t)(vram) + gKaleidoMgrOverlayTable[KALEIDO_OVL_PLAYER_ACTOR].offset)

// Player_Action_808502D0, Player_Action_80844AF4, Player_Action_80843188 and Player_Action_CsAction
#define PLAYER_ACTION_MELEE_ATTACK 0x808502D0
#define PLAYER_ACTION_JUMP_SLASH 0x80844AF4
#define PLAYER_ACTION_SHIELD 0x80843188
#define PLAYER_ACTION_CS 0x80852E14

// Infinite sword glitch: a swing interrupted by another action (usually talking) leaves meleeWeaponState set, so
// the sword keeps hitting. Called at the start of Player_SetupAction.
void Tml_SetupAction(Player* this, PlayerActionFunc actionFunc) {
    uintptr_t next = (uintptr_t)actionFunc;

    if (this->meleeWeaponState == 0) {
        return;
    }
    if ((next == PLAYER_OVL_ADDR(PLAYER_ACTION_MELEE_ATTACK)) || (next == PLAYER_OVL_ADDR(PLAYER_ACTION_JUMP_SLASH)) ||
        (next == PLAYER_OVL_ADDR(PLAYER_ACTION_SHIELD)) || (next == PLAYER_OVL_ADDR(PLAYER_ACTION_CS))) {
        return;
    }

    this->stateFlags2 &= ~PLAYER_STATE2_17;
    this->meleeWeaponState = 0;
    this->meleeWeaponInfo[0].active = this->meleeWeaponInfo[1].active = this->meleeWeaponInfo[2].active = false;
}

// Power crouch stab: the crouch stab never sets its own damage, so it hits as hard as the previous attack (jump
// slash, spin attack). Give it normal slash damage.
void Tml_CrouchStab(Player* this) {
    static u32 sSlashDmgFlags[] = {
        DMG_SLASH_MASTER, DMG_SLASH_KOKIRI, DMG_SLASH_GIANT, DMG_DEKU_STICK, DMG_HAMMER_SWING,
    };
    s32 weapon = Player_GetMeleeWeaponHeld(this);
    u32 dmgFlags;
    s32 i;

    if ((weapon <= 0) || (weapon > ARRAY_COUNT(sSlashDmgFlags))) {
        return;
    }
    dmgFlags = sSlashDmgFlags[weapon - 1];

    for (i = 0; i < 2; i++) {
        this->meleeWeaponQuads[i].elem.atDmgInfo.dmgFlags = dmgFlags;
        if (dmgFlags == DMG_DEKU_STICK) {
            this->meleeWeaponQuads[i].elem.atElemFlags = ATELEM_ON | ATELEM_NEAREST | ATELEM_SFX_WOOD;
        } else {
            this->meleeWeaponQuads[i].elem.atElemFlags = ATELEM_ON | ATELEM_NEAREST;
        }
    }
}

// Refocusing the camera (Z with nothing to lock on to) kept whatever way Link's body faced at that moment. Running, his
// body lags behind the stick in a turn, and in a skid it doesn't turn at all until he stops, so turning around and
// tapping Z quickly locked him and the camera to the old way. Use the way the stick was already held the frame before,
// so Z together with a direction still sidesteps. Called at the start of Player_Action_80842180, running, which gets
// one more frame after Z before it switches to the Z targeting version.
#define REFOCUS_STICK_MIN 20.0f

void Tml_RefocusWhileTurning(Player* this, PlayState* play) {
    s16 yaw;
    f32 keep;

    if (!(this->stateFlags1 & PLAYER_STATE1_PARALLEL) || (this->stateFlags1 & PLAYER_STATE1_BOOMERANG_THROWN) ||
        (this->focusActor != NULL) || (this->prevControlStickMagnitude < REFOCUS_STICK_MIN)) {
        return;
    }
    // facing the wall he touches, the game's own rule
    if ((this->actor.bgCheckFlags & BGCHECKFLAG_PLAYER_WALL_INTERACT) &&
        (this->parallelYaw == (s16)(this->actor.wallYaw + 0x8000))) {
        return;
    }

    yaw = Camera_GetInputDirYaw(GET_ACTIVE_CAM(play)) + this->prevControlStickAngle;
    // only the speed he already has that way, no instant turnaround at a full run
    keep = Math_CosS(yaw - this->yaw);
    this->speedXZ *= MAX(keep, 0.0f);
    this->parallelYaw = this->yaw = this->actor.shape.rot.y = yaw;
}

// The game keeps up to 50 colliders a frame for actors pushing each other apart and drops the rest. Busy scenes get
// close to that, more so with actors updating farther out for widescreen. As rock and grass groups came and went in
// TML's Monktown Valley, the trees, which register late, dropped out on some frames: Link walked into a trunk and got
// shoved out all at once the next frame. When the list is full, a new one replaces the farthest one from Link if it's
// closer.
int FrameAdvance_IsEnabled(struct PlayState* this);
// same as z_collision_check.c
#define SAC_ENABLE (1 << 0)

RECOMP_PATCH s32 CollisionCheck_SetOC(PlayState* play, CollisionCheckContext* colChkCtx, Collider* collider) {
    s32 index;

    if (FrameAdvance_IsEnabled(play) == true) {
        return -1;
    }
    if (collider->shape == COLSHAPE_JNTSPH) {
        Collider_ResetJntSphOC(play, collider);
    } else if (collider->shape == COLSHAPE_CYLINDER) {
        Collider_ResetCylinderOC(play, collider);
    } else if (collider->shape == COLSHAPE_TRIS) {
        Collider_ResetTrisOC(play, collider);
    } else if (collider->shape == COLSHAPE_QUAD) {
        Collider_ResetQuadOC(play, collider);
    }
    if (collider->actor != NULL && collider->actor->update == NULL) {
        return -1;
    }
    if (colChkCtx->colOCCount >= COLLISION_CHECK_OC_MAX) {
        f32 furthest = collider->actor != NULL ? collider->actor->xyzDistToPlayerSq : 0.0f;
        s32 i;

        index = -1;
        for (i = 0; i < COLLISION_CHECK_OC_MAX; i++) {
            Actor* actor = colChkCtx->colOC[i]->actor;
            f32 dist = actor != NULL ? actor->xyzDistToPlayerSq : 0.0f;

            if (dist > furthest) {
                furthest = dist;
                index = i;
            }
        }
        if (index < 0) {
            return -1;
        }
        colChkCtx->colOC[index] = collider;
        return index;
    }
    if (colChkCtx->sacFlags & SAC_ENABLE) {
        return -1;
    }
    index = colChkCtx->colOCCount;
    colChkCtx->colOC[colChkCtx->colOCCount++] = collider;
    return index;
}

// TML's Kasuto monks
#define ACTOR_TML_MONK 0x0006

// Most people can be talked to from any distance once Link is locked on to them, but these only offer to talk inside
// a short range of their own (the scrubs that sell things, the bean seller, the shopkeeper and TML's monks), so
// locking on from further away did nothing. While locked on they see Link as close. Called before each actor's
// update in Actor_UpdateAll.
void Tml_LockOnTalkRange(Actor* actor) {
    s32 id = actor->id;

    if (!actor->isLockedOn) {
        return;
    }
    if (id == ACTOR_EN_DNS || id == ACTOR_EN_MS || id == ACTOR_EN_STH || id == ACTOR_EN_OSSAN || id == ACTOR_TML_MONK) {
        if (actor->xzDistToPlayer > 80.0f) {
            actor->xzDistToPlayer = 80.0f;
        }
    }
}

// Blue fire set down attacks with nearly every damage type, explosives and the hammer included, so it broke bombable
// walls and boulders. Red ice melts from blue fire by its actor id, which doesn't need those.
#include "ichain.h"
#include "overlays/actors/ovl_En_Ice_Hono/z_en_ice_hono.h"

void EnIceHono_SetupActionDroppedFlame(EnIceHono* this);

static ColliderCylinderInit sDroppedBlueFireCylinder = {
    {
        COL_MATERIAL_NONE,
        AT_ON | AT_TYPE_OTHER,
        AC_NONE,
        OC1_ON | OC1_TYPE_2,
        OC2_TYPE_2,
        COLSHAPE_CYLINDER,
    },
    {
        ELEM_MATERIAL_UNK0,
        { 0xFFCFFFFF & ~(DMG_EXPLOSIVE | DMG_HAMMER), HIT_SPECIAL_EFFECT_NONE, 0x00 },
        { 0x00000000, HIT_BACKLASH_NONE, 0x00 },
        ATELEM_ON | ATELEM_SFX_NORMAL,
        ACELEM_NONE,
        OCELEM_ON,
    },
    { 12, 60, 0, { 0, 0, 0 } },
};

static InitChainEntry sDroppedBlueFireInitChain[] = {
    ICHAIN_F32(cullingVolumeDistance, 1000, ICHAIN_CONTINUE),
    ICHAIN_F32(cullingVolumeScale, 400, ICHAIN_CONTINUE),
    ICHAIN_F32(cullingVolumeDownward, 1000, ICHAIN_STOP),
};

RECOMP_PATCH void EnIceHono_InitDroppedFlame(Actor* thisx, PlayState* play) {
    EnIceHono* this = (EnIceHono*)thisx;

    Actor_ProcessInitChain(&this->actor, sDroppedBlueFireInitChain);
    this->actor.scale.x = this->actor.scale.z = this->actor.scale.y = 0.00002f;
    this->actor.gravity = -0.3f;
    this->actor.minVelocityY = -4.0f;
    this->actor.shape.yOffset = 0.0f;
    this->actor.shape.rot.x = this->actor.shape.rot.y = this->actor.shape.rot.z = this->actor.world.rot.x =
        this->actor.world.rot.y = this->actor.world.rot.z = 0;

    Collider_InitCylinder(play, &this->collider);
    Collider_SetCylinder(play, &this->collider, &this->actor, &sDroppedBlueFireCylinder);
    Collider_UpdateCylinder(&this->actor, &this->collider);

    this->collider.dim.radius = this->actor.scale.x * 4000.4f;
    this->collider.dim.height = this->actor.scale.y * 8000.2f;
    this->actor.colChkInfo.mass = 253;
    EnIceHono_SetupActionDroppedFlame(this);
}
