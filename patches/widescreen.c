#include "patches.h"
#include "graphics.h"

#include "actor.h"
#include "gfx.h"
#include "gfx_setupdl.h"
#include "light.h"
#include "play_state.h"
#include "skin_matrix.h"
#include "cutscene.h"
#include "overlays/actors/ovl_Obj_Mure2/z_obj_mure2.h"
#include "sys_matrix.h"
#include "transition_circle.h"
#include "gameplay_keep.h"

#define ORIGINAL_ASPECT (4.0f / 3.0f)

static f32 aspect_scale(void) {
    f32 scale = recomp_get_target_aspect_ratio(ORIGINAL_ASPECT) / ORIGINAL_ASPECT;
    return scale < 1.0f ? 1.0f : scale;
}

// how much farther out actors are drawn (and updated) than vanilla, up to where the scene itself stops drawing
#define ACTOR_DISTANCE_SCALE 4.0f

// Widen the culling volume to match the screen, otherwise actors pop in and out at the sides in widescreen. It also
// reaches farther out, the N64 kept it short to save draw time
RECOMP_PATCH s32 Actor_CullingVolumeTest(PlayState* play, Actor* actor, Vec3f* projPos, f32 projW) {
    f32 invW;
    f32 distance = actor->cullingVolumeDistance * ACTOR_DISTANCE_SCALE;

    if (distance > play->lightCtx.zFar) {
        distance = play->lightCtx.zFar;
    }
    if (distance < actor->cullingVolumeDistance) {
        distance = actor->cullingVolumeDistance;
    }
    if ((projPos->z > -actor->cullingVolumeScale) && (projPos->z < (distance + actor->cullingVolumeScale))) {
        invW = (projW < 1.0f) ? 1.0f : 1.0f / (f32)projW;

        if ((((fabsf(projPos->x) - actor->cullingVolumeScale) * invW) < aspect_scale()) &&
            (((projPos->y + actor->cullingVolumeDownward) * invW) > -1.0f) &&
            (((projPos->y - actor->cullingVolumeScale) * invW) < 1.0f)) {
            return true;
        }
    }

    return false;
}

// the spawners that place and remove groups of trees, bushes and rocks around the camera, pushed out the same
// distance
#define MURE2_RANGE 1600.0f

RECOMP_PATCH void ObjMure2_Update(Actor* thisx, PlayState* play) {
    ObjMure2* this = (ObjMure2*)thisx;
    f32 scale = ACTOR_DISTANCE_SCALE;

    if (scale * MURE2_RANGE > play->lightCtx.zFar) {
        scale = play->lightCtx.zFar / MURE2_RANGE;
    }
    if (scale < 1.0f) {
        scale = 1.0f;
    }
    // squared, like the distances it's compared to. Cutscenes already have it at twice the distance.
    this->unk_184 = (play->csCtx.state == CS_STATE_IDLE ? 1.0f : 4.0f) * scale * scale;
    this->actionFunc(this, play);
}

RECOMP_PATCH s32 EnWood02_SpawnZoneCheck(Actor* thisx, PlayState* play, Vec3f* pos) {
    SkinMatrix_Vec3fMtxFMultXYZW(&play->viewProjectionMtxF, pos, &thisx->projectedPos, &thisx->projectedW);
    return Actor_CullingVolumeTest(play, thisx, &thisx->projectedPos, thisx->projectedW);
}

// The glow check reads the depth buffer back from RDRAM, which never gets written here. Let any glow in front of the
// camera through and have RT64 depth test the glow's center instead.
RECOMP_PATCH void Lights_GlowCheck(PlayState* play) {
    LightNode* node = play->lightCtx.listHead;

    while (node != NULL) {
        LightPoint* params = &node->info->params.point;

        if (node->info->type == LIGHT_POINT_GLOW) {
            Vec3f pos;
            Vec3f multDest;
            f32 cappedInvWDest;

            pos.x = params->x;
            pos.y = params->y;
            pos.z = params->z;
            Actor_ProjectPos(play, &pos, &multDest, &cappedInvWDest);
            params->drawGlow = multDest.z > 1.0f;
        }
        node = node->next;
    }
}

static Vtx sGlowTestVtx = VTX(0, 0, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF);

RECOMP_PATCH void Lights_DrawGlow(PlayState* play) {
    LightNode* node = play->lightCtx.listHead;

    OPEN_DISPS(play->state.gfxCtx, "../z_lights.c", 887);

    POLY_XLU_DISP = func_800947AC(POLY_XLU_DISP++);
    gDPSetAlphaDither(POLY_XLU_DISP++, G_AD_NOISE);
    gDPSetColorDither(POLY_XLU_DISP++, G_CD_MAGICSQ);
    gSPDisplayList(POLY_XLU_DISP++, GLOW_CIRCLE_TEXTURE_LOAD_DL);

    while (node != NULL) {
        if (node->info->type == LIGHT_POINT_GLOW) {
            LightPoint* params = &node->info->params.point;

            if (params->drawGlow) {
                f32 scale = SQ(params->radius) * 0.0000026f;

                gDPSetPrimColor(POLY_XLU_DISP++, 0, 0, params->color[0], params->color[1], params->color[2], 50);
                Matrix_Translate(params->x, params->y, params->z, MTXMODE_NEW);
                Matrix_Scale(scale, scale, scale, MTXMODE_APPLY);
                MATRIX_FINALIZE_AND_LOAD(POLY_XLU_DISP++, play->state.gfxCtx, "../z_lights.c", 918);

                gSPVertex(POLY_XLU_DISP++, &sGlowTestVtx, 1, 0);
                gEXVertexZTest(POLY_XLU_DISP++, 0);
                gSPDisplayList(POLY_XLU_DISP++, GLOW_CIRCLE_DL);
                gEXEndVertexZTest(POLY_XLU_DISP++);
            }
        }

        node = node->next;
    }

    CLOSE_DISPS(play->state.gfxCtx, "../z_lights.c", 927);
}

extern Gfx sTransCircleDL[];

// the circle wipe mesh only reaches the edges of a 4:3 screen, scale it up to cover the sides
RECOMP_PATCH void TransitionCircle_Draw(void* thisx, Gfx** gfxP) {
    Gfx* gfx = *gfxP;
    Mtx* modelView;
    TransitionCircle* this = (TransitionCircle*)thisx;
    Gfx* texScroll;
    f32 scale = 14.8f * aspect_scale();

    modelView = this->modelView[this->frame];

    this->frame ^= 1;
    gDPPipeSync(gfx++);
    texScroll = Gfx_BranchTexScroll(&gfx, this->texX, this->texY, 16, 64);
    gSPSegment(gfx++, 9, texScroll);
    gSPSegment(gfx++, 8, this->texture);
    gDPSetColor(gfx++, G_SETPRIMCOLOR, this->color.rgba);
    gDPSetColor(gfx++, G_SETENVCOLOR, this->color.rgba);
    gSPMatrix(gfx++, &this->projection, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_PROJECTION);
    gSPPerspNormalize(gfx++, this->normal);
    gSPMatrix(gfx++, &this->lookAt, G_MTX_NOPUSH | G_MTX_MUL | G_MTX_PROJECTION);

    guScale(&modelView[0], scale, scale, 1.0f);
    gSPMatrix(gfx++, &modelView[0], G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);

    gSPDisplayList(gfx++, sTransCircleDL);
    gDPPipeSync(gfx++);
    *gfxP = gfx;
}

// Inside each ocarina song wipe draw (the cone around the camera when a song plays), right after it's turned to face
// the camera. Zelda's Lullaby and Song of Time's cone is as wide as a 4:3 screen, so it's stretched across by however
// much wider this one is.
void Tml_WidenSongWipe(void) {
    Matrix_Scale(aspect_scale(), 1.0f, 1.0f, MTXMODE_APPLY);
}

// Epona's Song and Saria's Song use a narrower cone whose open end doesn't reach a 4:3 screen's corners either. Its
// ten sided ring of 300 at the open end is 330 in front of the camera once it's out, so it reaches 0.865 out per 1 in
// front between its points. It's scaled to cover the corners at the camera's FOV too.
#define SONG_CONE_REACH 0.865f

void Tml_WidenSongCone(PlayState* play) {
    f32 half = play->view.fovy * (M_PI / 360.0f);
    f32 up = sinf(half) / cosf(half);
    f32 across = up * ORIGINAL_ASPECT;
    f32 corner = sqrtf(up * up + across * across);
    f32 grow = corner / SONG_CONE_REACH * 1.05f;

    if (grow < 1.0f) {
        grow = 1.0f;
    }
    Matrix_Scale(aspect_scale() * grow, grow, 1.0f, MTXMODE_APPLY);
}
