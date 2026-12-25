#include "patches.h"
#include "game_hooks.h"
#include "transform_ids.h"

#include "actor.h"
#include "animation.h"
#include "effect.h"
#include "fault.h"
#include "gfx.h"
#include "light.h"
#include "play_state.h"
#include "segmented_address.h"
#include "skin.h"
#include "skin_matrix.h"
#include "sys_matrix.h"
#include "z_lib.h"

void Actor_FaultPrint(Actor* actor, char* command);
void Actor_SetWorldToHome(Actor* actor);
void Actor_SetShapeRotToWorld(Actor* actor);
extern MtxF gSkinLimbMatrices[60];

// Matrix group tags for actors so RT64 can interpolate them at high framerates. Every actor gets an id on spawn, see
// ACTOR_TAG.

// an actor that moved farther than this in one frame teleported, don't interpolate it
#define TELEPORT_DIST 200.0f

static u16 sNextActorTag = 0;

static Actor* sDrawActor = NULL;
static u32 sSkeletonCount = 0;
static u32 sLimbBase = 0;
static s32 sDrawSkipped = false;
// set by a draw that tags its own matrices
static s32 sDrawTaggedItself = false;
// a frame where everything draws in place without interpolation, see actors_skip_interpolation
static u32 sSkipFrame = 0xFFFFFFFF;

void actors_skip_interpolation(PlayState* play) {
    sSkipFrame = play->state.frames;
}

void actor_assign_transform_id(Actor* actor) {
    sNextActorTag++;
    if (sNextActorTag == 0) {
        sNextActorTag = 1;
    }
    ACTOR_TAG(actor) = sNextActorTag;
}

u32 actor_transform_id(Actor* actor) {
    return ACTOR_TRANSFORM_ID_START + ACTOR_TAG(actor) * ACTOR_TRANSFORM_ID_COUNT;
}

static u32 skeleton_begin(void) {
    u32 prev = sLimbBase;

    if ((sDrawActor != NULL) && (ACTOR_TAG(sDrawActor) != 0) && (sSkeletonCount < ACTOR_SKELETON_MAX)) {
        sLimbBase = actor_transform_id(sDrawActor) + sSkeletonCount * ACTOR_SKELETON_ID_COUNT;
        sSkeletonCount++;
    } else {
        sLimbBase = 0;
    }
    return prev;
}

static void skeleton_end(u32 prev) {
    sLimbBase = prev;
}

static Gfx* push_group(Gfx* gfx, u32 id, s32 verts) {
    if (sDrawSkipped) {
        gEXMatrixGroupDecomposedSkipAll(gfx++, id, G_EX_PUSH, G_MTX_MODELVIEW, G_EX_EDIT_NONE);
    } else if (verts) {
        gEXMatrixGroupDecomposedVerts(gfx++, id, G_EX_PUSH, G_MTX_MODELVIEW, G_EX_EDIT_ALLOW);
    } else {
        gEXMatrixGroupDecomposedNormal(gfx++, id, G_EX_PUSH, G_MTX_MODELVIEW, G_EX_EDIT_ALLOW);
    }
    return gfx;
}

// One of an actor draw's own matrix groups, for draws that tag their matrices themselves. Pop with
// gEXPopMatrixGroup.
Gfx* actor_push_self_group(Gfx* gfx, Actor* actor, u32 index, s32 verts) {
    sDrawTaggedItself = true;
    if (ACTOR_TAG(actor) == 0) {
        gEXMatrixGroupNoInterpolate(gfx++, G_EX_PUSH, G_MTX_MODELVIEW, G_EX_EDIT_NONE);
        return gfx;
    }
    return push_group(gfx, actor_transform_id(actor) + ACTOR_SELF_ID_OFFSET + index, verts);
}

// Same, for a piece of the draw that jumped somewhere new this frame and shouldn't slide there.
Gfx* actor_push_self_group_jumped(Gfx* gfx, Actor* actor, u32 index) {
    sDrawTaggedItself = true;
    if (ACTOR_TAG(actor) == 0) {
        gEXMatrixGroupNoInterpolate(gfx++, G_EX_PUSH, G_MTX_MODELVIEW, G_EX_EDIT_NONE);
        return gfx;
    }
    gEXMatrixGroupDecomposedSkipAll(gfx++, actor_transform_id(actor) + ACTOR_SELF_ID_OFFSET + index, G_EX_PUSH,
                                    G_MTX_MODELVIEW, G_EX_EDIT_NONE);
    return gfx;
}

static Gfx* push_limb(Gfx* gfx, s32 limbIndex) {
    if (sLimbBase != 0) {
        gfx = push_group(gfx, sLimbBase + limbIndex, false);
    }
    return gfx;
}

static Gfx* push_post_limb(Gfx* gfx, s32 limbIndex) {
    if (sLimbBase != 0) {
        gfx = push_group(gfx, sLimbBase + ACTOR_POST_LIMB_OFFSET + limbIndex, false);
    }
    return gfx;
}

static Gfx* pop_limb(Gfx* gfx) {
    if (sLimbBase != 0) {
        gEXPopMatrixGroup(gfx++, G_MTX_MODELVIEW);
    }
    return gfx;
}

RECOMP_PATCH void Actor_Init(Actor* actor, PlayState* play) {
    actor_assign_transform_id(actor);

    Actor_SetWorldToHome(actor);
    Actor_SetShapeRotToWorld(actor);
    Actor_SetFocus(actor, 0.0f);
    Math_Vec3f_Copy(&actor->prevPos, &actor->world.pos);
    Actor_SetScale(actor, 0.01f);
    actor->attentionRangeType = ATTENTION_RANGE_3;
    actor->minVelocityY = -20.0f;
    actor->xyzDistToPlayerSq = MAXFLOAT;
    actor->naviEnemyId = NAVI_ENEMY_NONE;
    actor->cullingVolumeDistance = 1000.0f;
    actor->cullingVolumeScale = 350.0f;
    actor->cullingVolumeDownward = 700.0f;
    CollisionCheck_InitInfo(&actor->colChkInfo);
    actor->floorBgId = BGCHECK_SCENE;
    ActorShape_Init(&actor->shape, 0.0f, NULL, 0.0f);
    if (Object_IsLoaded(&play->objectCtx, actor->objectSlot)) {
        Actor_SetObjectDependency(play, actor);
        actor->init(actor, play);
        actor->init = NULL;
    }
}

static s32 count_matrices(Gfx* start, Gfx* end) {
    s32 count = 0;

    for (; start < end; start++) {
        if ((start->words.w0 >> 24) == G_MTX) {
            count++;
        }
    }
    return count;
}

// The post-limb groups only cover the opaque list. Link draws the bow and slingshot strings on the translucent one from
// his hand's post-limb draw, so room is kept for a group there too, filled in only if a matrix was loaded.
static Gfx* xlu_post_limb_begin(Gfx* xlu, Gfx** slot, s32 limbIndex) {
    *slot = NULL;
    if (sLimbBase != 0 && sDrawActor != NULL && sDrawActor->id == ACTOR_PLAYER && limbIndex >= 0 &&
        limbIndex < ACTOR_POST_LIMB_XLU_MAX) {
        *slot = xlu;
        gDPNoOp(xlu++);
        gDPNoOp(xlu++);
    }
    return xlu;
}

static Gfx* xlu_post_limb_end(Gfx* xlu, Gfx* slot, s32 limbIndex) {
    if (slot != NULL && count_matrices(slot, xlu) > 0) {
        push_group(slot, actor_transform_id(sDrawActor) + ACTOR_POST_LIMB_XLU_OFFSET + limbIndex, false);
        gEXPopMatrixGroup(xlu++, G_MTX_MODELVIEW);
    }
    return xlu;
}

// actors that load a single matrix (no skeleton) get it tagged with the actor id
static void tag_actor_displaylists(Actor* actor, PlayState* play, Gfx* opaSlot, Gfx* xluSlot) {
    OPEN_DISPS(play->state.gfxCtx, "", 0);

    s32 opaCount = count_matrices(opaSlot, POLY_OPA_DISP);
    s32 xluCount = count_matrices(xluSlot, POLY_XLU_DISP);

    if ((opaCount <= 1) && (xluCount <= 1) && (ACTOR_TAG(actor) != 0) && !sDrawTaggedItself) {
        u32 id = actor_transform_id(actor);
        s32 animatedVertices = Game_ActorHasAnimatedVertices(actor, play);

        if (opaCount == 1) {
            push_group(opaSlot, id + ACTOR_OPA_ID_OFFSET, animatedVertices);
            gEXPopMatrixGroup(POLY_OPA_DISP++, G_MTX_MODELVIEW);
        }
        if (xluCount == 1) {
            push_group(xluSlot, id + ACTOR_XLU_ID_OFFSET, animatedVertices);
            gEXPopMatrixGroup(POLY_XLU_DISP++, G_MTX_MODELVIEW);
        }
    }

    CLOSE_DISPS(play->state.gfxCtx, "", 0);
}

static s32 actor_teleported(Actor* actor) {
    f32 dx = actor->world.pos.x - actor->prevPos.x;
    f32 dy = actor->world.pos.y - actor->prevPos.y;
    f32 dz = actor->world.pos.z - actor->prevPos.z;

    return SQ(dx) + SQ(dy) + SQ(dz) > SQ(TELEPORT_DIST);
}

RECOMP_PATCH void Actor_Draw(PlayState* play, Actor* actor) {
    FaultClient faultClient;
    Lights* lights;
    s32 filtered;

    Fault_AddClient(&faultClient, Actor_FaultPrint, actor, "Actor_draw");

    // The color filter (the red flash when an enemy is hit) is counted down in update, which an actor outside its culling
    // volume doesn't get. One that's still drawn (draw culling off, or still inside the widescreen volume) would stay red,
    // so the draw counts it down instead.
    if (actor->colorFilterTimer != 0 && actor->freezeTimer == 0 &&
        !(actor->flags & (ACTOR_FLAG_UPDATE_CULLING_DISABLED | ACTOR_FLAG_INSIDE_CULLING_VOLUME))) {
        actor->colorFilterTimer--;
    }
    filtered = actor->colorFilterTimer != 0;

    OPEN_DISPS(play->state.gfxCtx, "../z_actor.c", 6035);

    lights = LightContext_NewLights(&play->lightCtx, play->state.gfxCtx);

    Lights_BindAll(lights, play->lightCtx.listHead,
                   (actor->flags & ACTOR_FLAG_IGNORE_POINT_LIGHTS) ? NULL : &actor->world.pos);
    Lights_Draw(lights, play->state.gfxCtx);

    if (actor->flags & ACTOR_FLAG_IGNORE_QUAKE) {
        Matrix_SetTranslateRotateYXZ(actor->world.pos.x + play->mainCamera.quakeOffset.x,
                                     actor->world.pos.y +
                                         ((actor->shape.yOffset * actor->scale.y) + play->mainCamera.quakeOffset.y),
                                     actor->world.pos.z + play->mainCamera.quakeOffset.z, &actor->shape.rot);
    } else {
        Matrix_SetTranslateRotateYXZ(actor->world.pos.x, actor->world.pos.y + (actor->shape.yOffset * actor->scale.y),
                                     actor->world.pos.z, &actor->shape.rot);
    }

    Matrix_Scale(actor->scale.x, actor->scale.y, actor->scale.z, MTXMODE_APPLY);
    Actor_SetObjectDependency(play, actor);

    gSPSegment(POLY_OPA_DISP++, 0x06, play->objectCtx.slots[actor->objectSlot].segment);
    gSPSegment(POLY_XLU_DISP++, 0x06, play->objectCtx.slots[actor->objectSlot].segment);

    if (filtered) {
        Color_RGBA8 color = { 0, 0, 0, 255 };

        if (actor->colorFilterParams & COLORFILTER_COLORFLAG_GRAY) {
            color.r = color.g = color.b = COLORFILTER_GET_COLORINTENSITY(actor->colorFilterParams) | 7;
        } else if (actor->colorFilterParams & COLORFILTER_COLORFLAG_RED) {
            color.r = COLORFILTER_GET_COLORINTENSITY(actor->colorFilterParams) | 7;
        } else {
            color.b = COLORFILTER_GET_COLORINTENSITY(actor->colorFilterParams) | 7;
        }

        if (actor->colorFilterParams & COLORFILTER_BUFFLAG_XLU) {
            func_80026860(play, &color, actor->colorFilterTimer, COLORFILTER_GET_DURATION(actor->colorFilterParams));
        } else {
            func_80026400(play, &color, actor->colorFilterTimer, COLORFILTER_GET_DURATION(actor->colorFilterParams));
        }
    }

    Actor* prevActor = sDrawActor;
    u32 prevSkeletonCount = sSkeletonCount;
    u32 prevLimbBase = sLimbBase;
    s32 prevSkipped = sDrawSkipped;
    s32 prevTaggedItself = sDrawTaggedItself;

    sDrawActor = actor;
    sSkeletonCount = 0;
    sLimbBase = 0;
    sDrawSkipped = actor_teleported(actor) || (play->state.frames == sSkipFrame);
    sDrawTaggedItself = false;

    // room for a matrix group command before whatever the actor draws
    Gfx* opaSlot = POLY_OPA_DISP;
    Gfx* xluSlot = POLY_XLU_DISP;
    gDPNoOp(POLY_OPA_DISP++);
    gDPNoOp(POLY_OPA_DISP++);
    gDPNoOp(POLY_XLU_DISP++);
    gDPNoOp(POLY_XLU_DISP++);

    actor->draw(actor, play);

    tag_actor_displaylists(actor, play, opaSlot, xluSlot);

    sDrawActor = prevActor;
    sSkeletonCount = prevSkeletonCount;
    sLimbBase = prevLimbBase;
    sDrawSkipped = prevSkipped;
    sDrawTaggedItself = prevTaggedItself;

    if (filtered) {
        if (actor->colorFilterParams & COLORFILTER_BUFFLAG_XLU) {
            func_80026A6C(play);
        } else {
            func_80026608(play);
        }
    }

    if (actor->shape.shadowDraw != NULL) {
        actor->shape.shadowDraw(actor, lights, play);
    }

    CLOSE_DISPS(play->state.gfxCtx, "../z_actor.c", 6119);

    Fault_RemoveClient(&faultClient);
}

RECOMP_PATCH void SkelAnime_DrawLimbLod(PlayState* play, s32 limbIndex, void** skeleton, Vec3s* jointTable,
                                        OverrideLimbDrawOpa overrideLimbDraw, PostLimbDrawOpa postLimbDraw, void* arg,
                                        s32 lod) {
    LodLimb* limb;
    Gfx* dList;
    Vec3f pos;
    Vec3s rot;

    OPEN_DISPS(play->state.gfxCtx, "../z_skelanime.c", 773);

    Matrix_Push();
    limb = (LodLimb*)SEGMENTED_TO_VIRTUAL(skeleton[limbIndex]);
    limbIndex++;
    rot = jointTable[limbIndex];

    pos.x = limb->jointPos.x;
    pos.y = limb->jointPos.y;
    pos.z = limb->jointPos.z;

    dList = limb->dLists[lod];

    POLY_OPA_DISP = push_limb(POLY_OPA_DISP, limbIndex);

    if ((overrideLimbDraw == NULL) || !overrideLimbDraw(play, limbIndex, &dList, &pos, &rot, arg)) {
        Matrix_TranslateRotateZYX(&pos, &rot);
        if (dList != NULL) {
            MATRIX_FINALIZE_AND_LOAD(POLY_OPA_DISP++, play->state.gfxCtx, "../z_skelanime.c", 805);
            gSPDisplayList(POLY_OPA_DISP++, dList);
        }
    }

    POLY_OPA_DISP = pop_limb(POLY_OPA_DISP);
    POLY_OPA_DISP = push_post_limb(POLY_OPA_DISP, limbIndex);
    Gfx* xluPostSlot;
    POLY_XLU_DISP = xlu_post_limb_begin(POLY_XLU_DISP, &xluPostSlot, limbIndex);

    if (postLimbDraw != NULL) {
        postLimbDraw(play, limbIndex, &dList, &rot, arg);
    }

    POLY_OPA_DISP = pop_limb(POLY_OPA_DISP);
    POLY_XLU_DISP = xlu_post_limb_end(POLY_XLU_DISP, xluPostSlot, limbIndex);

    if (limb->child != LIMB_DONE) {
        SkelAnime_DrawLimbLod(play, limb->child, skeleton, jointTable, overrideLimbDraw, postLimbDraw, arg, lod);
    }

    Matrix_Pop();

    if (limb->sibling != LIMB_DONE) {
        SkelAnime_DrawLimbLod(play, limb->sibling, skeleton, jointTable, overrideLimbDraw, postLimbDraw, arg, lod);
    }

    CLOSE_DISPS(play->state.gfxCtx, "../z_skelanime.c", 821);
}

RECOMP_PATCH void SkelAnime_DrawLod(PlayState* play, void** skeleton, Vec3s* jointTable,
                                    OverrideLimbDrawOpa overrideLimbDraw, PostLimbDrawOpa postLimbDraw, void* arg,
                                    s32 lod) {
    LodLimb* rootLimb;
    Gfx* dList;
    Vec3f pos;
    Vec3s rot;

    if (skeleton == NULL) {
        return;
    }

    u32 prevBase = skeleton_begin();

    OPEN_DISPS(play->state.gfxCtx, "../z_skelanime.c", 849);

    Matrix_Push();

    rootLimb = (LodLimb*)SEGMENTED_TO_VIRTUAL(skeleton[0]);
    pos.x = jointTable[0].x;
    pos.y = jointTable[0].y;
    pos.z = jointTable[0].z;

    rot = jointTable[1];
    dList = rootLimb->dLists[lod];

    POLY_OPA_DISP = push_limb(POLY_OPA_DISP, 1);

    if ((overrideLimbDraw == NULL) || !overrideLimbDraw(play, 1, &dList, &pos, &rot, arg)) {
        Matrix_TranslateRotateZYX(&pos, &rot);
        if (dList != NULL) {
            MATRIX_FINALIZE_AND_LOAD(POLY_OPA_DISP++, play->state.gfxCtx, "../z_skelanime.c", 881);
            gSPDisplayList(POLY_OPA_DISP++, dList);
        }
    }

    POLY_OPA_DISP = pop_limb(POLY_OPA_DISP);
    POLY_OPA_DISP = push_post_limb(POLY_OPA_DISP, 1);
    Gfx* xluPostSlot;
    POLY_XLU_DISP = xlu_post_limb_begin(POLY_XLU_DISP, &xluPostSlot, 1);

    if (postLimbDraw != NULL) {
        postLimbDraw(play, 1, &dList, &rot, arg);
    }

    POLY_OPA_DISP = pop_limb(POLY_OPA_DISP);
    POLY_XLU_DISP = xlu_post_limb_end(POLY_XLU_DISP, xluPostSlot, 1);

    if (rootLimb->child != LIMB_DONE) {
        SkelAnime_DrawLimbLod(play, rootLimb->child, skeleton, jointTable, overrideLimbDraw, postLimbDraw, arg, lod);
    }

    Matrix_Pop();

    CLOSE_DISPS(play->state.gfxCtx, "../z_skelanime.c", 894);

    skeleton_end(prevBase);
}

RECOMP_PATCH void SkelAnime_DrawFlexLimbLod(PlayState* play, s32 limbIndex, void** skeleton, Vec3s* jointTable,
                                            OverrideLimbDrawOpa overrideLimbDraw, PostLimbDrawOpa postLimbDraw,
                                            void* arg, s32 lod, Mtx** mtx) {
    LodLimb* limb;
    Gfx* newDList;
    Gfx* limbDList;
    Vec3f pos;
    Vec3s rot;

    OPEN_DISPS(play->state.gfxCtx, "../z_skelanime.c", 946);

    Matrix_Push();

    limb = (LodLimb*)SEGMENTED_TO_VIRTUAL(skeleton[limbIndex]);
    limbIndex++;

    rot = jointTable[limbIndex];

    pos.x = limb->jointPos.x;
    pos.y = limb->jointPos.y;
    pos.z = limb->jointPos.z;

    newDList = limbDList = limb->dLists[lod];

    POLY_OPA_DISP = push_limb(POLY_OPA_DISP, limbIndex);

    if ((overrideLimbDraw == NULL) || !overrideLimbDraw(play, limbIndex, &newDList, &pos, &rot, arg)) {
        Matrix_TranslateRotateZYX(&pos, &rot);
        if (newDList != NULL) {
            MATRIX_TO_MTX(*mtx, "../z_skelanime.c", 945);
            gSPMatrix(POLY_OPA_DISP++, *mtx, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
            gSPDisplayList(POLY_OPA_DISP++, newDList);
            (*mtx)++;
        } else if (limbDList != NULL) {
            MATRIX_TO_MTX(*mtx, "../z_skelanime.c", 954);
            (*mtx)++;
        }
    }

    POLY_OPA_DISP = pop_limb(POLY_OPA_DISP);
    POLY_OPA_DISP = push_post_limb(POLY_OPA_DISP, limbIndex);
    Gfx* xluPostSlot;
    POLY_XLU_DISP = xlu_post_limb_begin(POLY_XLU_DISP, &xluPostSlot, limbIndex);

    if (postLimbDraw != NULL) {
        postLimbDraw(play, limbIndex, &limbDList, &rot, arg);
    }

    POLY_OPA_DISP = pop_limb(POLY_OPA_DISP);
    POLY_XLU_DISP = xlu_post_limb_end(POLY_XLU_DISP, xluPostSlot, limbIndex);

    if (limb->child != LIMB_DONE) {
        SkelAnime_DrawFlexLimbLod(play, limb->child, skeleton, jointTable, overrideLimbDraw, postLimbDraw, arg, lod,
                                  mtx);
    }

    Matrix_Pop();

    if (limb->sibling != LIMB_DONE) {
        SkelAnime_DrawFlexLimbLod(play, limb->sibling, skeleton, jointTable, overrideLimbDraw, postLimbDraw, arg, lod,
                                  mtx);
    }

    CLOSE_DISPS(play->state.gfxCtx, "../z_skelanime.c", 949);
}

RECOMP_PATCH void SkelAnime_DrawFlexLod(PlayState* play, void** skeleton, Vec3s* jointTable, s32 dListCount,
                                        OverrideLimbDrawOpa overrideLimbDraw, PostLimbDrawOpa postLimbDraw, void* arg,
                                        s32 lod) {
    LodLimb* rootLimb;
    Gfx* newDList;
    Gfx* limbDList;
    Vec3f pos;
    Vec3s rot;
    Mtx* mtx = GRAPH_ALLOC(play->state.gfxCtx, dListCount * sizeof(Mtx));

    if (skeleton == NULL) {
        return;
    }

    u32 prevBase = skeleton_begin();

    OPEN_DISPS(play->state.gfxCtx, "../z_skelanime.c", 1000);

    gSPSegment(POLY_OPA_DISP++, 0xD, mtx);
    Matrix_Push();

    rootLimb = (LodLimb*)SEGMENTED_TO_VIRTUAL(skeleton[0]);
    pos.x = jointTable[0].x;
    pos.y = jointTable[0].y;
    pos.z = jointTable[0].z;

    rot = jointTable[1];

    newDList = limbDList = rootLimb->dLists[lod];

    POLY_OPA_DISP = push_limb(POLY_OPA_DISP, 1);

    if ((overrideLimbDraw == NULL) || !overrideLimbDraw(play, 1, &newDList, &pos, &rot, arg)) {
        Matrix_TranslateRotateZYX(&pos, &rot);
        if (newDList != NULL) {
            MATRIX_TO_MTX(mtx, "../z_skelanime.c", 1033);
            gSPMatrix(POLY_OPA_DISP++, mtx, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
            gSPDisplayList(POLY_OPA_DISP++, newDList);
            mtx++;
        } else if (limbDList != NULL) {
            MATRIX_TO_MTX(mtx, "../z_skelanime.c", 1040);
            mtx++;
        }
    }

    POLY_OPA_DISP = pop_limb(POLY_OPA_DISP);
    POLY_OPA_DISP = push_post_limb(POLY_OPA_DISP, 1);
    Gfx* xluPostSlot;
    POLY_XLU_DISP = xlu_post_limb_begin(POLY_XLU_DISP, &xluPostSlot, 1);

    if (postLimbDraw != NULL) {
        postLimbDraw(play, 1, &limbDList, &rot, arg);
    }

    POLY_OPA_DISP = pop_limb(POLY_OPA_DISP);
    POLY_XLU_DISP = xlu_post_limb_end(POLY_XLU_DISP, xluPostSlot, 1);

    if (rootLimb->child != LIMB_DONE) {
        SkelAnime_DrawFlexLimbLod(play, rootLimb->child, skeleton, jointTable, overrideLimbDraw, postLimbDraw, arg, lod,
                                  &mtx);
    }

    Matrix_Pop();

    CLOSE_DISPS(play->state.gfxCtx, "../z_skelanime.c", 1053);

    skeleton_end(prevBase);
}

RECOMP_PATCH void SkelAnime_DrawLimbOpa(PlayState* play, s32 limbIndex, void** skeleton, Vec3s* jointTable,
                                        OverrideLimbDrawOpa overrideLimbDraw, PostLimbDrawOpa postLimbDraw, void* arg) {
    StandardLimb* limb;
    Gfx* dList;
    Vec3f pos;
    Vec3s rot;

    OPEN_DISPS(play->state.gfxCtx, "../z_skelanime.c", 1076);
    Matrix_Push();

    limb = (StandardLimb*)SEGMENTED_TO_VIRTUAL(skeleton[limbIndex]);
    limbIndex++;
    rot = jointTable[limbIndex];
    pos.x = limb->jointPos.x;
    pos.y = limb->jointPos.y;
    pos.z = limb->jointPos.z;
    dList = limb->dList;

    POLY_OPA_DISP = push_limb(POLY_OPA_DISP, limbIndex);

    if ((overrideLimbDraw == NULL) || !overrideLimbDraw(play, limbIndex, &dList, &pos, &rot, arg)) {
        Matrix_TranslateRotateZYX(&pos, &rot);
        if (dList != NULL) {
            MATRIX_FINALIZE_AND_LOAD(POLY_OPA_DISP++, play->state.gfxCtx, "../z_skelanime.c", 1103);
            gSPDisplayList(POLY_OPA_DISP++, dList);
        }
    }

    POLY_OPA_DISP = pop_limb(POLY_OPA_DISP);
    POLY_OPA_DISP = push_post_limb(POLY_OPA_DISP, limbIndex);
    Gfx* xluPostSlot;
    POLY_XLU_DISP = xlu_post_limb_begin(POLY_XLU_DISP, &xluPostSlot, limbIndex);

    if (postLimbDraw != NULL) {
        postLimbDraw(play, limbIndex, &dList, &rot, arg);
    }

    POLY_OPA_DISP = pop_limb(POLY_OPA_DISP);
    POLY_XLU_DISP = xlu_post_limb_end(POLY_XLU_DISP, xluPostSlot, limbIndex);

    if (limb->child != LIMB_DONE) {
        SkelAnime_DrawLimbOpa(play, limb->child, skeleton, jointTable, overrideLimbDraw, postLimbDraw, arg);
    }

    Matrix_Pop();

    if (limb->sibling != LIMB_DONE) {
        SkelAnime_DrawLimbOpa(play, limb->sibling, skeleton, jointTable, overrideLimbDraw, postLimbDraw, arg);
    }
    CLOSE_DISPS(play->state.gfxCtx, "../z_skelanime.c", 1121);
}

RECOMP_PATCH void SkelAnime_DrawOpa(PlayState* play, void** skeleton, Vec3s* jointTable,
                                    OverrideLimbDrawOpa overrideLimbDraw, PostLimbDrawOpa postLimbDraw, void* arg) {
    StandardLimb* rootLimb;
    Gfx* dList;
    Vec3f pos;
    Vec3s rot;

    if (skeleton == NULL) {
        return;
    }

    u32 prevBase = skeleton_begin();

    OPEN_DISPS(play->state.gfxCtx, "../z_skelanime.c", 1148);

    Matrix_Push();
    rootLimb = (StandardLimb*)SEGMENTED_TO_VIRTUAL(skeleton[0]);

    pos.x = jointTable[0].x;
    pos.y = jointTable[0].y;
    pos.z = jointTable[0].z;

    rot = jointTable[1];
    dList = rootLimb->dList;

    POLY_OPA_DISP = push_limb(POLY_OPA_DISP, 1);

    if ((overrideLimbDraw == NULL) || !overrideLimbDraw(play, 1, &dList, &pos, &rot, arg)) {
        Matrix_TranslateRotateZYX(&pos, &rot);
        if (dList != NULL) {
            MATRIX_FINALIZE_AND_LOAD(POLY_OPA_DISP++, play->state.gfxCtx, "../z_skelanime.c", 1176);
            gSPDisplayList(POLY_OPA_DISP++, dList);
        }
    }

    POLY_OPA_DISP = pop_limb(POLY_OPA_DISP);
    POLY_OPA_DISP = push_post_limb(POLY_OPA_DISP, 1);
    Gfx* xluPostSlot;
    POLY_XLU_DISP = xlu_post_limb_begin(POLY_XLU_DISP, &xluPostSlot, 1);

    if (postLimbDraw != NULL) {
        postLimbDraw(play, 1, &dList, &rot, arg);
    }

    POLY_OPA_DISP = pop_limb(POLY_OPA_DISP);
    POLY_XLU_DISP = xlu_post_limb_end(POLY_XLU_DISP, xluPostSlot, 1);

    if (rootLimb->child != LIMB_DONE) {
        SkelAnime_DrawLimbOpa(play, rootLimb->child, skeleton, jointTable, overrideLimbDraw, postLimbDraw, arg);
    }

    Matrix_Pop();

    CLOSE_DISPS(play->state.gfxCtx, "../z_skelanime.c", 1190);

    skeleton_end(prevBase);
}

RECOMP_PATCH void SkelAnime_DrawFlexLimbOpa(PlayState* play, s32 limbIndex, void** skeleton, Vec3s* jointTable,
                                            OverrideLimbDrawOpa overrideLimbDraw, PostLimbDrawOpa postLimbDraw,
                                            void* arg, Mtx** limbMatrices) {
    StandardLimb* limb;
    Gfx* newDList;
    Gfx* limbDList;
    Vec3f pos;
    Vec3s rot;

    OPEN_DISPS(play->state.gfxCtx, "../z_skelanime.c", 1214);

    Matrix_Push();

    limb = (StandardLimb*)SEGMENTED_TO_VIRTUAL(skeleton[limbIndex]);
    limbIndex++;
    rot = jointTable[limbIndex];

    pos.x = limb->jointPos.x;
    pos.y = limb->jointPos.y;
    pos.z = limb->jointPos.z;

    newDList = limbDList = limb->dList;

    POLY_OPA_DISP = push_limb(POLY_OPA_DISP, limbIndex);

    if ((overrideLimbDraw == NULL) || !overrideLimbDraw(play, limbIndex, &newDList, &pos, &rot, arg)) {
        Matrix_TranslateRotateZYX(&pos, &rot);
        if (newDList != NULL) {
            MATRIX_TO_MTX(*limbMatrices, "../z_skelanime.c", 1242);
            gSPMatrix(POLY_OPA_DISP++, *limbMatrices, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
            gSPDisplayList(POLY_OPA_DISP++, newDList);
            (*limbMatrices)++;
        } else if (limbDList != NULL) {
            MATRIX_TO_MTX(*limbMatrices, "../z_skelanime.c", 1249);
            (*limbMatrices)++;
        }
    }

    POLY_OPA_DISP = pop_limb(POLY_OPA_DISP);
    POLY_OPA_DISP = push_post_limb(POLY_OPA_DISP, limbIndex);
    Gfx* xluPostSlot;
    POLY_XLU_DISP = xlu_post_limb_begin(POLY_XLU_DISP, &xluPostSlot, limbIndex);

    if (postLimbDraw != NULL) {
        postLimbDraw(play, limbIndex, &limbDList, &rot, arg);
    }

    POLY_OPA_DISP = pop_limb(POLY_OPA_DISP);
    POLY_XLU_DISP = xlu_post_limb_end(POLY_XLU_DISP, xluPostSlot, limbIndex);

    if (limb->child != LIMB_DONE) {
        SkelAnime_DrawFlexLimbOpa(play, limb->child, skeleton, jointTable, overrideLimbDraw, postLimbDraw, arg,
                                  limbMatrices);
    }

    Matrix_Pop();

    if (limb->sibling != LIMB_DONE) {
        SkelAnime_DrawFlexLimbOpa(play, limb->sibling, skeleton, jointTable, overrideLimbDraw, postLimbDraw, arg,
                                  limbMatrices);
    }
    CLOSE_DISPS(play->state.gfxCtx, "../z_skelanime.c", 1265);
}

RECOMP_PATCH void SkelAnime_DrawFlexOpa(PlayState* play, void** skeleton, Vec3s* jointTable, s32 dListCount,
                                        OverrideLimbDrawOpa overrideLimbDraw, PostLimbDrawOpa postLimbDraw, void* arg) {
    StandardLimb* rootLimb;
    Gfx* newDList;
    Gfx* limbDList;
    Vec3f pos;
    Vec3s rot;
    Mtx* mtx = GRAPH_ALLOC(play->state.gfxCtx, dListCount * sizeof(Mtx));

    if (skeleton == NULL) {
        return;
    }

    u32 prevBase = skeleton_begin();

    OPEN_DISPS(play->state.gfxCtx, "../z_skelanime.c", 1294);

    gSPSegment(POLY_OPA_DISP++, 0xD, mtx);

    Matrix_Push();

    rootLimb = SEGMENTED_TO_VIRTUAL(skeleton[0]);

    pos.x = jointTable[0].x;
    pos.y = jointTable[0].y;
    pos.z = jointTable[0].z;

    rot = jointTable[1];

    newDList = limbDList = rootLimb->dList;

    POLY_OPA_DISP = push_limb(POLY_OPA_DISP, 1);

    if ((overrideLimbDraw == NULL) || !overrideLimbDraw(play, 1, &newDList, &pos, &rot, arg)) {
        Matrix_TranslateRotateZYX(&pos, &rot);
        if (newDList != NULL) {
            MATRIX_TO_MTX(mtx, "../z_skelanime.c", 1327);
            gSPMatrix(POLY_OPA_DISP++, mtx, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
            gSPDisplayList(POLY_OPA_DISP++, newDList);
            mtx++;
        } else if (limbDList != NULL) {
            MATRIX_TO_MTX(mtx, "../z_skelanime.c", 1334);
            mtx++;
        }
    }

    POLY_OPA_DISP = pop_limb(POLY_OPA_DISP);
    POLY_OPA_DISP = push_post_limb(POLY_OPA_DISP, 1);
    Gfx* xluPostSlot;
    POLY_XLU_DISP = xlu_post_limb_begin(POLY_XLU_DISP, &xluPostSlot, 1);

    if (postLimbDraw != NULL) {
        postLimbDraw(play, 1, &limbDList, &rot, arg);
    }

    POLY_OPA_DISP = pop_limb(POLY_OPA_DISP);
    POLY_XLU_DISP = xlu_post_limb_end(POLY_XLU_DISP, xluPostSlot, 1);

    if (rootLimb->child != LIMB_DONE) {
        SkelAnime_DrawFlexLimbOpa(play, rootLimb->child, skeleton, jointTable, overrideLimbDraw, postLimbDraw, arg,
                                  &mtx);
    }

    Matrix_Pop();
    CLOSE_DISPS(play->state.gfxCtx, "../z_skelanime.c", 1347);

    skeleton_end(prevBase);
}

RECOMP_PATCH Gfx* SkelAnime_DrawLimb(PlayState* play, s32 limbIndex, void** skeleton, Vec3s* jointTable,
                                     OverrideLimbDraw overrideLimbDraw, PostLimbDraw postLimbDraw, void* arg,
                                     Gfx* gfx) {
    StandardLimb* limb;
    Gfx* dList;
    Vec3f pos;
    Vec3s rot;

    Matrix_Push();

    limb = (StandardLimb*)SEGMENTED_TO_VIRTUAL(skeleton[limbIndex]);
    limbIndex++;

    rot = jointTable[limbIndex];

    pos.x = limb->jointPos.x;
    pos.y = limb->jointPos.y;
    pos.z = limb->jointPos.z;

    dList = limb->dList;

    gfx = push_limb(gfx, limbIndex);

    if ((overrideLimbDraw == NULL) || !overrideLimbDraw(play, limbIndex, &dList, &pos, &rot, arg, &gfx)) {
        Matrix_TranslateRotateZYX(&pos, &rot);
        if (dList != NULL) {
            MATRIX_FINALIZE_AND_LOAD(gfx++, play->state.gfxCtx, "../z_skelanime.c", 1489);
            gSPDisplayList(gfx++, dList);
        }
    }

    gfx = pop_limb(gfx);
    gfx = push_post_limb(gfx, limbIndex);

    if (postLimbDraw != NULL) {
        postLimbDraw(play, limbIndex, &dList, &rot, arg, &gfx);
    }

    gfx = pop_limb(gfx);

    if (limb->child != LIMB_DONE) {
        gfx = SkelAnime_DrawLimb(play, limb->child, skeleton, jointTable, overrideLimbDraw, postLimbDraw, arg, gfx);
    }

    Matrix_Pop();

    if (limb->sibling != LIMB_DONE) {
        gfx = SkelAnime_DrawLimb(play, limb->sibling, skeleton, jointTable, overrideLimbDraw, postLimbDraw, arg, gfx);
    }

    return gfx;
}

RECOMP_PATCH Gfx* SkelAnime_Draw(PlayState* play, void** skeleton, Vec3s* jointTable, OverrideLimbDraw overrideLimbDraw,
                                 PostLimbDraw postLimbDraw, void* arg, Gfx* gfx) {
    StandardLimb* rootLimb;
    Gfx* dList;
    Vec3f pos;
    Vec3s rot;

    if (skeleton == NULL) {
        return NULL;
    }

    u32 prevBase = skeleton_begin();

    Matrix_Push();

    rootLimb = (StandardLimb*)SEGMENTED_TO_VIRTUAL(skeleton[0]);

    pos.x = jointTable[0].x;
    pos.y = jointTable[0].y;
    pos.z = jointTable[0].z;

    rot = jointTable[1];

    dList = rootLimb->dList;

    gfx = push_limb(gfx, 1);

    if ((overrideLimbDraw == NULL) || !overrideLimbDraw(play, 1, &dList, &pos, &rot, arg, &gfx)) {
        Matrix_TranslateRotateZYX(&pos, &rot);
        if (dList != NULL) {
            MATRIX_FINALIZE_AND_LOAD(gfx++, play->state.gfxCtx, "../z_skelanime.c", 1558);
            gSPDisplayList(gfx++, dList);
        }
    }

    gfx = pop_limb(gfx);
    gfx = push_post_limb(gfx, 1);

    if (postLimbDraw != NULL) {
        postLimbDraw(play, 1, &dList, &rot, arg, &gfx);
    }

    gfx = pop_limb(gfx);

    if (rootLimb->child != LIMB_DONE) {
        gfx = SkelAnime_DrawLimb(play, rootLimb->child, skeleton, jointTable, overrideLimbDraw, postLimbDraw, arg, gfx);
    }

    Matrix_Pop();

    skeleton_end(prevBase);

    return gfx;
}

RECOMP_PATCH Gfx* SkelAnime_DrawFlexLimb(PlayState* play, s32 limbIndex, void** skeleton, Vec3s* jointTable,
                                         OverrideLimbDraw overrideLimbDraw, PostLimbDraw postLimbDraw, void* arg,
                                         Mtx** mtx, Gfx* gfx) {
    StandardLimb* limb;
    Gfx* newDList;
    Gfx* limbDList;
    Vec3f pos;
    Vec3s rot;

    Matrix_Push();

    limb = (StandardLimb*)SEGMENTED_TO_VIRTUAL(skeleton[limbIndex]);
    limbIndex++;
    rot = jointTable[limbIndex];

    pos.x = limb->jointPos.x;
    pos.y = limb->jointPos.y;
    pos.z = limb->jointPos.z;

    newDList = limbDList = limb->dList;

    gfx = push_limb(gfx, limbIndex);

    if ((overrideLimbDraw == NULL) || !overrideLimbDraw(play, limbIndex, &newDList, &pos, &rot, arg, &gfx)) {
        Matrix_TranslateRotateZYX(&pos, &rot);
        if (newDList != NULL) {
            MATRIX_TO_MTX(*mtx, "../z_skelanime.c", 1623);
            gSPMatrix(gfx++, *mtx, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
            gSPDisplayList(gfx++, newDList);
            (*mtx)++;
        } else if (limbDList != NULL) {
            MATRIX_TO_MTX(*mtx, "../z_skelanime.c", 1630);
            (*mtx)++;
        }
    }

    gfx = pop_limb(gfx);
    gfx = push_post_limb(gfx, limbIndex);

    if (postLimbDraw != NULL) {
        postLimbDraw(play, limbIndex, &limbDList, &rot, arg, &gfx);
    }

    gfx = pop_limb(gfx);

    if (limb->child != LIMB_DONE) {
        gfx = SkelAnime_DrawFlexLimb(play, limb->child, skeleton, jointTable, overrideLimbDraw, postLimbDraw, arg, mtx,
                                     gfx);
    }

    Matrix_Pop();

    if (limb->sibling != LIMB_DONE) {
        gfx = SkelAnime_DrawFlexLimb(play, limb->sibling, skeleton, jointTable, overrideLimbDraw, postLimbDraw, arg,
                                     mtx, gfx);
    }

    return gfx;
}

RECOMP_PATCH Gfx* SkelAnime_DrawFlex(PlayState* play, void** skeleton, Vec3s* jointTable, s32 dListCount,
                                     OverrideLimbDraw overrideLimbDraw, PostLimbDraw postLimbDraw, void* arg,
                                     Gfx* gfx) {
    StandardLimb* rootLimb;
    Gfx* newDList;
    Gfx* limbDList;
    Vec3f pos;
    Vec3s rot;
    Mtx* mtx = GRAPH_ALLOC(play->state.gfxCtx, dListCount * sizeof(*mtx));

    if (skeleton == NULL) {
        return NULL;
    }

    u32 prevBase = skeleton_begin();

    gSPSegment(gfx++, 0xD, mtx);
    Matrix_Push();
    rootLimb = (StandardLimb*)SEGMENTED_TO_VIRTUAL(skeleton[0]);

    pos.x = jointTable[0].x;
    pos.y = jointTable[0].y;
    pos.z = jointTable[0].z;

    rot = jointTable[1];

    newDList = limbDList = rootLimb->dList;

    gfx = push_limb(gfx, 1);

    if ((overrideLimbDraw == NULL) || !overrideLimbDraw(play, 1, &newDList, &pos, &rot, arg, &gfx)) {
        Matrix_TranslateRotateZYX(&pos, &rot);
        if (newDList != NULL) {
            MATRIX_TO_MTX(mtx, "../z_skelanime.c", 1710);
            gSPMatrix(gfx++, mtx, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
            gSPDisplayList(gfx++, newDList);
            mtx++;
        } else if (limbDList != NULL) {
            MATRIX_TO_MTX(mtx, "../z_skelanime.c", 1717);
            mtx++;
        }
    }

    gfx = pop_limb(gfx);
    gfx = push_post_limb(gfx, 1);

    if (postLimbDraw != NULL) {
        postLimbDraw(play, 1, &limbDList, &rot, arg, &gfx);
    }

    gfx = pop_limb(gfx);

    if (rootLimb->child != LIMB_DONE) {
        gfx = SkelAnime_DrawFlexLimb(play, rootLimb->child, skeleton, jointTable, overrideLimbDraw, postLimbDraw, arg,
                                     &mtx, gfx);
    }

    Matrix_Pop();

    skeleton_end(prevBase);

    return gfx;
}

RECOMP_PATCH void Skin_DrawImpl(Actor* actor, PlayState* play, Skin* skin, SkinPostDraw postDraw,
                                SkinOverrideLimbDraw overrideLimbDraw, s32 setTranslation, s32 arg6, s32 drawFlags) {
    s32 i;
    s32 segmentType;
    SkinLimb** skeleton;
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    Mtx* mtx;
    u32 prevBase = skeleton_begin();

    OPEN_DISPS(gfxCtx, "../z_skin.c", 471);

    if (!(drawFlags & SKIN_DRAW_FLAG_CUSTOM_TRANSFORMS)) {
        Skin_ApplyAnimTransformations(skin, gSkinLimbMatrices, actor, setTranslation);
    }

    skeleton = SEGMENTED_TO_VIRTUAL(skin->skeletonHeader->segment);

    if (!(drawFlags & SKIN_DRAW_FLAG_CUSTOM_MATRIX)) {
        gSPMatrix(POLY_OPA_DISP++, &gIdentityMtx, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
        mtx = SkinMatrix_MtxFToNewMtx(gfxCtx, &skin->mtx);

        if (mtx == NULL) {
            goto close_disps;
        }

        gSPMatrix(POLY_OPA_DISP++, mtx, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
    }

    for (i = 0; i < skin->skeletonHeader->limbCount; i++) {
        s32 shouldDraw = true;

        if (overrideLimbDraw != NULL) {
            shouldDraw = overrideLimbDraw(actor, play, i, skin);
        }

        segmentType = ((SkinLimb*)SEGMENTED_TO_VIRTUAL(skeleton[i]))->segmentType;

        // skin limbs use CPU vertex transforms, so give each one its own matrix to tag
        if (sLimbBase != 0) {
            gSPMatrix(POLY_OPA_DISP++, &gIdentityMtx, G_MTX_PUSH | G_MTX_MUL | G_MTX_MODELVIEW);
            POLY_OPA_DISP = push_group(POLY_OPA_DISP, sLimbBase + i, true);
        }

        if (segmentType == SKIN_LIMB_TYPE_ANIMATED && shouldDraw == true) {
            Skin_DrawAnimatedLimb(gfxCtx, skin, i, arg6, drawFlags);
        } else if (segmentType == SKIN_LIMB_TYPE_NORMAL && shouldDraw == true) {
            Skin_DrawLimb(gfxCtx, skin, i, NULL, drawFlags);
        }

        if (sLimbBase != 0) {
            gSPPopMatrix(POLY_OPA_DISP++, G_MTX_MODELVIEW);
            gEXPopMatrixGroup(POLY_OPA_DISP++, G_MTX_MODELVIEW);
        }
    }

    if (postDraw != NULL) {
        postDraw(actor, play, skin);
    }

close_disps:
    CLOSE_DISPS(gfxCtx, "../z_skin.c", 534);

    skeleton_end(prevBase);
}
