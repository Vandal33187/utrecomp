#include "patches.h"
#include "saria_ghost.h"
#include "game_hooks.h"

#include "gfx.h"
#include "gfx_setupdl.h"
#include "player.h"
#include "sys_math.h"
#include "sys_matrix.h"
#include "z_lib.h"

// Code1_Main spawns this En_M_Thunder variant when Link raises the sword. Its update sets the placement, lifetime,
// colors and eye texture for the scene. The mesh is in object_link_child.
typedef struct SariaGhost {
    Actor actor;
    u8 pad14C[0x1AC - sizeof(Actor)];
    u32 eyeTexture;
    u8 pad1B0[8];
    u32 age;
} SariaGhost;

_Static_assert(offsetof(SariaGhost, eyeTexture) == 0x1AC, "Saria eye texture offset");
_Static_assert(offsetof(SariaGhost, age) == 0x1B8, "Saria age offset");

typedef struct SariaPose {
    SariaEntrance entrance;
    f32 turnSin;
    f32 turnCos;
    f32 leanSin;
    f32 leanCos;
    f32 sway;
    f32 shoulderLift;
    f32 handLift;
    f32 headYawSin;
    f32 headYawCos;
    f32 headPitchSin;
    f32 headPitchCos;
    f32 trailCurl;
} SariaPose;

static const Vec3f sRestCenter = { -1730.0f, 730.0f, -250.0f };
// middle of the five vertices where her body meets its trail
static const Vec3f sTrailJoin = { -1202.0f, -404.0f, -74.0f };

// the opaque list at 0x345D0 calls the first two, none of them call others
enum {
    SARIA_LOWER_BODY_DL = 0x31130,
    SARIA_LOWER_BODY_DL_END = 0x31308,
    SARIA_UPPER_BODY_DL = 0x33728,
    SARIA_UPPER_BODY_DL_END = 0x343F0,
    SARIA_TRAIL_DL = 0x344D0,
    SARIA_TRAIL_DL_END = 0x345D0,
};

Vec3f Saria_WorldDirectionToLocal(Vec3f direction, s16 yaw) {
    f32 sinYaw = Math_SinS(yaw);
    f32 cosYaw = Math_CosS(yaw);
    return (Vec3f){ direction.x * cosYaw - direction.z * sinYaw, direction.y,
                    direction.x * sinYaw + direction.z * cosYaw };
}

static Vec3f saria_rotate(f32 x, f32 y, f32 z, f32 yawSin, f32 yawCos, f32 pitchSin, f32 pitchCos) {
    f32 turnedX = x * yawCos + z * yawSin;
    f32 turnedZ = z * yawCos - x * yawSin;
    Vec3f result = {
        turnedX,
        y * pitchCos - turnedZ * pitchSin,
        turnedZ * pitchCos + y * pitchSin,
    };
    return result;
}

static void saria_find_blade(PlayState* play, Actor* ghost, SariaEntrance* entrance) {
    Player* link = GET_PLAYER(play);
    entrance->bladeBase = (Vec3f){ 500.0f, -900.0f, 90.0f };
    entrance->bladeTip = (Vec3f){ 0.0f, 0.0f, 0.0f };

    if (link == NULL) {
        return;
    }

    // The held Kokiri sword runs along the left hand's X axis. mf_9E0 is set by Link's limb draw, so these points follow
    // the blade even in the close-up.
    Vec3f base = { 425.0f, 230.0f, 0.0f };
    Vec3f tip = { 1666.0f, 230.0f, 0.0f };
    Vec3f worldBase;
    Vec3f worldTip;
    Matrix_MultVec3fExt(&base, &worldBase, &link->mf_9E0);
    Matrix_MultVec3fExt(&tip, &worldTip, &link->mf_9E0);
    Math_Vec3f_Diff(&worldTip, &ghost->world.pos, &worldTip);
    Math_Vec3f_Diff(&worldBase, &ghost->world.pos, &worldBase);

    // the cutscene's own tip position, which holds across camera cuts and without Link drawn
    f32 distance = sqrtf(SQ(worldTip.x) + SQ(worldTip.y) + SQ(worldTip.z));
    f32 bladeWeight = 1.0f - saria_ease((distance - 24.0f) / 14.0f);
    worldTip = Saria_WorldDirectionToLocal(worldTip, ghost->shape.rot.y);
    worldBase = Saria_WorldDirectionToLocal(worldBase, ghost->shape.rot.y);
    f32 bladeLength = Math_Vec3f_DistXYZ(&worldBase, &worldTip);
    bladeWeight *= saria_ease((bladeLength - 3.0f) / 3.0f);
    entrance->bladeTip = (Vec3f){ worldTip.x * 100.0f * bladeWeight, worldTip.y * 100.0f * bladeWeight,
                                  worldTip.z * 100.0f * bladeWeight };
    entrance->bladeBase.x += (worldBase.x * 100.0f - entrance->bladeBase.x) * bladeWeight;
    entrance->bladeBase.y += (worldBase.y * 100.0f - entrance->bladeBase.y) * bladeWeight;
    entrance->bladeBase.z += (worldBase.z * 100.0f - entrance->bladeBase.z) * bladeWeight;
}

static s16 saria_yaw_to_link(PlayState* play, Actor* ghost) {
    Player* link = GET_PLAYER(play);
    if (link == NULL) {
        return 0;
    }

    Vec3f direction;
    Math_Vec3f_Diff(&link->actor.world.pos, &ghost->world.pos, &direction);
    direction = Saria_WorldDirectionToLocal(direction, ghost->shape.rot.y);
    // her face in the mesh looks a little right of -Z
    const s16 modelForward = 0x7B00;
    return (s16)(Math_Atan2S(direction.z * 100.0f - sRestCenter.z, direction.x * 100.0f - sRestCenter.x) -
                 modelForward);
}

static Vec3f saria_place_body(const SariaPose* pose, Vec3f point) {
    f32 width = 0.23f + 0.77f * pose->entrance.unfurl;
    f32 height = 0.34f + 0.66f * pose->entrance.unfurl;
    Vec3f body =
        saria_rotate((point.x - sRestCenter.x) * width, (point.y - sRestCenter.y) * height,
                     (point.z - sRestCenter.z) * width, pose->turnSin, pose->turnCos, pose->leanSin, pose->leanCos);
    return (Vec3f){ pose->entrance.center.x + body.x, pose->entrance.center.y + body.y,
                    pose->entrance.center.z + body.z };
}

static void saria_pose_vertex(Vtx* vtx, const SariaPose* pose, s32 trail) {
    // weights by position, so vertices shared between batches move together
    const Vec3f neck = { -1740.0f, 1240.0f, -460.0f };
    f32 x = vtx->v.ob[0];
    f32 y = vtx->v.ob[1];
    f32 z = vtx->v.ob[2];
    f32 head = saria_ease((y - 1050.0f) / 520.0f);
    f32 upperBody = saria_ease((y - 100.0f) / 1050.0f);
    f32 hands = saria_ease((y - 490.0f) / 385.0f) * (1.0f - saria_ease((y - 1080.0f) / 240.0f)) *
                saria_ease((-z - 250.0f) / 440.0f);
    f32 unfurl = pose->entrance.unfurl;
    Vec3f turned = saria_rotate(x - neck.x, y - neck.y, z - neck.z, pose->headYawSin, pose->headYawCos,
                                pose->headPitchSin, pose->headPitchCos);

    f32 posedX = x + (turned.x + neck.x - x) * head;
    f32 posedY = y + (turned.y + neck.y - y) * head + upperBody * pose->shoulderLift + hands * pose->handLift;
    f32 posedZ = z + (turned.z + neck.z - z) * head + upperBody * pose->sway - hands * pose->handLift * 0.35f;

    Vec3f position = saria_place_body(pose, (Vec3f){ posedX, posedY, posedZ });
    if (trail) {
        // the vertices shared with the torso are all at x <= -1014 and take the full body pose
        f32 distanceFromTip = CLAMP(-x / 1000.0f, 0.0f, 1.0f);
        f32 middle = 4.0f * distanceFromTip * (1.0f - distanceFromTip);
        f32 tipWeight = 1.0f - distanceFromTip;
        position.x = (pose->entrance.bladeTip.x + x * unfurl) * tipWeight + position.x * distanceFromTip;
        position.y = (pose->entrance.bladeTip.y + y * unfurl) * tipWeight + position.y * distanceFromTip;
        position.z = (pose->entrance.bladeTip.z + z * unfurl) * tipWeight + position.z * distanceFromTip +
                     middle * pose->trailCurl;
    }

    vtx->v.ob[0] = (s16)position.x;
    vtx->v.ob[1] = (s16)position.y;
    vtx->v.ob[2] = (s16)position.z;

    s8* normal = vtx->n.n;
    turned = saria_rotate(normal[0], normal[1], normal[2], pose->headYawSin, pose->headYawCos, pose->headPitchSin,
                          pose->headPitchCos);
    turned = saria_rotate(normal[0] + (turned.x - normal[0]) * head, normal[1] + (turned.y - normal[1]) * head,
                          normal[2] + (turned.z - normal[2]) * head, pose->turnSin, pose->turnCos, pose->leanSin,
                          pose->leanCos);
    normal[0] = (s8)CLAMP(turned.x, -127.0f, 127.0f);
    normal[1] = (s8)CLAMP(turned.y, -127.0f, 127.0f);
    normal[2] = (s8)CLAMP(turned.z, -127.0f, 127.0f);
}

static Gfx* saria_pose_list(GraphicsContext* gfxCtx, const u8* object, u32 start, u32 end, const SariaPose* pose,
                            u8 opacity, s32 trail) {
    const Gfx* source = (const Gfx*)(object + start);
    Gfx* list = GRAPH_ALLOC(gfxCtx, end - start);
    u32 commands = (end - start) / sizeof(Gfx);

    // materials, triangle order and blink textures as they are, posed vertices in the graphics pool so the renderer
    // can still be drawing this frame while the next one is built
    for (u32 i = 0; i < commands; i++) {
        Gfx* command = &list[i];
        *command = source[i];

        switch (command->words.w0 >> 24) {
            case G_VTX: {
                u32 count = (command->words.w0 >> 12) & 0xFF;
                const Vtx* vertices = (const Vtx*)(object + (command->words.w1 & 0xFFFFFF));
                Vtx* posedVertices = GRAPH_ALLOC(gfxCtx, count * sizeof(Vtx));
                for (u32 j = 0; j < count; j++) {
                    posedVertices[j] = vertices[j];
                    saria_pose_vertex(&posedVertices[j], pose, trail);
                }
                command->words.w1 = (u32)posedVertices;
                break;
            }
            case G_SETPRIMCOLOR: command->words.w1 = (command->words.w1 & 0xFFFFFF00) | opacity; break;
            case G_SETCOMBINE:
                if (trail) {
                    gDPSetCombineLERP(command, TEXEL0, 0, SHADE, 0, TEXEL0, 0, PRIMITIVE, 0, COMBINED, 0, PRIMITIVE, 0,
                                      0, 0, 0, COMBINED);
                } else {
                    gDPSetCombineLERP(command, TEXEL0, 0, SHADE, 0, 0, 0, 0, PRIMITIVE, COMBINED, 0, PRIMITIVE, 0, 0, 0,
                                      0, COMBINED);
                }
                break;
            case G_SETOTHERMODE_L:
                if (!trail && opacity < 255) {
                    gDPSetRenderMode(command, G_RM_FOG_SHADE_A, G_RM_AA_ZB_XLU_SURF2 | Z_UPD);
                }
                break;
        }
    }
    return list;
}

// her mesh is posed vertex by vertex every frame, see saria_pose_vertex
s32 Game_ActorHasAnimatedVertices(Actor* actor, PlayState* play) {
    return Tml_IsSariaGhost(actor, play);
}

s32 Tml_DrawSariaGhost(Actor* actor, PlayState* play) {
    if (!Tml_IsSariaGhost(actor, play)) {
        return false;
    }

    // TML removes her only once Link's animation changes, which can be a frame after the cutscene stops
    if (play->csCtx.state == CS_STATE_IDLE || play->csCtx.state == CS_STATE_STOP) {
        return true;
    }

    SariaGhost* ghost = (SariaGhost*)actor;
    s32 slot = Object_GetSlot(&play->objectCtx, OBJECT_LINK_CHILD);
    if (slot < 0 || !Object_IsLoaded(&play->objectCtx, slot)) {
        return true;
    }
    const u8* object = play->objectCtx.slots[slot].segment;
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    u32 age = ghost->age;
    f32 fade = saria_ease(((f32)age - 7.0f) / 30.0f);
    f32 unfurl = saria_ease(((f32)age - 5.0f) / 31.0f);
    f32 sweep = saria_ease(((f32)age - 4.0f) / 32.0f);
    f32 arc = Math_SinS((s16)(32767.0f * sweep));
    f32 settle = saria_ease(((f32)age - 18.0f) / 16.0f) * (1.0f - saria_ease(((f32)age - 34.0f) / 24.0f));
    f32 gesture = saria_ease(((f32)age - 34.0f) / 18.0f) * (1.0f - saria_ease(((f32)age - 54.0f) / 32.0f));
    f32 breath = Math_SinS((s16)(age * 890));
    f32 drift = Math_SinS((s16)(age * 620));
    f32 faceLink = saria_ease(((f32)age - 6.0f) / 23.0f);
    s16 linkYaw = saria_yaw_to_link(play, actor);
    // the turn is split between shoulders and head so the close-ups stay three-quarter
    s16 bodyYaw = CLAMP(linkYaw, -0x1100, 0x1100);
    s16 eyeYaw = CLAMP(linkYaw - bodyYaw, -0x500, 0x500);
    s16 yaw = (s16)(faceLink * eyeYaw + 710.0f * Math_SinS((s16)(age * 490)));
    s16 pitch = (s16)(580.0f * Math_SinS((s16)(age * 710 + 0x2800)) + 730.0f * settle - 420.0f * faceLink);
    s16 turn = (s16)(s32)(-42000.0f * (1.0f - faceLink) + faceLink * bodyYaw);
    s16 lean = (s16)(-4050.0f * arc * (1.0f - faceLink));
    s16 orbit = (s16)(s32)(-54000.0f * (1.0f - sweep));

    SariaPose pose = {
        .entrance.unfurl = unfurl,
        .turnSin = Math_SinS(turn),
        .turnCos = Math_CosS(turn),
        .leanSin = Math_SinS(lean),
        .leanCos = Math_CosS(lean),
        .sway = 105.0f * Math_SinS((s16)(age * 570 + 0x1800)),
        .shoulderLift = 50.0f * breath,
        .handLift = 155.0f * gesture + 28.0f * breath,
        .headYawSin = Math_SinS(yaw),
        .headYawCos = Math_CosS(yaw),
        .headPitchSin = Math_SinS(pitch),
        .headPitchCos = Math_CosS(pitch),
        .trailCurl = (145.0f + 530.0f * arc) * Math_SinS((s16)(age * 1640 - 0x2400)),
    };
    saria_find_blade(play, actor, &pose.entrance);
    Vec3f tip = pose.entrance.bladeTip;
    // done turning as the body opens, then facing Link for the talk
    pose.entrance.center.x = tip.x + (sRestCenter.x - tip.x) * sweep + 680.0f * arc * Math_CosS(orbit);
    pose.entrance.center.y =
        tip.y + (sRestCenter.y - tip.y) * sweep - 160.0f * arc + sweep * (105.0f * drift + 115.0f * settle);
    pose.entrance.center.z = tip.z + (sRestCenter.z - tip.z) * sweep + 880.0f * arc * Math_SinS(orbit);
    pose.entrance.trailJoin = saria_place_body(&pose, sTrailJoin);

    // full size the whole way, she comes out in the posed vertices
    Matrix_Push();
    Matrix_SetTranslateRotateYXZ(actor->world.pos.x, actor->world.pos.y, actor->world.pos.z, &actor->shape.rot);
    Matrix_Scale(0.01f, 0.01f, 0.01f, MTXMODE_APPLY);
    Mtx* modelview = MATRIX_FINALIZE(gfxCtx, __FILE__, __LINE__);
    Matrix_Pop();

    OPEN_DISPS(gfxCtx, __FILE__, __LINE__);
    if (fade > 0.0f) {
        u8 opacity = (u8)(255.0f * fade);
        Gfx* lower =
            saria_pose_list(gfxCtx, object, SARIA_LOWER_BODY_DL, SARIA_LOWER_BODY_DL_END, &pose, opacity, false);
        Gfx* upper =
            saria_pose_list(gfxCtx, object, SARIA_UPPER_BODY_DL, SARIA_UPPER_BODY_DL_END, &pose, opacity, false);
        Gfx_SetupDL_25Opa(gfxCtx);
        gSPSegment(POLY_OPA_DISP++, 0x08, object + (ghost->eyeTexture & 0xFFFFFF));
        gSPMatrix(POLY_OPA_DISP++, modelview, G_MTX_LOAD | G_MTX_MODELVIEW | G_MTX_NOPUSH);
        gSPDisplayList(POLY_OPA_DISP++, lower);
        gSPDisplayList(POLY_OPA_DISP++, upper);
    }
    Gfx_SetupDL_25Xlu(gfxCtx);
    gSPMatrix(POLY_XLU_DISP++, modelview, G_MTX_LOAD | G_MTX_MODELVIEW | G_MTX_NOPUSH);
    if (fade > 0.0f) {
        u8 opacity = (u8)((211.0f + 30.0f * breath) * fade);
        Gfx* trail = saria_pose_list(gfxCtx, object, SARIA_TRAIL_DL, SARIA_TRAIL_DL_END, &pose, opacity, true);
        gSPDisplayList(POLY_XLU_DISP++, trail);
    }
    POLY_XLU_DISP = Saria_DrawMagic(POLY_XLU_DISP, play, &pose.entrance, actor->shape.rot.y, age);
    CLOSE_DISPS(gfxCtx, __FILE__, __LINE__);

    return true;
}
