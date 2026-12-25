#include "patches.h"
#include "input.h"
#include "game_hooks.h"

#include "actor.h"
#include "array_count.h"
#include "attributes.h"
#include "bgcheck.h"
#include "camera.h"
#include "cutscene.h"
#include "olib.h"
#include "play_state.h"
#include "player.h"
#include "regs.h"
#include "save.h"
#include "z_lib.h"
#include "z_math.h"
#include "libc64/qrand.h"

// z_camera.c internals

typedef struct CameraModeValue {
    s16 val;
    s16 dataType;
} CameraModeValue;

typedef struct CameraMode {
    s16 funcIdx;
    s16 valueCnt;
    CameraModeValue* values;
} CameraMode;

typedef struct CameraSetting {
    u32 flags;
    CameraMode* cameraModes;
} CameraSetting;

extern CameraSetting sCameraSettings[];
extern s32 sCameraInterfaceField;
extern s32 sUpdateCameraDirection;

void func_80043ABC(Camera* camera);
void func_80044340(Camera* camera, Vec3f* from, Vec3f* to);
s16 Camera_LERPCeilS(s16 target, s16 cur, f32 stepScale, s16 minDiff);
s16 Camera_GetPitchAdjFromFloorHeightDiffs(Camera* camera, s16 viewYaw, s16 initAndReturnZero);
f32 Camera_ClampLERPScale(Camera* camera, f32 maxLERPScale);
s32 Camera_CopyPREGToModeValues(Camera* camera);
s32 Camera_CalcAtDefault(Camera* camera, VecGeo* eyeAtDir, f32 yOffset, s16 calcSlopeYAdj);
s32 func_800458D4(Camera* camera, VecGeo* eyeAtDir, f32 yOffset, f32* arg3, s16 calcSlopeYAdj);
s32 func_80045B08(Camera* camera, VecGeo* eyeAtDir, f32 yOffset, s16 arg3);
f32 Camera_ClampDist(Camera* camera, f32 dist, f32 minDist, f32 maxDist, s16 timer);
s16 Camera_CalcDefaultPitch(Camera* camera, s16 arg1, s16 arg2, s16 arg3);
s16 Camera_CalcDefaultYaw(Camera* camera, s16 cur, s16 target, f32 arg3, f32 accel);
void func_80046E20(Camera* camera, VecGeo* eyeAdjustment, f32 minDist, f32 arg3, f32* arg4, SwingAnimation* anim);

#define RELOAD_PARAMS(camera) (camera->animState == 0 || camera->animState == 10 || camera->animState == 20)
#define CAM_DATA_SCALED(x) ((x) * 0.01f)
#define GET_NEXT_RO_DATA(values) ((values++)->val)
#define GET_NEXT_SCALED_RO_DATA(values) CAM_DATA_SCALED(GET_NEXT_RO_DATA(values))

// Debug builds read the camera's tuning from registers, retail builds have it built in. Same split as z_camera.c.
#if DEBUG_FEATURES
#define CAM_DEBUG_RELOAD_PREG(camera)        \
    if (R_RELOAD_CAM_PARAMS) {               \
        Camera_CopyPREGToModeValues(camera); \
    }                                        \
    (void)0
#define CAM_DEBUG_RELOAD_PARAMS R_RELOAD_CAM_PARAMS
#define CAM_XZ_OFFSET_UPDATE_RATE CAM_DATA_SCALED(R_CAM_XZ_OFFSET_UPDATE_RATE)
#define CAM_Y_OFFSET_UPDATE_RATE CAM_DATA_SCALED(R_CAM_Y_OFFSET_UPDATE_RATE)
#define CAM_FOV_UPDATE_RATE CAM_DATA_SCALED(R_CAM_FOV_UPDATE_RATE)
#define CAM_PITCH_UPDATE_RATE_INV R_CAM_PITCH_UPDATE_RATE_INV
#define CAM_UPDATE_RATE_STEP_SCALE_XZ CAM_DATA_SCALED(R_CAM_UPDATE_RATE_STEP_SCALE_XZ)
#define CAM_UPDATE_RATE_STEP_SCALE_Y CAM_DATA_SCALED(R_CAM_UPDATE_RATE_STEP_SCALE_Y)
#define CAM_YOFFSET_NORM CAM_DATA_SCALED(R_CAM_YOFFSET_NORM)
#define CAM_GLOBAL_27 OREG(27)
#define CAM_GLOBAL_49 CAM_DATA_SCALED(OREG(49))
#define CAM_GLOBAL_50 OREG(50)
#define CAM_GLOBAL_51 OREG(51)
#define CAM_GLOBAL_29 CAM_DATA_SCALED(OREG(29))
#define CAM_MAX_PITCH R_CAM_MAX_PITCH
#define CAM_MIN_PITCH_2 R_CAM_MIN_PITCH_2
#define CAM_JUMP1_EYE_Y_STEP_SCALE CAM_DATA_SCALED(R_CAM_JUMP1_EYE_Y_STEP_SCALE)
#else
#define CAM_DEBUG_RELOAD_PREG(camera) (void)0
#define CAM_DEBUG_RELOAD_PARAMS true
#define CAM_XZ_OFFSET_UPDATE_RATE .05f
#define CAM_Y_OFFSET_UPDATE_RATE .05f
#define CAM_FOV_UPDATE_RATE .05f
#define CAM_PITCH_UPDATE_RATE_INV 16
#define CAM_UPDATE_RATE_STEP_SCALE_XZ .50f
#define CAM_UPDATE_RATE_STEP_SCALE_Y .20f
#define CAM_YOFFSET_NORM -0.1f
#define CAM_GLOBAL_27 1800
#define CAM_GLOBAL_49 0.7f
#define CAM_GLOBAL_50 20
#define CAM_GLOBAL_51 20
#define CAM_GLOBAL_29 0.5f
#define CAM_MAX_PITCH 14500
#define CAM_MIN_PITCH_2 -9100
#define CAM_JUMP1_EYE_Y_STEP_SCALE 0.2f
#endif

Vec3f Camera_AddVecGeoToVec3f(Vec3f* a, VecGeo* geo);
s32 Camera_BGCheck(Camera* camera, Vec3f* from, Vec3f* to);

// Free camera. Holding the right stick takes over the follow camera's yaw and pitch, which then stay where they were
// left until the camera leaves the follow modes (Z targeting, first person, talking, a cutscene...). It runs right
// after Camera_Update's mode function, so walking, jumping, falling and swimming all get the same camera, whatever
// camera setting the floor asks for.

#define FREE_CAM_STICK_MIN 0.1f
#define FREE_CAM_YAW_SPEED 1500.0f
#define FREE_CAM_PITCH_SPEED 500.0f
#define FREE_CAM_PITCH_MAX 0x36B0
#define FREE_CAM_PITCH_MIN -0x16D0
// how far the eye stays from walls, floors and ceilings, enough to keep the corners of a 16:9 or wider view
// out of them
#define FREE_CAM_CLEARANCE 20.0f
// the same over a tall grass floor, whose grass is drawn up to 31 units above it
#define FREE_CAM_GRASS_CLEARANCE 45.0f
// a wall seen at a glancing angle is closer to the corners of the view than to its middle, stop at most this much
// farther back for one
#define FREE_CAM_GLANCE_MIN 0.35f
// how close to Link the eye comes when something is right behind him, unless it's even closer
#define FREE_CAM_DIST_MIN 24.0f
#define FREE_CAM_EYE_MIN 8.0f
// pulled in at once when something is in the way, back out by this much of the way each frame
#define FREE_CAM_OUT_RATE 0.15f
// the distance follows the area's camera, slowly, so crossing between two floors with different cameras doesn't
// pump it in and out
#define FREE_CAM_RANGE_RATE 0.02f
// after frames it didn't run, a view turned this far from what it held was moved by something else (the ground lifts
// the eye, so only the yaw is compared)
#define FREE_CAM_HANDOFF_ANGLE 0x1800

typedef struct FreeCamera {
    s32 active;
    s16 yaw;
    s16 pitch;
    // distance from at it wants, and the distance in use, shorter while something is in the way
    f32 dist;
    f32 shown;
} FreeCamera;

static FreeCamera sFree;
// how far the eye is kept above the ground, eased between bare ground and tall grass
static f32 sGroundClearance = FREE_CAM_CLEARANCE;
static u32 sFreeFrame;

__attribute__((noinline)) static s32 free_cam_follows(Camera* camera) {
    PlayState* play = camera->play;
    s16 func;

    if ((camera != play->cameraPtrs[CAM_ID_MAIN]) || (camera->status != CAM_STAT_ACTIVE) || (camera->player == NULL) ||
        (play->csCtx.state != CS_STATE_IDLE) || Game_FreeCameraBlocked(camera)) {
        return false;
    }
    func = sCameraSettings[camera->setting].cameraModes[camera->mode].funcIdx;
    return (func == CAM_FUNC_NORM1) || (func == CAM_FUNC_JUMP1) || (func == CAM_FUNC_JUMP3);
}

s32 Tml_FreeCameraActive(Camera* camera) {
    return sFree.active && (camera == camera->play->cameraPtrs[CAM_ID_MAIN]);
}

// the first poly on the way from `from` to `to`, facing back toward `from`
__attribute__((noinline)) static s32 cam_line(Camera* camera, Vec3f* from, Vec3f* to, Vec3f* hit, Vec3f* normal) {
    CollisionPoly* poly;
    s32 bgId;

    if (!BgCheck_CameraLineTest1(&camera->play->colCtx, from, to, hit, &poly, true, true, true, true, &bgId)) {
        return false;
    }
    normal->x = COLPOLY_GET_NORMAL(poly->normal.x);
    normal->y = COLPOLY_GET_NORMAL(poly->normal.y);
    normal->z = COLPOLY_GET_NORMAL(poly->normal.z);
    return true;
}

// Keeps the corners of the view out of walls beside and above the eye, which the line from at doesn't touch.
__attribute__((noinline)) static void clear_sides(Camera* camera, Vec3f* eye, s16 yaw) {
    Vec3f probes[3];
    Vec3f pushed = *eye;
    Vec3f hit;
    Vec3f normal;
    s32 moved = false;
    s32 i;

    probes[0].x = Math_CosS(yaw);
    probes[0].y = 0.0f;
    probes[0].z = -Math_SinS(yaw);
    probes[1].x = -probes[0].x;
    probes[1].y = 0.0f;
    probes[1].z = -probes[0].z;
    probes[2].x = 0.0f;
    probes[2].y = 1.0f;
    probes[2].z = 0.0f;

    for (i = 0; i < ARRAY_COUNT(probes); i++) {
        Vec3f to;
        f32 gap;

        to.x = pushed.x + probes[i].x * FREE_CAM_CLEARANCE;
        to.y = pushed.y + probes[i].y * FREE_CAM_CLEARANCE;
        to.z = pushed.z + probes[i].z * FREE_CAM_CLEARANCE;
        if (!cam_line(camera, &pushed, &to, &hit, &normal)) {
            continue;
        }
        gap = FREE_CAM_CLEARANCE - OLib_Vec3fDist(&pushed, &hit);
        pushed.x += normal.x * gap;
        pushed.y += normal.y * gap;
        pushed.z += normal.z * gap;
        moved = true;
    }
    // never pushed through something else
    if (moved && !cam_line(camera, &camera->at, &pushed, &hit, &normal)) {
        *eye = pushed;
    }
}

// the lowest an eye at `eye` may be, over the ground or the tall grass under it
__attribute__((noinline)) static f32 lowest_eye(Camera* camera, Vec3f* eye) {
    CollisionContext* colCtx = &camera->play->colCtx;
    CollisionPoly* floor;
    s32 bgId;
    f32 floorY;
    f32 lowest = BGCHECK_Y_MIN;
    Vec3f probe = *eye;

    probe.y = MAX(eye->y, camera->at.y) + 1.0f;
    floorY = BgCheck_CameraRaycastDown2(colCtx, &floor, &bgId, &probe);
    if (floorY != BGCHECK_Y_MIN) {
        f32 clearance = (SurfaceType_GetMaterial(colCtx, floor, bgId) == SURFACE_MATERIAL_TALL_GRASS)
                            ? FREE_CAM_GRASS_CLEARANCE
                            : FREE_CAM_CLEARANCE;

        sGroundClearance += (clearance - sGroundClearance) * FREE_CAM_OUT_RATE;
        lowest = floorY + sGroundClearance;
    }
    return lowest;
}

// Places the eye along the stick's yaw and pitch from at. Where the ground is in the way it rests on the ground
// instead of pulling in toward Link, so tilting down doesn't zoom. Walls and ceilings pull it in at once and it eases
// back out once they're clear. Tree leaves don't hold it back, they fade out instead, see tree_fade.c.
__attribute__((noinline)) static void free_cam_place(Camera* camera, f32 tilt) {
    Vec3f* at = &camera->at;
    VecGeo geo;
    Vec3f want;
    Vec3f lifting;
    Vec3f probe;
    Vec3f dir;
    Vec3f hit;
    Vec3f normal;
    f32 lowest;
    f32 len;
    f32 allowed;
    s32 lifted = false;

    geo.r = sFree.dist;
    geo.yaw = sFree.yaw;
    geo.pitch = sFree.pitch;
    want = Camera_AddVecGeoToVec3f(at, &geo);

    lowest = lowest_eye(camera, &want);
    if (want.y < lowest) {
        want.y = lowest;
        lifted = true;
    }
    // the stick doesn't wind the pitch on into the ground, so it answers right away when pushed back
    geo = OLib_Vec3fDiffToVecGeo(at, &want);
    if (lifted && (tilt < 0.0f)) {
        sFree.pitch = MAX(sFree.pitch, geo.pitch);
    }

    dir.x = want.x - at->x;
    dir.y = want.y - at->y;
    dir.z = want.z - at->z;
    len = sqrtf(SQ(dir.x) + SQ(dir.y) + SQ(dir.z));
    if (len < 1.0f) {
        return;
    }
    dir.x /= len;
    dir.y /= len;
    dir.z /= len;

    allowed = len;
    probe.x = at->x + dir.x * (len + FREE_CAM_CLEARANCE);
    probe.y = at->y + dir.y * (len + FREE_CAM_CLEARANCE);
    probe.z = at->z + dir.z * (len + FREE_CAM_CLEARANCE);
    if (cam_line(camera, at, &probe, &hit, &normal)) {
        f32 reach = OLib_Vec3fDist(at, &hit);
        f32 facing = fabsf(dir.x * normal.x + dir.y * normal.y + dir.z * normal.z);

        allowed = MIN(allowed, reach - FREE_CAM_CLEARANCE / MAX(facing, FREE_CAM_GLANCE_MIN));
        allowed = MAX(allowed, MIN(FREE_CAM_DIST_MIN, reach - 2.0f));
    }
    allowed = MAX(allowed, FREE_CAM_EYE_MIN);

    if (allowed < sFree.shown) {
        sFree.shown = allowed;
    } else {
        sFree.shown += (allowed - sFree.shown) * FREE_CAM_OUT_RATE;
    }

    camera->eye.x = at->x + dir.x * sFree.shown;
    camera->eye.y = at->y + dir.y * sFree.shown;
    camera->eye.z = at->z + dir.z * sFree.shown;
    clear_sides(camera, &camera->eye, sFree.yaw);

    // pulled in, the eye is somewhere else than where the ground was checked
    lifting = camera->eye;
    lifting.y = lowest_eye(camera, &camera->eye);
    if ((lifting.y > camera->eye.y) && !cam_line(camera, &camera->eye, &lifting, &hit, &normal)) {
        camera->eye.y = lifting.y;
    }
}

// the shortest distance the running follow mode uses on its own
static f32 follow_dist_min(Camera* camera) {
    switch (sCameraSettings[camera->setting].cameraModes[camera->mode].funcIdx) {
        case CAM_FUNC_NORM1: return camera->paramData.norm1.roData.distMin;
        case CAM_FUNC_JUMP1: return camera->paramData.jump1.roData.distMin;
        case CAM_FUNC_JUMP3: return camera->paramData.jump3.roData.distMin;
        default: return FREE_CAM_DIST_MIN;
    }
}

// Z targeting swings the camera around in 4 frames (the lock-on ones wait a frame first and ease on top of that), a
// fifth of a second or more. After its first frame, skip ahead so it's there in half the time.
#define SWING_FRAMES 4

__attribute__((noinline)) static void quicken_targeting(Camera* camera) {
    if ((camera != camera->play->cameraPtrs[CAM_ID_MAIN]) || (camera->status != CAM_STAT_ACTIVE)) {
        return;
    }
    switch (sCameraSettings[camera->setting].cameraModes[camera->mode].funcIdx) {
        case CAM_FUNC_PARA1:
            if (camera->paramData.para1.rwData.animTimer == SWING_FRAMES - 1) {
                camera->paramData.para1.rwData.animTimer = 1;
            }
            break;
        case CAM_FUNC_KEEP1:
            if (camera->paramData.keep1.rwData.unk_16 == SWING_FRAMES) {
                camera->paramData.keep1.rwData.unk_16 = 2;
            }
            break;
        case CAM_FUNC_BATT1:
            if (camera->paramData.batt1.rwData.animTimer == SWING_FRAMES) {
                camera->paramData.batt1.rwData.animTimer = 2;
            }
            break;
    }
}

// Right after Camera_Update has run the camera's mode function.
void Tml_FreeCamera(Camera* camera) {
    PlayState* play = camera->play;
    VecGeo geo;
    f32 x;
    f32 y;
    s32 invertX;
    s32 invertY;
    s16 func;

    quicken_targeting(camera);

    // a new play state counts its frames from 0 again
    if (play->state.frames < sFreeFrame) {
        sFree.active = false;
    }
    // Frames without this update are the pause menu, or another camera had the view (a cutscene, the maze walk) and
    // may have handed it back somewhere else. Then the game's camera carries on from there.
    if (sFree.active && (play->state.frames > sFreeFrame + 1)) {
        geo = OLib_Vec3fDiffToVecGeo(&camera->at, &camera->eye);
        if (ABS((s16)(geo.yaw - sFree.yaw)) > FREE_CAM_HANDOFF_ANGLE) {
            sFree.active = false;
        }
    }
    sFreeFrame = play->state.frames;

    if (!free_cam_follows(camera)) {
        if (camera == play->cameraPtrs[CAM_ID_MAIN]) {
            sFree.active = false;
        }
        return;
    }

    recomp_get_camera_inputs(&x, &y);
    if ((fabsf(x) < FREE_CAM_STICK_MIN) && (fabsf(y) < FREE_CAM_STICK_MIN)) {
        x = 0.0f;
        y = 0.0f;
    }

    if (!sFree.active) {
        if ((x == 0.0f) && (y == 0.0f)) {
            return;
        }
        geo = OLib_Vec3fDiffToVecGeo(&camera->at, &camera->eye);
        sFree.active = true;
        sFree.yaw = geo.yaw;
        sFree.pitch = geo.pitch;
        sFree.shown = geo.r;
        // A wall may have pulled the eye in before a climb or a ledge took the camera over. That isn't the distance to
        // go on with, or it stays zoomed in after the wall is gone.
        sFree.dist = MAX(OLib_Vec3fDist(&camera->at, &camera->eyeNext), geo.r);
        sFree.dist = MAX(sFree.dist, follow_dist_min(camera));
    }

    recomp_get_analog_inverted_axes(&invertX, &invertY);
    if (invertX) {
        x = -x;
    }
    if (invertY) {
        y = -y;
    }
    sFree.yaw += (s16)(-x * FREE_CAM_YAW_SPEED);
    sFree.pitch = CLAMP(sFree.pitch + (s16)(y * FREE_CAM_PITCH_SPEED), FREE_CAM_PITCH_MIN, FREE_CAM_PITCH_MAX);

    // on the ground, settle into the distance range of the floor's camera
    func = sCameraSettings[camera->setting].cameraModes[camera->mode].funcIdx;
    if (func == CAM_FUNC_NORM1) {
        Normal1ReadOnlyData* roData = &camera->paramData.norm1.roData;
        f32 range = CLAMP(sFree.dist, roData->distMin, roData->distMax);

        sFree.dist += (range - sFree.dist) * FREE_CAM_RANGE_RATE;
    }
    sFree.dist = MAX(sFree.dist, FREE_CAM_DIST_MIN);

    free_cam_place(camera, y);

    // the mode function carries on from here next frame, and when the stick lets go of the camera
    camera->eyeNext = camera->eye;
    camera->dist = OLib_Vec3fDist(&camera->at, &camera->eye);
    geo = OLib_Vec3fDiffToVecGeo(&camera->eye, &camera->at);
    camera->inputDir.x = geo.pitch;
    camera->inputDir.y = geo.yaw;
    camera->inputDir.z = 0;
}

// The camera eases toward its target by a fraction of the distance each frame, and the game jumped the rest once it
// was within minDiff. A slow camera (small fraction, cutscenes etc.) crept up and then hopped the last bit, up to 10
// units, which looks like a stutter up close. Now it covers the rest at the speed it had there, or an eighth of
// minDiff a frame if that's faster, so it still settles quickly.
#define LERP_TAIL_FRAMES 8.0f

RECOMP_PATCH f32 Camera_LERPCeilF(f32 target, f32 cur, f32 stepScale, f32 minDiff) {
    f32 diff = target - cur;
    f32 tail;

    if (fabsf(diff) >= minDiff) {
        return cur + diff * stepScale;
    }
    tail = minDiff * stepScale;
    if (tail < minDiff / LERP_TAIL_FRAMES) {
        tail = minDiff / LERP_TAIL_FRAMES;
    }
    if (stepScale <= 0.0f || tail >= fabsf(diff)) {
        return target;
    }
    return cur + ((diff > 0.0f) ? tail : -tail);
}

#define LOOK_AROUND_ZOOM_FRAMES 8

// Plain C-Up look-around runs during Camera_Update so it follows the current input, instead of the late item-aim
// camera update. It places the view where the game's own first person camera (Camera_Subj3) settles: the mode's
// offset from Link's head, where his last draw left it, and a little behind it along where he looks.
s32 Tml_LookAround(Camera* camera) {
    Player* player = camera->player;
    Subj3ReadWriteData* anim = &camera->paramData.subj3.rwData;
    CameraModeValue* values;
    PosRot focus;
    Vec3f offset;
    Vec3f atTarget;
    Vec3f eyeTarget;
    VecGeo behind;
    VecGeo direction;
    f32 sin;
    f32 cos;

    if (camera->camId != CAM_ID_MAIN || camera->status != CAM_STAT_ACTIVE || camera->mode != CAM_MODE_FIRST_PERSON ||
        player == NULL || player->unk_6AD != 1) {
        return false;
    }

    func_80043ABC(camera);
    if (RELOAD_PARAMS(camera)) {
        anim->animTimer = LOOK_AROUND_ZOOM_FRAMES;
        camera->animState++;
    }

    values = sCameraSettings[camera->setting].cameraModes[camera->mode].values;
    focus = Actor_GetFocus(&player->actor);

    // the mode's at offset, turned with the view
    sin = Math_SinS(-focus.rot.x);
    cos = Math_CosS(-focus.rot.x);
    offset.x = values[4].val * 0.1f;
    offset.y = values[5].val * 0.1f * cos - values[6].val * 0.1f * sin;
    offset.z = values[5].val * 0.1f * sin + values[6].val * 0.1f * cos;
    sin = Math_SinS(focus.rot.y - 0x7FFF);
    cos = Math_CosS(focus.rot.y - 0x7FFF);
    atTarget.x = focus.pos.x + offset.z * sin + offset.x * cos;
    atTarget.y = focus.pos.y + offset.y;
    atTarget.z = focus.pos.z + offset.z * cos - offset.x * sin;

    behind.r = values[1].val;
    behind.yaw = focus.rot.y - 0x7FFF;
    behind.pitch = focus.rot.x;
    eyeTarget = Camera_AddVecGeoToVec3f(&atTarget, &behind);
    direction.r = values[1].val;
    direction.yaw = focus.rot.y;
    direction.pitch = -focus.rot.x;

    if (anim->animTimer > 1) {
        VecGeo current = OLib_Vec3fDiffToVecGeo(&camera->eye, &camera->at);
        f32 step = 1.0f / anim->animTimer;

        camera->eyeNext.x = F32_LERPIMP(camera->eye.x, eyeTarget.x, step);
        camera->eyeNext.y = F32_LERPIMP(camera->eye.y, eyeTarget.y, step);
        camera->eyeNext.z = F32_LERPIMP(camera->eye.z, eyeTarget.z, step);
        camera->eye = camera->eyeNext;
        if (camera->play->envCtx.skyboxDisabled) {
            func_80044340(camera, &eyeTarget, &camera->eye);
        } else {
            Camera_BGCheck(camera, &eyeTarget, &camera->eye);
        }
        direction.r = F32_LERPIMP(current.r, direction.r, step);
        direction.yaw = BINANG_LERPIMP(current.yaw, direction.yaw, step);
        direction.pitch = BINANG_LERPIMP(current.pitch, direction.pitch, step);
    } else {
        camera->eye = camera->eyeNext = eyeTarget;
    }
    if (anim->animTimer != 0) {
        anim->animTimer--;
    }

    camera->at = Camera_AddVecGeoToVec3f(&camera->eye, &direction);
    camera->playerToAtOffset.x = camera->at.x - camera->playerPosRot.pos.x;
    camera->playerToAtOffset.y = camera->at.y - camera->playerPosRot.pos.y;
    camera->playerToAtOffset.z = camera->at.z - camera->playerPosRot.pos.z;
    camera->dist = direction.r;
    camera->fov = Camera_LERPCeilF(values[7].val, camera->fov, 0.25f, 1.0f);
    camera->roll = 0;
    camera->atLERPStepScale = 0.0f;
    sCameraInterfaceField = values[8].val;
    return true;
}

RECOMP_PATCH s32 Camera_Normal1(Camera* camera) {
    Vec3f* eye = &camera->eye;
    Vec3f* at = &camera->at;
    Vec3f* eyeNext = &camera->eyeNext;
    f32 spA0;
    f32 sp9C;
    f32 sp98;
    f32 sp94;
    Vec3f sp88;
    s16 wiggleAdj;
    s16 t;
    VecGeo eyeAdjustment;
    VecGeo atEyeGeo;
    VecGeo atEyeNextGeo;
    Normal1ReadOnlyData* roData = &camera->paramData.norm1.roData;
    Normal1ReadWriteData* rwData = &camera->paramData.norm1.rwData;
    f32 playerHeight;
    f32 rate = 0.1f;

    playerHeight = Player_GetHeight(camera->player);
    if (RELOAD_PARAMS(camera) || CAM_DEBUG_RELOAD_PARAMS) {
        CameraModeValue* values = sCameraSettings[camera->setting].cameraModes[camera->mode].values;
        f32 yNormal = (1.0f + CAM_YOFFSET_NORM - CAM_YOFFSET_NORM * (68.0f / playerHeight));

        sp94 = yNormal * CAM_DATA_SCALED(playerHeight);

        roData->yOffset = GET_NEXT_RO_DATA(values) * sp94;
        roData->distMin = GET_NEXT_RO_DATA(values) * sp94;
        roData->distMax = GET_NEXT_RO_DATA(values) * sp94;
        roData->pitchTarget = CAM_DEG_TO_BINANG(GET_NEXT_RO_DATA(values));
        roData->unk_0C = GET_NEXT_RO_DATA(values);
        roData->unk_10 = GET_NEXT_RO_DATA(values);
        roData->unk_14 = GET_NEXT_SCALED_RO_DATA(values);
        roData->fovTarget = GET_NEXT_RO_DATA(values);
        roData->atLERPScaleMax = GET_NEXT_SCALED_RO_DATA(values);
        roData->interfaceField = GET_NEXT_RO_DATA(values);
        Game_CameraNormal1Params(camera, roData, playerHeight);
    }

    CAM_DEBUG_RELOAD_PREG(camera);

    sCameraInterfaceField = roData->interfaceField;

    atEyeGeo = OLib_Vec3fDiffToVecGeo(at, eye);
    atEyeNextGeo = OLib_Vec3fDiffToVecGeo(at, eyeNext);

    switch (camera->animState) {
        case 20:
            camera->yawUpdateRateInv = CAM_GLOBAL_27;
            camera->pitchUpdateRateInv = CAM_GLOBAL_27;
            FALLTHROUGH;
        case 0:
        case 10:
        case 25:
            rwData->swing.atEyePoly = NULL;
            rwData->slopePitchAdj = 0;
            rwData->unk_28 = 0xA;
            rwData->swing.unk_16 = rwData->swing.unk_14 = rwData->swing.unk_18 = 0;
            rwData->swing.swingUpdateRate = roData->unk_0C;
            rwData->yOffset = camera->playerPosRot.pos.y;
            rwData->unk_20 = camera->xzSpeed;
            rwData->swing.swingUpdateRateTimer = 0;
            rwData->swingYawTarget = atEyeGeo.yaw;
            sUpdateCameraDirection = 0;
            rwData->startSwingTimer = CAM_GLOBAL_50 + CAM_GLOBAL_51;
            break;
        default: break;
    }

    camera->animState = 1;
    sUpdateCameraDirection = 1;

    if (rwData->unk_28 != 0) {
        rwData->unk_28--;
    }

    if (camera->xzSpeed > 0.001f) {
        rwData->startSwingTimer = CAM_GLOBAL_50 + CAM_GLOBAL_51;
    } else if (rwData->startSwingTimer > 0) {
        if (rwData->startSwingTimer > CAM_GLOBAL_50) {
            rwData->swingYawTarget = atEyeGeo.yaw + ((s16)((s16)(camera->playerPosRot.rot.y - 0x7FFF) - atEyeGeo.yaw) /
                                                     rwData->startSwingTimer);
        }
        rwData->startSwingTimer--;
    }

    spA0 = camera->speedRatio * CAM_UPDATE_RATE_STEP_SCALE_XZ;
    sp9C = camera->speedRatio * CAM_UPDATE_RATE_STEP_SCALE_Y;
    sp98 = rwData->swing.unk_18 != 0 ? CAM_UPDATE_RATE_STEP_SCALE_XZ : spA0;

    sp94 = (camera->xzSpeed - rwData->unk_20) * (0.333333f);
    if (sp94 > 1.0f) {
        sp94 = 1.0f;
    }
    if (sp94 > -1.0f) {
        sp94 = -1.0f;
    }

    rwData->unk_20 = camera->xzSpeed;

    if (rwData->swing.swingUpdateRateTimer != 0) {
        camera->yawUpdateRateInv =
            Camera_LERPCeilF(rwData->swing.swingUpdateRate + (f32)(rwData->swing.swingUpdateRateTimer * 2),
                             camera->yawUpdateRateInv, sp98, rate);
        camera->pitchUpdateRateInv =
            Camera_LERPCeilF((f32)CAM_PITCH_UPDATE_RATE_INV + (f32)(rwData->swing.swingUpdateRateTimer * 2),
                             camera->pitchUpdateRateInv, sp9C, rate);
        rwData->swing.swingUpdateRateTimer--;
    } else {
        camera->yawUpdateRateInv =
            Camera_LERPCeilF(rwData->swing.swingUpdateRate - (rwData->swing.swingUpdateRate * CAM_GLOBAL_49 * sp94),
                             camera->yawUpdateRateInv, sp98, rate);
        camera->pitchUpdateRateInv =
            Camera_LERPCeilF(CAM_PITCH_UPDATE_RATE_INV, camera->pitchUpdateRateInv, sp9C, rate);
    }

    camera->pitchUpdateRateInv = Camera_LERPCeilF(CAM_PITCH_UPDATE_RATE_INV, camera->pitchUpdateRateInv, sp9C, rate);
    camera->xzOffsetUpdateRate = Camera_LERPCeilF(CAM_XZ_OFFSET_UPDATE_RATE, camera->xzOffsetUpdateRate, spA0, rate);
    camera->yOffsetUpdateRate = Camera_LERPCeilF(CAM_Y_OFFSET_UPDATE_RATE, camera->yOffsetUpdateRate, sp9C, rate);
    camera->fovUpdateRate =
        Camera_LERPCeilF(CAM_FOV_UPDATE_RATE, camera->yOffsetUpdateRate, camera->speedRatio * 0.05f, rate);

    if (roData->interfaceField & NORMAL1_FLAG_0) {
        t = Camera_GetPitchAdjFromFloorHeightDiffs(camera, atEyeGeo.yaw - 0x7FFF, false);
        sp9C = ((1.0f / roData->unk_10) * 0.5f) * (1.0f - camera->speedRatio);
        rwData->slopePitchAdj =
            Camera_LERPCeilS(t, rwData->slopePitchAdj, ((1.0f / roData->unk_10) * 0.5f) + sp9C, 0xF);
    } else {
        rwData->slopePitchAdj = 0;
        if (camera->playerGroundY == camera->playerPosRot.pos.y) {
            rwData->yOffset = camera->playerPosRot.pos.y;
        }
    }

    spA0 = ((rwData->swing.unk_18 != 0) && (roData->yOffset > -40.0f))
               ? (sp9C = Math_SinS(rwData->swing.unk_14), ((-40.0f * sp9C) + (roData->yOffset * (1.0f - sp9C))))
               : roData->yOffset;

    if (roData->interfaceField & NORMAL1_FLAG_7) {
        func_800458D4(camera, &atEyeNextGeo, spA0, &rwData->yOffset, roData->interfaceField & NORMAL1_FLAG_0);
    } else if (roData->interfaceField & NORMAL1_FLAG_5) {
        func_80045B08(camera, &atEyeNextGeo, spA0, rwData->slopePitchAdj);
    } else {
        Camera_CalcAtDefault(camera, &atEyeNextGeo, spA0, roData->interfaceField & NORMAL1_FLAG_0);
    }

    eyeAdjustment = OLib_Vec3fDiffToVecGeo(at, eyeNext);

    camera->dist = eyeAdjustment.r =
        Camera_ClampDist(camera, eyeAdjustment.r, roData->distMin, roData->distMax, rwData->unk_28);

    if (rwData->startSwingTimer <= 0) {
        eyeAdjustment.pitch = atEyeNextGeo.pitch;
        eyeAdjustment.yaw =
            Camera_LERPCeilS(rwData->swingYawTarget, atEyeNextGeo.yaw, 1.0f / camera->yawUpdateRateInv, 0xA);
    } else if (rwData->swing.unk_18 != 0) {
        eyeAdjustment.yaw =
            Camera_LERPCeilS(rwData->swing.unk_16, atEyeNextGeo.yaw, 1.0f / camera->yawUpdateRateInv, 0xA);
        eyeAdjustment.pitch =
            Camera_LERPCeilS(rwData->swing.unk_14, atEyeNextGeo.pitch, 1.0f / camera->yawUpdateRateInv, 0xA);
    } else {
        eyeAdjustment.yaw =
            Camera_CalcDefaultYaw(camera, atEyeNextGeo.yaw, camera->playerPosRot.rot.y, roData->unk_14, sp94);
        eyeAdjustment.pitch =
            Camera_CalcDefaultPitch(camera, atEyeNextGeo.pitch, roData->pitchTarget, rwData->slopePitchAdj);
    }

    if (eyeAdjustment.pitch > 0x38A4) {
        eyeAdjustment.pitch = 0x38A4;
    }
    if (eyeAdjustment.pitch < -0x3C8C) {
        eyeAdjustment.pitch = -0x3C8C;
    }

    *eyeNext = Camera_AddVecGeoToVec3f(at, &eyeAdjustment);
    if ((camera->status == CAM_STAT_ACTIVE) && !(roData->interfaceField & NORMAL1_FLAG_4)) {
        rwData->swingYawTarget = camera->playerPosRot.rot.y - 0x7FFF;
        if (Tml_FreeCameraActive(camera)) {
            // Tml_FreeCamera places the eye after this. No swinging around walls, which would also lower at.
            *eye = *eyeNext;
            rwData->swing.unk_18 = 0;
        } else if (rwData->startSwingTimer > 0) {
            func_80046E20(camera, &eyeAdjustment, roData->distMin, roData->unk_0C, &sp98, &rwData->swing);
        } else {
            sp88 = *eyeNext;
            rwData->swing.swingUpdateRate = camera->yawUpdateRateInv = roData->unk_0C * 2.0f;
            if (Camera_BGCheck(camera, at, &sp88)) {
                rwData->swingYawTarget = atEyeNextGeo.yaw;
                rwData->startSwingTimer = -1;
            } else {
                *eye = *eyeNext;
            }
            rwData->swing.unk_18 = 0;
        }

        if (rwData->swing.unk_18 != 0) {
            camera->inputDir.y =
                Camera_LERPCeilS(camera->inputDir.y + (s16)((s16)(rwData->swing.unk_16 - 0x7FFF) - camera->inputDir.y),
                                 camera->inputDir.y, 1.0f - (0.99f * sp98), 0xA);
        }

        if (roData->interfaceField & NORMAL1_FLAG_2) {
            camera->inputDir.x = -atEyeGeo.pitch;
            camera->inputDir.y = atEyeGeo.yaw - 0x7FFF;
            camera->inputDir.z = 0;
        } else {
            eyeAdjustment = OLib_Vec3fDiffToVecGeo(eye, at);
            camera->inputDir.x = eyeAdjustment.pitch;
            camera->inputDir.y = eyeAdjustment.yaw;
            camera->inputDir.z = 0;
        }

        if (gSaveContext.save.info.playerData.health <= 16 && ((camera->play->state.frames % 256) == 0)) {
            wiggleAdj = Rand_ZeroOne() * 10000.0f;
            camera->inputDir.y = wiggleAdj + camera->inputDir.y;
        }
    } else {
        rwData->swing.swingUpdateRate = roData->unk_0C;
        rwData->swing.unk_18 = 0;
        sUpdateCameraDirection = 0;
        *eye = *eyeNext;
    }

    Game_CameraNormal1Eye(camera, eye);

    spA0 = (gSaveContext.save.info.playerData.health <= 16 ? 0.8f : 1.0f);
    camera->fov = Camera_LERPCeilF(roData->fovTarget * spA0, camera->fov, camera->fovUpdateRate, 1.0f);
    camera->roll = Camera_LERPCeilS(0, camera->roll, 0.5f, 0xA);
    camera->atLERPStepScale = Camera_ClampLERPScale(camera, roData->atLERPScaleMax);
    return 1;
}
