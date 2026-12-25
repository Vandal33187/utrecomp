#include "patches.h"
#include "pause_menu.h"
#include "transform_ids.h"

#include "array_count.h"
#include "camera.h"
#include "gfx.h"
#include "gfx_setupdl.h"
#include "play_state.h"
#include "segmented_address.h"
#include "sys_matrix.h"
#include "z_lib.h"
#include "overlays/actors/ovl_Object_Kankyo/z_object_kankyo.h"

// The world behind the pause menu and dialogs. Its update is skipped (Tml_PauseTick runs instead) but it's still
// drawn, and a few things move in their draw: by the frame count, which the game keeps outside its update, or by
// changing themselves while drawing.

static u32 sHeldFrame;
static s32 sHolding = false;

// The frame count is held, so every held frame draws the same. The game adds one after each frame, so the frame
// after a held one is held + 1.
void Tml_HoldWorld(PlayState* play) {
    if (!sHolding || play->state.frames != sHeldFrame + 1) {
        sHeldFrame = play->state.frames;
    }
    play->state.frames = sHeldFrame;
    sHolding = true;
}

s32 Tml_WorldHeld(PlayState* play) {
    return sHolding && play->state.frames == sHeldFrame;
}

// gameplay_keep
#define SUN1_TEX 0x0404C160
#define KOKIRI_DUST_MOTE_MATERIAL_DL 0x0404D160
#define KOKIRI_DUST_MOTE_MODEL_DL 0x0404D1A8

// how the game fades a dust mote in and out each draw
static void fade_mote(ObjectKankyoEffect* effect, s32 i) {
    if (i < 32) {
        if (effect->state != 2) {
            if (effect->alpha > 0) {
                effect->alpha--;
            }
        } else if (effect->alpha < 100) {
            effect->alpha++;
        }
    } else if (effect->state != 2) {
        if ((effect->alphaTimer & 0x1F) < 16) {
            if (effect->alpha < 235) {
                effect->alpha += 20;
            }
        } else if (effect->alpha > 20) {
            effect->alpha -= 20;
        }
    } else if ((effect->alphaTimer & 0xF) < 8) {
        if (effect->alpha < 255) {
            effect->alpha += 100;
        }
    } else if (effect->alpha > 10) {
        effect->alpha -= 10;
    }
}

// a mote that moved farther than this in a frame wrapped around to the other side of the camera
#define MOTE_JUMP 40.0f

static Vec3f sMotePos[ARRAY_COUNT(((ObjectKankyo*)0)->effects)];
static u16 sMoteActor = 0;

// Kokiri Forest dust motes, which fade in and out as they're drawn. Same as the game's (TML didn't change them),
// minus the fading while the world is held. Each mote gets its own matrix group: left untagged, RT64 paired up the
// identical motes between frames by how they looked, so they flew about at high framerates whenever Link moved.
RECOMP_PATCH void ObjectKankyo_DrawFairies(Actor* thisx, PlayState* play2) {
    PlayState* play = play2;
    ObjectKankyo* this = (ObjectKankyo*)thisx;
    s32 held = Tml_WorldHeld(play);
    s32 newActor = sMoteActor != ACTOR_TAG(thisx);
    f32 alphaScale;
    s16 i;

    sMoteActor = ACTOR_TAG(thisx);

    if (!(play->cameraPtrs[CAM_ID_MAIN]->stateFlags & CAM_STATE_CAMERA_IN_WATER)) {
        OPEN_DISPS(play->state.gfxCtx, "../z_object_kankyo.c", 807);
        POLY_XLU_DISP = Gfx_SetupDL(POLY_XLU_DISP, SETUPDL_20);
        gSPSegment(POLY_XLU_DISP++, 0x08, SEGMENTED_TO_VIRTUAL(SUN1_TEX));
        gSPDisplayList(POLY_XLU_DISP++, KOKIRI_DUST_MOTE_MATERIAL_DL);

        for (i = 0; i < play->envCtx.precipitation[PRECIP_SNOW_MAX] && i < ARRAY_COUNT(this->effects); i++) {
            Vec3f pos;

            pos.x = this->effects[i].base.x + this->effects[i].pos.x;
            pos.y = this->effects[i].base.y + this->effects[i].pos.y;
            pos.z = this->effects[i].base.z + this->effects[i].pos.z;
            if (newActor || Math_Vec3f_DistXYZ(&pos, &sMotePos[i]) > MOTE_JUMP) {
                POLY_XLU_DISP = actor_push_self_group_jumped(POLY_XLU_DISP, thisx, i);
            } else {
                POLY_XLU_DISP = actor_push_self_group(POLY_XLU_DISP, thisx, i, false);
            }
            sMotePos[i] = pos;

            Matrix_Translate(pos.x, pos.y, pos.z, MTXMODE_NEW);

            // scale while fading in or out
            alphaScale = this->effects[i].alpha / 50.0f;
            if (alphaScale > 1.0f) {
                alphaScale = 1.0f;
            }

            Matrix_Scale(this->effects[i].size * alphaScale, this->effects[i].size * alphaScale,
                         this->effects[i].size * alphaScale, MTXMODE_APPLY);
            if (!held) {
                fade_mote(&this->effects[i], i);
            }

            gDPPipeSync(POLY_XLU_DISP++);

            if ((i & 1) == 0) {
                gDPSetPrimColor(POLY_XLU_DISP++, 0, 0, 255, 255, 155, this->effects[i].alpha);
                gDPSetEnvColor(POLY_XLU_DISP++, 250, 180, 0, this->effects[i].alpha);
            } else {
                gDPSetPrimColor(POLY_XLU_DISP++, 0, 0, 255, 255, 255, this->effects[i].alpha);
                gDPSetEnvColor(POLY_XLU_DISP++, 0, 100, 255, this->effects[i].alpha);
            }

            Matrix_Mult(&play->billboardMtxF, MTXMODE_APPLY);
            Matrix_RotateZ(DEG_TO_RAD(play->state.frames * 20.0f), MTXMODE_APPLY);
            MATRIX_FINALIZE_AND_LOAD(POLY_XLU_DISP++, play->state.gfxCtx, "../z_object_kankyo.c", 913);
            gSPDisplayList(POLY_XLU_DISP++, KOKIRI_DUST_MOTE_MODEL_DL);
            gEXPopMatrixGroup(POLY_XLU_DISP++, G_MTX_MODELVIEW);
        }
        CLOSE_DISPS(play->state.gfxCtx, "../z_object_kankyo.c", 922);
    }
}
