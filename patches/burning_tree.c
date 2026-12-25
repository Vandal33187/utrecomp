#include "patches.h"
#include "transform_ids.h"

#include "array_count.h"
#include "actor.h"
#include "camera.h"
#include "cutscene.h"
#include "effect.h"
#include "gfx.h"
#include "gfx_setupdl.h"
#include "light.h"
#include "play_state.h"
#include "quake.h"
#include "rand.h"
#include "segmented_address.h"
#include "sfx.h"
#include "sys_math.h"
#include "sys_matrix.h"
#include "z_lib.h"

// Dead tree by Mido's house in Kokiri Forest, TML's own actor (slot 5). A blade beam at its roots sets it on fire, it
// burns from the roots up, falls across the gap and lands as a charred log to walk on.
//
// TML's version spawns a torch flame at the roots, swings the tree down at a constant then linear speed, and bounces
// it up and back at a fixed speed. Here it falls like a pole pivoting on its base, slow at first and fastest at
// impact, then bounces with gravity. Flames climb the trunk into the branches and stay upright as it falls, the bark
// chars, the branches burn away and the landing kicks up dust.

typedef struct BurningTree {
    /* 0x000 */ DynaPolyActor dyna;
    /* 0x164 */ f32 fallSpeed; // TML kept its fire actor here
    /* 0x168 */ s8 done;
    /* 0x169 */ u8 state;
    /* already down when the scene loaded */ s8 fallenBefore;     // already lying there when the scene loaded
    /* frames since it came to rest, padding in TML */ u8 landed; // frames since it came to rest, padding in TML
    /* 0x16C */ f32 fallAngle;
    /* 0x170 */ s32 timer; // frames since it caught fire
} BurningTree;

_Static_assert(__builtin_offsetof(BurningTree, timer) == 0x170, "BurningTree layout");

#define TREE_TRUNK_DL 0x060080D0
#define TREE_BRANCHES_DL 0x060081A8
#define FLAME_DL 0x0404D4E0 // gEffFire1DL, the torch flame

#define BLADE_BEAM 0x57

typedef enum TreeState {
    TREE_CATCH,
    TREE_BURN,
    TREE_FALL,
    TREE_SMOLDER,
} TreeState;

#define TREE_BURN_FRAMES 36
// pole on its base: angular acceleration scales with the sine of the lean
#define TREE_GRAVITY 0.006f
#define TREE_PUSH 0.008f
#define TREE_BOUNCE 0.3f
#define TREE_REST 0.012f
#define TREE_SMOLDER_FRAMES 40

typedef struct TreeFlame {
    Vec3f pos; // on the standing tree
    f32 size;
    s16 ignite; // frames after catching fire
    s16 branches;
} TreeFlame;

static TreeFlame sFlames[] = {
    { { -2.0f, 12.0f, 6.0f }, 1.0f, 0, false },    { { 32.0f, 12.0f, 24.0f }, 0.6f, 4, false },
    { { -36.0f, 12.0f, 24.0f }, 0.6f, 5, false },  { { -2.0f, 10.0f, -40.0f }, 0.6f, 6, false },
    { { 0.0f, 65.0f, 4.0f }, 0.9f, 9, false },     { { 2.0f, 125.0f, 4.0f }, 0.9f, 14, false },
    { { 0.0f, 185.0f, 2.0f }, 1.0f, 19, false },   { { -40.0f, 240.0f, 10.0f }, 1.4f, 24, true },
    { { 45.0f, 290.0f, -15.0f }, 1.5f, 28, true }, { { -20.0f, 360.0f, 30.0f }, 1.5f, 32, true },
    { { 25.0f, 430.0f, -10.0f }, 1.3f, 36, true }, { { -5.0f, 510.0f, 5.0f }, 1.0f, 40, true },
};

#define FLAMES ARRAY_COUNT(sFlames)

static LightInfo sLight;
static LightNode* sLightNode = NULL;

static f32 clamp01(f32 x) {
    return CLAMP(x, 0.0f, 1.0f);
}

static s32 tree_burning(BurningTree* this) {
    return !this->fallenBefore && !this->done && this->state != TREE_CATCH;
}

static f32 flame_level(BurningTree* this, s32 i) {
    f32 level;

    if (!tree_burning(this)) {
        return 0.0f;
    }
    level = clamp01((this->timer - sFlames[i].ignite) / 8.0f);
    if (sFlames[i].branches) {
        level *= 1.0f - clamp01((this->timer - 55) / 25.0f);
    }
    if (this->state == TREE_SMOLDER) {
        level *= 1.0f - clamp01((this->landed - i * 2) / 24.0f);
    }
    return level;
}

static f32 trunk_fire(BurningTree* this) {
    f32 sum = 0.0f;
    s32 i;

    for (i = 0; i < FLAMES; i++) {
        if (!sFlames[i].branches) {
            sum += flame_level(this, i);
        }
    }
    return sum / 7.0f;
}

// bark char amount, and how much of the branches is left
static f32 trunk_char(BurningTree* this) {
    if (this->fallenBefore || this->done) {
        return 1.0f;
    }
    return (this->state == TREE_CATCH) ? 0.0f : clamp01(this->timer / 60.0f);
}

static f32 branches_left(BurningTree* this) {
    if (this->fallenBefore || this->done) {
        return 0.0f;
    }
    return (this->state == TREE_CATCH) ? 1.0f : 1.0f - clamp01((this->timer - 50) / 30.0f);
}

static void flame_world_pos(BurningTree* this, s32 i, Vec3f* out) {
    Actor* actor = &this->dyna.actor;

    Matrix_Push();
    Matrix_SetTranslateRotateYXZ(actor->world.pos.x, actor->world.pos.y, actor->world.pos.z, &actor->shape.rot);
    Matrix_MultVec3f(&sFlames[i].pos, out);
    Matrix_Pop();
}

// random burning flame, -1 for none
static s32 random_flame(BurningTree* this) {
    s32 i = Rand_ZeroOne() * FLAMES;
    s32 tries;

    for (tries = 0; tries < FLAMES; tries++, i = (i + 1) % FLAMES) {
        if (flame_level(this, i) > 0.3f) {
            return i;
        }
    }
    return -1;
}

static void burning_effects(BurningTree* this, PlayState* play) {
    static Color_RGBA8 sSmokePrim = { 55, 50, 45, 255 };
    static Color_RGBA8 sSmokeEnv = { 25, 22, 20, 255 };
    static Color_RGBA8 sEmberPrim = { 255, 220, 110, 255 };
    static Color_RGBA8 sEmberEnv = { 255, 80, 0, 0 };
    Vec3f pos;
    Vec3f velocity;
    Vec3f accel;
    s32 i;

    if ((this->timer % 3) == 0 && (i = random_flame(this)) >= 0) {
        flame_world_pos(this, i, &pos);
        pos.y += 20.0f * sFlames[i].size;
        velocity.x = Rand_CenteredFloat(0.6f);
        velocity.y = 1.2f + Rand_ZeroOne();
        velocity.z = Rand_CenteredFloat(0.6f);
        accel.x = accel.z = 0.0f;
        accel.y = 0.12f;
        func_800283D4(play, &pos, &velocity, &accel, &sSmokePrim, &sSmokeEnv, 50 * sFlames[i].size, 12, 26);
    }
    if ((this->timer % 4) == 1 && (i = random_flame(this)) >= 0) {
        flame_world_pos(this, i, &pos);
        pos.y += 10.0f;
        velocity.x = Rand_CenteredFloat(2.0f);
        velocity.y = 2.0f + Rand_ZeroOne() * 2.0f;
        velocity.z = Rand_CenteredFloat(2.0f);
        accel.x = Rand_CenteredFloat(0.1f);
        accel.y = 0.04f;
        accel.z = Rand_CenteredFloat(0.1f);
        EffectSsKiraKira_SpawnSmall(play, &pos, &velocity, &accel, &sEmberPrim, &sEmberEnv);
    }
}

// steady firelight, no flicker
static void light_update(BurningTree* this, PlayState* play) {
    f32 fire = trunk_fire(this);
    Vec3f pos;
    u8 glow;

    if (sLightNode == NULL) {
        return;
    }
    flame_world_pos(this, 5, &pos);
    glow = 200.0f * fire;
    Lights_PointNoGlowSetInfo(&sLight, pos.x, pos.y, pos.z, glow, glow * 0.7f, glow * 0.4f, 350.0f * fire);
}

static void light_off(PlayState* play) {
    if (sLightNode != NULL) {
        LightContext_RemoveLight(play, &play->lightCtx, sLightNode);
        sLightNode = NULL;
    }
}

// trunk hitting the ground at `speed` radians per frame
static void tree_impact(BurningTree* this, PlayState* play, f32 speed) {
    static Color_RGBA8 sDustPrim = { 170, 150, 120, 255 };
    static Color_RGBA8 sDustEnv = { 100, 85, 65, 255 };
    Actor* actor = &this->dyna.actor;
    f32 strength = clamp01(speed / 0.1f);
    Vec3f along = { 0.0f, 0.0f, 0.0f };
    Vec3f pos;
    Vec3f velocity;
    Vec3f accel = { 0.0f, 0.15f, 0.0f };
    f32 side = Math_CosS(actor->shape.rot.y);
    f32 sideZ = -Math_SinS(actor->shape.rot.y);
    s32 i;

    Actor_PlaySfx(actor, NA_SE_EV_WOOD_BOUND);
    if (strength > 0.5f) {
        s16 quake = Quake_Request(GET_ACTIVE_CAM(play), QUAKE_TYPE_3);

        Quake_SetSpeed(quake, 28000);
        Quake_SetPerturbations(quake, 6, 0, 0, 0);
        Quake_SetDuration(quake, 12);
        Actor_PlaySfx(actor, NA_SE_EV_BLOCK_BOUND);
    }

    // dust out both sides along the trunk
    Matrix_Push();
    Matrix_SetTranslateRotateYXZ(actor->world.pos.x, actor->world.pos.y, actor->world.pos.z, &actor->shape.rot);
    for (i = 0; i < 7; i++) {
        f32 out = (i & 1) ? 1.0f : -1.0f;

        along.y = 25.0f + i * 40.0f;
        Matrix_MultVec3f(&along, &pos);
        pos.y = actor->world.pos.y + 5.0f;
        velocity.x = side * out * (1.0f + 2.0f * strength) + Rand_CenteredFloat(0.5f);
        velocity.y = 0.5f + strength;
        velocity.z = sideZ * out * (1.0f + 2.0f * strength) + Rand_CenteredFloat(0.5f);
        func_800283D4(play, &pos, &velocity, &accel, &sDustPrim, &sDustEnv, 30 + 60 * strength, 14, 18);
    }
    Matrix_Pop();
}

static void tree_fall(BurningTree* this, PlayState* play) {
    this->fallSpeed += TREE_GRAVITY * Math_SinF(this->fallAngle);
    this->fallAngle += this->fallSpeed;

    if (this->fallAngle >= M_PI / 2) {
        f32 speed = this->fallSpeed;

        this->fallAngle = M_PI / 2;
        this->fallSpeed = -speed * TREE_BOUNCE;
        tree_impact(this, play, speed);
        if (-this->fallSpeed < TREE_REST) {
            this->fallSpeed = 0.0f;
            this->landed = 0;
            this->state = TREE_SMOLDER;
        }
    }
}

RECOMP_PATCH void ovl_actor_005_808000FC(Actor* thisx, PlayState* play) {
    BurningTree* this = (BurningTree*)thisx;
    s32 switchFlag = PARAMS_GET_U(thisx->params, 0, 8);
    s32 lit = Flags_GetSwitch(play, switchFlag);
    Actor* beam = Actor_FindNearby(play, thisx, BLADE_BEAM, ACTORCAT_ITEMACTION, 45.0f);

    if (this->fallenBefore) {
        return;
    }
    if (!lit) {
        if (beam != NULL) {
            Flags_SetSwitch(play, switchFlag);
        }
        return;
    }
    if (this->done) {
        return;
    }

    Camera_RequestBgCam(&play->mainCamera, thisx->params >> 8);
    this->timer++;

    switch (this->state) {
        case TREE_CATCH:
            Cutscene_StartManual(play, &play->csCtx);
            Actor_PlaySfx(thisx, NA_SE_EV_FLAME_IGNITION);
            this->timer = 0;
            this->state = TREE_BURN;
            light_off(play);
            sLightNode = LightContext_InsertLight(play, &play->lightCtx, &sLight);
            break;

        case TREE_BURN:
            if (this->timer >= TREE_BURN_FRAMES) {
                Actor_PlaySfx(thisx, NA_SE_EV_COFFIN_CAP_OPEN);
                this->fallSpeed = TREE_PUSH;
                this->state = TREE_FALL;
            }
            break;

        case TREE_FALL: tree_fall(this, play); break;

        case TREE_SMOLDER:
            this->landed++;
            if (this->landed >= TREE_SMOLDER_FRAMES) {
                Actor_PlaySfx(thisx, NA_SE_SY_CORRECT_CHIME);
                Cutscene_StopManual(play, &play->csCtx);
                light_off(play);
                this->done = true;
            }
            break;
    }

    if (!this->done) {
        // both loop, so request them every frame like vanilla and they stop when that stops
        if (this->state != TREE_SMOLDER || this->landed < TREE_SMOLDER_FRAMES - 15) {
            Actor_PlaySfx_Flagged(thisx, NA_SE_EV_BURNING - SFX_FLAG);
        } else {
            Actor_PlaySfx_Flagged(thisx, NA_SE_EV_BURN_OUT - SFX_FLAG);
        }
        burning_effects(this, play);
        light_update(this, play);
    }
    thisx->shape.rot.x = this->fallAngle * (0x4000 / (M_PI / 2));
}

// model display list with its material changed to take a tint (char), fogged like the forest around it
static Gfx* recolored(PlayState* play, u32 dl, s32 xlu) {
    Gfx* src = SEGMENTED_TO_VIRTUAL(dl);
    Gfx* copy = Graph_Alloc(play->state.gfxCtx, 48 * sizeof(Gfx));
    s32 i;

    for (i = 0; i < 48; i++) {
        u32 op = src[i].words.w0 >> 24;

        copy[i] = src[i];
        if (op == G_SETCOMBINE) {
            if (xlu) {
                gDPSetCombineLERP(&copy[i], TEXEL0, 0, SHADE, 0, TEXEL0, 0, PRIMITIVE, 0, COMBINED, 0, PRIMITIVE, 0, 0,
                                  0, 0, COMBINED);
            } else {
                gDPSetCombineLERP(&copy[i], TEXEL0, 0, SHADE, 0, 0, 0, 0, 1, COMBINED, 0, PRIMITIVE, 0, 0, 0, 0,
                                  COMBINED);
            }
        } else if (src[i].words.w0 == 0xE200001C) {
            if (xlu) {
                gDPSetRenderMode(&copy[i], G_RM_FOG_SHADE_A, G_RM_AA_ZB_XLU_SURF2);
            } else {
                gDPSetRenderMode(&copy[i], G_RM_FOG_SHADE_A, G_RM_AA_ZB_OPA_SURF2);
            }
        } else if (op == G_SETPRIMCOLOR) {
            gDPNoOp(&copy[i]);
        } else if (op == G_ENDDL) {
            break;
        }
    }
    return copy;
}

static u8 lerp_u8(u8 from, u8 to, f32 t) {
    return from + (to - from) * t;
}

RECOMP_PATCH void ovl_actor_005_808003C4(Actor* thisx, PlayState* play) {
    BurningTree* this = (BurningTree*)thisx;
    u32 frames = play->gameplayFrames;
    f32 charred = trunk_char(this);
    f32 left = branches_left(this);
    f32 levels[FLAMES];
    Vec3f flamePos[FLAMES];
    s32 i;

    for (i = 0; i < FLAMES; i++) {
        levels[i] = flame_level(this, i);
        if (levels[i] > 0.02f) {
            Matrix_MultVec3f(&sFlames[i].pos, &flamePos[i]);
        }
    }

    OPEN_DISPS(play->state.gfxCtx, "", 0);

    Gfx_SetupDL_25Opa(play->state.gfxCtx);
    POLY_OPA_DISP = actor_push_self_group(POLY_OPA_DISP, thisx, 0, false);
    gDPSetCycleType(POLY_OPA_DISP++, G_CYC_2CYCLE);
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, lerp_u8(236, 64, charred), lerp_u8(187, 48, charred),
                    lerp_u8(130, 38, charred), 255);
    MATRIX_FINALIZE_AND_LOAD(POLY_OPA_DISP++, play->state.gfxCtx, "", 0);
    gSPDisplayList(POLY_OPA_DISP++, recolored(play, TREE_TRUNK_DL, false));
    gEXPopMatrixGroup(POLY_OPA_DISP++, G_MTX_MODELVIEW);

    if (left > 0.0f) {
        f32 scorched = clamp01((this->timer - 20) / 30.0f) * (this->state != TREE_CATCH);

        Gfx_SetupDL_25Xlu(play->state.gfxCtx);
        POLY_XLU_DISP = actor_push_self_group(POLY_XLU_DISP, thisx, 1, false);
        gDPSetCycleType(POLY_XLU_DISP++, G_CYC_2CYCLE);
        // The leaf texture is intensity only. Its original primitive color gives the withered ochre.
        gDPSetPrimColor(POLY_XLU_DISP++, 0, 0, lerp_u8(127, 40, scorched), lerp_u8(95, 20, scorched),
                        lerp_u8(0, 8, scorched), 255 * left);
        MATRIX_FINALIZE_AND_LOAD(POLY_XLU_DISP++, play->state.gfxCtx, "", 0);
        gSPDisplayList(POLY_XLU_DISP++, recolored(play, TREE_BRANCHES_DL, true));
        gEXPopMatrixGroup(POLY_XLU_DISP++, G_MTX_MODELVIEW);
    }

    // torch flames along it, upright however the tree leans
    if (tree_burning(this)) {
        s16 facing = Camera_GetCamDirYaw(GET_ACTIVE_CAM(play)) + 0x8000;

        Matrix_Push();
        Gfx_SetupDL_25Xlu(play->state.gfxCtx);
        for (i = 0; i < FLAMES; i++) {
            f32 size;

            if (levels[i] <= 0.02f) {
                continue;
            }
            size = sFlames[i].size * levels[i] * 0.0032f * (0.9f + 0.1f * Math_SinS(frames * 0x1800 + i * 0x2345));

            POLY_XLU_DISP = actor_push_self_group(POLY_XLU_DISP, thisx, 2 + i, false);
            gSPSegment(POLY_XLU_DISP++, 0x08,
                       Gfx_TwoTexScroll(play->state.gfxCtx, G_TX_RENDERTILE, 0, 0, 0x20, 0x40, 1, 0,
                                        ((frames + i * 7) * -20) & 0x1FF, 0x20, 0x80));
            gDPSetPrimColor(POLY_XLU_DISP++, 0x80, 0x80, 255, 255, 0, 255);
            gDPSetEnvColor(POLY_XLU_DISP++, 255, 0, 0, 0);
            Matrix_Translate(flamePos[i].x, flamePos[i].y - 8.0f * sFlames[i].size, flamePos[i].z, MTXMODE_NEW);
            Matrix_RotateY(BINANG_TO_RAD(facing), MTXMODE_APPLY);
            Matrix_Scale(size, size * (1.0f + 0.12f * Math_SinS(frames * 0x2100 + i * 0x1111)), size, MTXMODE_APPLY);
            MATRIX_FINALIZE_AND_LOAD(POLY_XLU_DISP++, play->state.gfxCtx, "", 0);
            gSPDisplayList(POLY_XLU_DISP++, FLAME_DL);
            gEXPopMatrixGroup(POLY_XLU_DISP++, G_MTX_MODELVIEW);
        }
        Matrix_Pop();
    }

    CLOSE_DISPS(play->state.gfxCtx, "", 0);
}
