#include "patches.h"
#include "final_boss.h"
#include "transform_ids.h"

#include "actor.h"
#include "animation.h"
#include "bgcheck.h"
#include "camera.h"
#include "cutscene.h"
#include "effect.h"
#include "gfx.h"
#include "gfx_setupdl.h"
#include "libc64/qrand.h"
#include "libu64/pad.h"
#include "light.h"
#include "play_state.h"
#include "player.h"
#include "rand.h"
#include "save.h"
#include "sfx.h"
#include "sys_matrix.h"
#include "vis.h"
#include "z_lib.h"

// Magic Hourglass, TML's item in the boomerang slot. It takes Link back along his path to where he was a few
// seconds ago. TML built it on the boomerang, so you had to aim and throw first, then code1 jumped him back in steps.
//
// Here he holds it up, turns it over, and glides back along a sand road to a clock face on the target spot, with
// its hand running backwards. Everything uses gameplay_keep textures: the sand is the gold from the hourglass icon,
// the clock is the teal of its ends and the Song of Time blue. The world goes gray-blue through VisMono (the filter
// cutscenes use for flashbacks), and the road and clock draw after it in color. A cast camera swings around to his
// front as he raises it and pulls back as he goes.
//
// Position and facing are recorded every frame at the start of his update (Tml_HourglassFrame). History resets on
// room changes and on any jump bigger than a frame of movement (void outs, warps), so a rewind only covers ground he
// walked. His update is skipped while gliding, as code1 did, or it would see him off the ground on slopes and drop
// him into a fall. The game camera picks up from the cast camera when he lands.

// 8 seconds back at most
#define REWIND_DEPTH 160
// A rewind drops the history after the spot it went back to, and what's older stays. Room for three full rewinds in
// a row, or a second one soon after the first only had a few frames left and barely moved Link (the boss fight).
#define HISTORY_SIZE (REWIND_DEPTH * 3 + 16)
// too short to bother
#define MIN_DEPTH 6
#define MIN_LENGTH 20.0f
#define JUMP_DISTANCE 150.0f

// cast length, frames
#define RAISE_FRAMES 7
#define TURN_FRAMES 8
#define AFTER_FRAMES 16
// how long he holds it lowered after landing
#define LOWER_FRAMES 7

// gameplay_keep's take-out anim: hand comes from behind his back, item overhead by frame 36
#define ANIM_TAKE_OUT ((LinkAnimationHeader*)0x04003198)
#define RAISE_FROM 26.0f
#define HOLD_FRAME 36.0f

// object_link_child's hourglass, the one TML put in the boomerang hand. In hand space it lies along x around
// (0, 377, -80). FLIP_AXIS flips it end over end across Link's front, TOSS_UP is straight up while held high.
#define HOURGLASS_DL ((Gfx*)0x06006360)
static Vec3f sCenter = { 0.0f, 377.0f, -80.0f };
static Vec3f sFlipAxis = { 0.0f, 0.85f, 0.528f };
static Vec3f sTossUp = { 0.635f, 0.719f, -0.281f };
#define TOSS_HEIGHT 750.0f

// gameplay_keep textures
#define TEX_SAND_STREAKS ((void*)0x04032C90) // i8 32x32
#define TEX_SAND_CLOUD ((void*)0x04032490)   // i8 32x32
#define TEX_RIPPLES ((void*)0x040244B0)      // i8 64x64
#define TEX_RING ((void*)0x040190B0)         // i8 64x64
#define TEX_COMET ((void*)0x04011230)        // i8 64x32
#define TEX_TWINKLE ((void*)0x040378E0)      // i4 16x16
#define TEX_FLASH ((void*)0x04010228)        // i8 64x64

// road rows are placed once along the path, ROAD_SPACING apart, and stay put while it's used up
#define ROAD_MAX_ROWS 128
#define ROAD_SPACING 12.0f
#define ROAD_HALF_WIDTH 16.0f
// vertices per row, out to the faded edges
#define ROAD_ACROSS 5
#define SAND_GRAINS 72
// a height step bigger than this between rows is a drop he jumped down, left as a gap
#define ROAD_STEP 16.0f
// no floor (floorHeight's "none" value)
#define NO_FLOOR -32000.0f
#define DIAL_RADIUS 32.0f
#define DIAL_TICKS 12
#define COMET_ROWS 9
#define COMET_SPAN 0x4800

// Cast camera: in front of him to his left, by the hand with the hourglass, looking up at it as he raises it,
// then pulling back and up with the path behind him. Distances are flat from the look-at point, rises are above it.
#define HERO_YAW 0x1800
#define HERO_AT 44.0f
#define HERO_FLAT 95.0f
#define HERO_RISE -12.0f
#define GLIDE_AT 34.0f
#define GLIDE_FLAT 165.0f
#define GLIDE_RISE 50.0f
// FOV, narrower as he raises it and wider while pulled back
#define CAM_PUSH 6.0f
#define CAM_RUSH 9.0f
// distance it keeps from walls or ground between it and Link
#define CAM_CLEARANCE 12.0f

// player overlay functions, wherever the kaleido manager loaded it
#define PLAYER_OVL_LOADED_ADDR 0x8012D1BC
#define PLAYER_OVL_VRAM 0x80832210
#define PLAYER_FUNC(vram) (*(u32*)PLAYER_OVL_LOADED_ADDR + ((vram) - PLAYER_OVL_VRAM))
#define PLAYER_SETUP_ACTION 0x80835C58
// Player_Action_808507F4, casting a spell. With actionVar1 below 0 it plays the anim and goes back to standing
#define PLAYER_ACTION_CAST 0x808507F4
// func_80839FFC, back to standing (or lock-on stance)
#define PLAYER_STAND 0x80839FFC
// func_808334E4, standing anim for the held item
#define PLAYER_STANDING_ANIM 0x808334E4

typedef s32 (*SetupActionFunc)(PlayState* play, Player* player, PlayerActionFunc actionFunc, s32 flags);
typedef void (*StandFunc)(Player* player, PlayState* play);
typedef LinkAnimationHeader* (*StandingAnimFunc)(Player* player);

typedef struct HistoryEntry {
    Vec3f pos;
    f32 floor;
    s16 yaw;
} HistoryEntry;

typedef struct RoadRow {
    Vec3f pos;
    Vec3f side;
    f32 along;
    s32 shown;
} RoadRow;

typedef enum CastPhase {
    CAST_NONE,
    CAST_QUEUED,
    CAST_RAISE,
    CAST_TURN,
    CAST_REWIND,
} CastPhase;

// effect amounts for this frame, set in update for the draw
typedef struct Look {
    f32 grade;
    f32 glow;
    f32 road;
    f32 reach;
    f32 dial;
    f32 dialScale;
    f32 flash;
    f32 turn;
    f32 toss;
} Look;

static HistoryEntry sHistory[HISTORY_SIZE];
static s32 sNewest;
static s32 sCount;
static s16 sScene = -1;
static s8 sRoom = -1;
static u32 sLastFrames;
static Vec3f sLastPos;

// path taken from history when the cast starts: sPath[0] is where he stands, sArc how far along it
static HistoryEntry sPath[REWIND_DEPTH + 1];
static f32 sArc[REWIND_DEPTH + 1];
static s32 sDepth;
static f32 sLength;
static RoadRow sRoad[ROAD_MAX_ROWS];
static s32 sRoadRows;
// floor at the end of the path
static Vec3f sDial;

static s32 sPhase;
static s32 sPhaseFrame;
static s32 sClock;
static s32 sRewindFrames;
static f32 sTravelled;
static s16 sYaw;
static s32 sSweep;
static s32 sHeld;
static s32 sAfter;
static s32 sArrived;
static u32 sArrivals;
static PlayerActionFunc sStanding;
static Look sLook;
static Look sFadeFrom;

static LightInfo sLightInfo;
static LightNode* sLight;
static s32 sMono;

// cast camera start (the game camera's position, from Link) and how much of its distance fits
static s16 sCamId = CAM_ID_NONE;
static Vec3f sCamAt0;
static s16 sCamYaw0;
static f32 sCamFlat0;
static f32 sCamRise0;
static f32 sCamFov0;
static s16 sHeroYaw;
static s16 sGlideYaw;
static f32 sCamReach;

// Camera_Init sets it, see maze_warp.c
extern s32 sSceneInitLetterboxTimer;
extern VisMono sPlayVisMono;
extern Color_RGBA8_u32 gVisMonoColor;

// Song of Time blue, hourglass end teal, sand gold
static Color_RGB8 sTimeBlue = { 70, 120, 255 };
static Color_RGB8 sTeal = { 90, 235, 215 };
static Color_RGB8 sSandLight = { 255, 236, 176 };
static Color_RGB8 sSandDark = { 196, 132, 56 };

static f32 ease(f32 t) {
    t = CLAMP(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// stronger ease than smoothstep: gentle start and landing, fast middle
static f32 ease_more(f32 t) {
    return ease(ease(t));
}

static HistoryEntry* history(s32 back) {
    return &sHistory[(sNewest - back + HISTORY_SIZE * 2) % HISTORY_SIZE];
}

static void forget(void) {
    sCount = 0;
}

static void keep_history(Player* player) {
    if (sCount > 0 && Math_Vec3f_DistXYZ(&player->actor.world.pos, &sLastPos) > JUMP_DISTANCE) {
        forget();
    }
    sNewest = (sNewest + 1) % HISTORY_SIZE;
    sHistory[sNewest].pos = player->actor.world.pos;
    sHistory[sNewest].yaw = player->actor.shape.rot.y;
    sHistory[sNewest].floor = ((player->actor.floorHeight > NO_FLOOR + 1.0f) &&
                               (player->actor.world.pos.y - player->actor.floorHeight < 400.0f))
                                  ? player->actor.floorHeight
                                  : NO_FLOOR;
    if (sCount < HISTORY_SIZE) {
        sCount++;
    }
    sLastPos = player->actor.world.pos;
}

// build the path from history, false if it's too short
static s32 take_path(void) {
    sDepth = MIN(sCount - 1, REWIND_DEPTH);
    if (sDepth < MIN_DEPTH) {
        return false;
    }
    sPath[0] = *history(0);
    sArc[0] = 0.0f;
    for (s32 i = 1; i <= sDepth; i++) {
        sPath[i] = *history(i);
        sArc[i] = sArc[i - 1] + Math_Vec3f_DistXYZ(&sPath[i].pos, &sPath[i - 1].pos);
    }
    sLength = sArc[sDepth];
    return sLength >= MIN_LENGTH;
}

// point a distance back along the path, and the floor under it
static Vec3f path_point(f32 distance, s16* yaw, f32* floor) {
    s32 k = 0;
    distance = CLAMP(distance, 0.0f, sLength);
    while ((k < sDepth - 1) && (sArc[k + 1] < distance)) {
        k++;
    }
    f32 span = sArc[k + 1] - sArc[k];
    f32 frac = (span > 0.001f) ? (distance - sArc[k]) / span : 0.0f;
    HistoryEntry* a = &sPath[k];
    HistoryEntry* b = &sPath[k + 1];
    if (yaw != NULL) {
        *yaw = a->yaw + (s16)((s16)(b->yaw - a->yaw) * frac);
    }
    if (floor != NULL) {
        *floor =
            ((a->floor == NO_FLOOR) || (b->floor == NO_FLOOR)) ? NO_FLOOR : a->floor + (b->floor - a->floor) * frac;
    }
    return (Vec3f){
        a->pos.x + (b->pos.x - a->pos.x) * frac,
        a->pos.y + (b->pos.y - a->pos.y) * frac,
        a->pos.z + (b->pos.z - a->pos.z) * frac,
    };
}

// Sand road from where he stands to the clock. Where he jumped it follows the ground under the jump, and a drop
// he jumped down leaves a gap instead of a ramp in the air.
static void lay_road(void) {
    Vec3f side = { ROAD_HALF_WIDTH, 0.0f, 0.0f };
    f32 floor;

    sDial = path_point(sLength, NULL, &floor);
    if ((floor != NO_FLOOR) && (sDial.y - floor < 150.0f)) {
        sDial.y = floor;
    }
    sRoadRows = CLAMP((s32)(sLength / ROAD_SPACING) + 2, 8, ROAD_MAX_ROWS);
    for (s32 k = 0; k < sRoadRows; k++) {
        RoadRow* row = &sRoad[k];
        f32 along = sLength * k / (sRoadRows - 1);
        Vec3f p = path_point(along, NULL, &floor);
        Vec3f ahead = path_point(along - 6.0f, NULL, NULL);
        Vec3f behind = path_point(along + 6.0f, NULL, NULL);
        f32 dx = behind.x - ahead.x;
        f32 dz = behind.z - ahead.z;
        f32 length = sqrtf(SQ(dx) + SQ(dz));
        if (length > 0.5f) {
            side = (Vec3f){ dz / length * ROAD_HALF_WIDTH, 0.0f, -dx / length * ROAD_HALF_WIDTH };
        }
        row->along = along;
        row->shown = (floor != NO_FLOOR);
        row->pos = (Vec3f){ p.x - sDial.x, (row->shown ? floor : p.y) + 2.5f - sDial.y, p.z - sDial.z };
        row->side = side;
    }
    for (s32 k = 1; k < sRoadRows; k++) {
        if (fabsf(sRoad[k].pos.y - sRoad[k - 1].pos.y) > ROAD_STEP) {
            sRoad[k].shown = sRoad[k - 1].shown = false;
        }
    }
}

// Move home too: his update starts by setting prevPos to it, and the wall check sweeps from there
static void place_link(Player* player, Vec3f* pos, s16 yaw) {
    player->actor.world.pos = *pos;
    player->actor.home.pos = *pos;
    player->actor.prevPos = *pos;
    player->actor.shape.rot.y = yaw;
    player->actor.world.rot.y = yaw;
    player->yaw = yaw;
    player->actor.speed = 0.0f;
    player->speedXZ = 0.0f;
    player->actor.velocity.x = 0.0f;
    player->actor.velocity.y = 0.0f;
    player->actor.velocity.z = 0.0f;
}

static void clear_input(Input* input) {
    input->cur.button = 0;
    input->cur.stick_x = 0;
    input->cur.stick_y = 0;
    input->press.button = 0;
    input->press.stick_x = 0;
    input->press.stick_y = 0;
    input->rel.button = 0;
}

static Vec3f hourglass_pos(Player* player) {
    return (Vec3f){ player->leftHandPos.x, player->leftHandPos.y + 4.0f, player->leftHandPos.z };
}

// time sparkle, gameplay's twinkle in one of the two colors
static void spawn_mote(PlayState* play, Vec3f* pos, Vec3f* velocity, s16 scale, s32 life) {
    static Color_RGBA8 prim = { 255, 255, 255, 255 };
    Color_RGBA8 env = (Rand_ZeroOne() < 0.5f) ? (Color_RGBA8){ sTimeBlue.r, sTimeBlue.g, sTimeBlue.b, 0 }
                                              : (Color_RGBA8){ sTeal.r, sTeal.g, sTeal.b, 0 };
    Vec3f accel = { 0.0f, 0.03f, 0.0f };
    EffectSsKiraKira_SpawnDispersed(play, pos, velocity, &accel, &prim, &env, scale, life);
}

static void motes_at(PlayState* play, Vec3f* at, s32 count, f32 spread, f32 speed) {
    for (s32 i = 0; i < count; i++) {
        Vec3f pos = { at->x + Rand_CenteredFloat(spread), at->y + Rand_CenteredFloat(spread),
                      at->z + Rand_CenteredFloat(spread) };
        Vec3f velocity = { Rand_CenteredFloat(speed), 0.3f + Rand_ZeroOne() * speed, Rand_CenteredFloat(speed) };
        spawn_mote(play, &pos, &velocity, 900 + Rand_ZeroOne() * 600, 14 + Rand_ZeroOne() * 10);
    }
}

static void motes_on_rim(PlayState* play, Vec3f* center, s32 count, f32 outward) {
    for (s32 i = 0; i < count; i++) {
        s16 angle = (count > 2) ? (s16)(i * (0x10000 / count) + (s32)Rand_CenteredFloat(0x800))
                                : (s16)(s32)(Rand_ZeroOne() * 0x10000);
        Vec3f pos = { center->x + Math_SinS(angle) * DIAL_RADIUS, center->y + 2.0f,
                      center->z + Math_CosS(angle) * DIAL_RADIUS };
        Vec3f velocity = { Math_SinS(angle) * outward, 0.5f + Rand_ZeroOne() * 0.8f, Math_CosS(angle) * outward };
        spawn_mote(play, &pos, &velocity, 1000 + Rand_ZeroOne() * 500, 18 + Rand_ZeroOne() * 10);
    }
}

// Gray-blue world during the rewind. VisMono's gray goes from its second color at black to its first at white,
// and the first's alpha is the coverage. Cutscenes set the first and leave the second black, so restore that.
static void set_mono(f32 strength) {
    if (strength > 0.004f) {
        gVisMonoColor.r = 190;
        gVisMonoColor.g = 212;
        gVisMonoColor.b = 255;
        gVisMonoColor.a = 230 * strength;
        sPlayVisMono.params.color2.r = 14;
        sPlayVisMono.params.color2.g = 22;
        sPlayVisMono.params.color2.b = 56;
        sPlayVisMono.params.color2.a = 0;
        sMono = true;
    } else if (sMono) {
        gVisMonoColor.a = 0;
        sPlayVisMono.params.color2.rgba = 0;
        sMono = false;
    }
}

// a new play state has its own lights, cameras and filter, without ours
static void drop_world_state(void) {
    sLight = NULL;
    sMono = false;
    sCamId = CAM_ID_NONE;
}

static void set_light(PlayState* play, Vec3f* pos, f32 strength) {
    if (strength <= 0.01f) {
        if (sLight != NULL) {
            LightContext_RemoveLight(play, &play->lightCtx, sLight);
            sLight = NULL;
        }
        return;
    }
    Lights_PointNoGlowSetInfo(&sLightInfo, pos->x, pos->y, pos->z, sTeal.r * strength, sTeal.g * strength,
                              sTeal.b * strength, 90 + 110 * strength);
    if (sLight == NULL) {
        sLight = LightContext_InsertLight(play, &play->lightCtx, &sLightInfo);
    }
}

// cast camera, starting from the game's
static void take_camera(PlayState* play, Player* player) {
    Camera* mainCam = play->cameraPtrs[CAM_ID_MAIN];
    s32 letterboxTimer = sSceneInitLetterboxTimer;
    Vec3f* link = &player->actor.world.pos;
    s16 camId;

    // the final boss camera keeps both in view during the cast
    if ((mainCam == NULL) || (play->activeCamId != CAM_ID_MAIN) || Tml_BossCameraActive(play)) {
        return;
    }
    camId = Play_CreateSubCamera(play);
    sSceneInitLetterboxTimer = letterboxTimer;
    if (camId == CAM_ID_NONE) {
        return;
    }
    sCamId = camId;
    Math_Vec3f_Diff(&mainCam->at, link, &sCamAt0);
    sCamYaw0 = Math_Vec3f_Yaw(&mainCam->at, &mainCam->eye);
    sCamFlat0 = Math_Vec3f_DistXZ(&mainCam->at, &mainCam->eye);
    sCamRise0 = mainCam->eye.y - mainCam->at.y;
    sCamFov0 = mainCam->fov;
    sHeroYaw = player->actor.shape.rot.y + HERO_YAW;
    // facing him from past where he stands, away from the clock
    sGlideYaw = (Math_Vec3f_DistXZ(&sDial, link) > 30.0f) ? Math_Vec3f_Yaw(&sDial, link) : player->actor.shape.rot.y;
    sCamReach = 1.0f;
    Play_ChangeCameraStatus(play, CAM_ID_MAIN, CAM_STAT_WAIT);
    Play_ChangeCameraStatus(play, camId, CAM_STAT_ACTIVE);
    Play_SetCameraFov(play, camId, mainCam->fov);
    Play_SetCameraAtEye(play, camId, &mainCam->at, &mainCam->eye);
}

// Cast camera position this frame. Moves in when something's in the way and eases back out.
static void film(PlayState* play, Player* player) {
    Camera* camera = (sCamId != CAM_ID_NONE) ? play->cameraPtrs[sCamId] : NULL;
    Vec3f* link = &player->actor.world.pos;
    f32 room = 1.0f;
    f32 k;
    f32 flat;
    f32 rise;
    f32 fov;
    f32 length;
    s16 yaw;
    Vec3f at;
    Vec3f eye;
    Vec3f far;
    Vec3f hit;
    CollisionPoly* poly;
    s32 bgId;

    if (camera == NULL) {
        return;
    }
    if (sPhase == CAST_REWIND) {
        k = ease(sPhaseFrame / (f32)sRewindFrames);
        at = (Vec3f){ link->x, link->y + HERO_AT + (GLIDE_AT - HERO_AT) * k, link->z };
        yaw = sHeroYaw + (s16)((s16)(sGlideYaw - sHeroYaw) * k);
        flat = HERO_FLAT + (GLIDE_FLAT - HERO_FLAT) * k;
        rise = HERO_RISE + (GLIDE_RISE - HERO_RISE) * k;
        // back to the game camera by the time he lands
        fov = sCamFov0 - CAM_PUSH * (1.0f - k) + CAM_RUSH * Math_SinS((s16)(k * 0x8000));
    } else {
        k = ease((sPhaseFrame + ((sPhase == CAST_TURN) ? RAISE_FRAMES : 0)) / (f32)(RAISE_FRAMES + TURN_FRAMES));
        at = (Vec3f){ link->x + sCamAt0.x * (1.0f - k), link->y + sCamAt0.y + (HERO_AT - sCamAt0.y) * k,
                      link->z + sCamAt0.z * (1.0f - k) };
        yaw = sCamYaw0 + (s16)((s16)(sHeroYaw - sCamYaw0) * k);
        flat = sCamFlat0 + (HERO_FLAT - sCamFlat0) * k;
        rise = sCamRise0 + (HERO_RISE - sCamRise0) * k;
        fov = sCamFov0 - CAM_PUSH * k;
    }
    eye = (Vec3f){ at.x + Math_SinS(yaw) * flat, at.y + rise, at.z + Math_CosS(yaw) * flat };

    length = Math_Vec3f_DistXYZ(&at, &eye);
    if (length > 1.0f) {
        f32 past = (length + CAM_CLEARANCE) / length;
        far = (Vec3f){ at.x + (eye.x - at.x) * past, at.y + (eye.y - at.y) * past, at.z + (eye.z - at.z) * past };
        if (BgCheck_CameraLineTest1(&play->colCtx, &at, &far, &hit, &poly, true, true, true, true, &bgId)) {
            room = CLAMP((Math_Vec3f_DistXYZ(&at, &hit) - CAM_CLEARANCE) / length, 0.2f, 1.0f);
        }
    }
    sCamReach = (room < sCamReach) ? room : sCamReach + (room - sCamReach) * 0.15f;
    eye = (Vec3f){ at.x + (eye.x - at.x) * sCamReach, at.y + (eye.y - at.y) * sCamReach,
                   at.z + (eye.z - at.z) * sCamReach };
    Play_SetCameraAtEye(play, sCamId, &at, &eye);
    Play_SetCameraFov(play, sCamId, fov);
}

// game camera continues from the cast camera
static void give_camera_back(PlayState* play) {
    Camera* camera = (sCamId != CAM_ID_NONE) ? play->cameraPtrs[sCamId] : NULL;

    if (camera != NULL) {
        Vec3f at = camera->at;
        Vec3f eye = camera->eye;

        Play_SetCameraAtEye(play, CAM_ID_MAIN, &at, &eye);
        Play_ReturnToMainCam(play, sCamId, 0);
    }
    sCamId = CAM_ID_NONE;
}

static void restore_models(Player* player) {
    if (sHeld) {
        Player_SetModels(player, player->modelGroup);
        sHeld = false;
    }
}

static void finish(s32 arrived) {
    sFadeFrom = sLook;
    sArrived = arrived;
    if (arrived) {
        sArrivals++;
    }
    sPhase = CAST_NONE;
    sAfter = 1;
}

// back to his stance, lowering his arm
static void let_go(PlayState* play, Player* player) {
    StandFunc stand = (StandFunc)PLAYER_FUNC(PLAYER_STAND);
    StandingAnimFunc standing_anim = (StandingAnimFunc)PLAYER_FUNC(PLAYER_STANDING_ANIM);
    LinkAnimationHeader* anim;

    stand(player, play);
    anim = standing_anim(player);
    LinkAnimation_Change(play, &player->skelAnime, anim, 1.0f, 0.0f, Animation_GetLastFrame(anim), ANIMMODE_ONCE,
                         -8.0f);
}

// something else took over Link or the room changed mid cast, so let him go where he is
static void cancel(PlayState* play, Player* player) {
    Vec3f at = hourglass_pos(player);
    if (sHeld) {
        motes_at(play, &at, 6, 6.0f, 0.8f);
    }
    restore_models(player);
    if ((uintptr_t)player->actionFunc == PLAYER_FUNC(PLAYER_ACTION_CAST)) {
        let_go(play, player);
    }
    give_camera_back(play);
    if (sPhase == CAST_REWIND) {
        forget();
        sLastPos = player->actor.world.pos;
    }
    finish(false);
}

static void arrive(PlayState* play, Player* player) {
    // drop the history after the spot he went back to
    sNewest = (sNewest - sDepth + HISTORY_SIZE) % HISTORY_SIZE;
    sCount -= sDepth;
    sLastPos = player->actor.world.pos;

    give_camera_back(play);
    // he keeps holding it while lowering his arm, see put_away
    let_go(play, player);
    sStanding = player->actionFunc;
    motes_on_rim(play, &sDial, 14, 1.6f);
    finish(true);
}

// put the hourglass back where it came from
static void put_away(PlayState* play, Player* player) {
    Vec3f at = hourglass_pos(player);

    motes_at(play, &at, 8, 6.0f, 0.9f);
    restore_models(player);
}

static s32 can_cast(PlayState* play, Player* player) {
    return (player->actor.bgCheckFlags & BGCHECKFLAG_GROUND) && (player->heldItemAction == player->itemAction) &&
           !(player->stateFlags1 &
             (PLAYER_STATE1_TALKING | PLAYER_STATE1_DEAD | PLAYER_STATE1_CARRYING_ACTOR | PLAYER_STATE1_13 |
              PLAYER_STATE1_14 | PLAYER_STATE1_18 | PLAYER_STATE1_19 | PLAYER_STATE1_21 | PLAYER_STATE1_SHIELDING |
              PLAYER_STATE1_23 | PLAYER_STATE1_27 | PLAYER_STATE1_29)) &&
           !(player->stateFlags2 & PLAYER_STATE2_CRAWLING) && (play->csCtx.state == CS_STATE_IDLE) &&
           (player->csAction == PLAYER_CSACTION_NONE);
}

static void start_cast(PlayState* play, Player* player, Input* input) {
    SetupActionFunc setup_action = (SetupActionFunc)PLAYER_FUNC(PLAYER_SETUP_ACTION);

    keep_history(player);
    if (!take_path()) {
        sPhase = CAST_NONE;
        return;
    }
    lay_road();

    setup_action(play, player, (PlayerActionFunc)PLAYER_FUNC(PLAYER_ACTION_CAST), 0);
    player->av1.actionVar1 = -1;
    player->actor.speed = 0.0f;
    player->speedXZ = 0.0f;
    // the frame is set manually every frame from here (cast_step), so it never ends and releases him
    LinkAnimation_Change(play, &player->skelAnime, ANIM_TAKE_OUT, 0.0f, RAISE_FROM,
                         Animation_GetLastFrame(ANIM_TAKE_OUT), ANIMMODE_ONCE, -4.0f);

    // boomerang hand models with a plain fist, the hourglass is drawn separately (Tml_HourglassHand)
    Player_SetModels(player, PLAYER_MODELGROUP_BOOMERANG);
    if (!LINK_IS_ADULT) {
        player->leftHandDLists = gPlayerLeftHandClosedDLs + gSaveContext.save.linkAge;
    }
    sHeld = true;
    take_camera(play, player);

    sPhase = CAST_RAISE;
    sPhaseFrame = 0;
    sClock = 0;
    sSweep = 0;
    sTravelled = 0.0f;
    sYaw = player->actor.shape.rot.y;
    sAfter = 0;
    sRewindFrames = CLAMP(14 + (s32)(sLength / 45.0f), 16, 28);
    clear_input(input);
}

static void rewind_step(PlayState* play, Player* player) {
    f32 t = sPhaseFrame / (f32)sRewindFrames;
    s16 yaw;
    f32 floor;
    Vec3f pos;

    sTravelled = sLength * ease_more(t);
    pos = path_point(sTravelled, &yaw, &floor);
    Math_SmoothStepToS(&sYaw, yaw, 2, 0x2000, 0x100);
    place_link(player, &pos, sYaw);
    // his shadow uses it and his update isn't running to find it
    if (floor != NO_FLOOR) {
        player->actor.floorHeight = floor;
    }
    // invincible during the rewind
    if (player->invincibilityTimer <= 0) {
        player->invincibilityTimer = -2;
    }

    // motes rising off the clock rim
    if (sPhaseFrame % 2 == 0) {
        motes_on_rim(play, &sDial, 1, 0.3f);
    }

    film(play, player);
    if (sPhaseFrame >= sRewindFrames) {
        arrive(play, player);
    }
}

static void cast_step(PlayState* play, Player* player, Input* input) {
    sClock++;
    sPhaseFrame++;
    clear_input(input);

    if (sPhase == CAST_RAISE) {
        player->actor.speed = 0.0f;
        player->speedXZ = 0.0f;
        player->skelAnime.curFrame =
            (s32)(RAISE_FROM + (HOLD_FRAME - RAISE_FROM) * ease(sPhaseFrame / (f32)RAISE_FRAMES));
        if (sPhaseFrame >= RAISE_FRAMES) {
            sPhase = CAST_TURN;
            sPhaseFrame = 0;
            Actor_PlaySfx(&player->actor, NA_SE_IT_SHIELD_REFLECT_MG);
        }
    } else if (sPhase == CAST_TURN) {
        Vec3f at = hourglass_pos(player);
        player->actor.speed = 0.0f;
        player->speedXZ = 0.0f;
        player->skelAnime.curFrame = HOLD_FRAME;
        sSweep += (s32)(0x500 * sPhaseFrame / (f32)TURN_FRAMES);
        motes_at(play, &at, 2, 8.0f, 0.6f);
        if (sPhaseFrame >= TURN_FRAMES) {
            sPhase = CAST_REWIND;
            sPhaseFrame = 0;
            Actor_PlaySfx(&player->actor, NA_SE_PL_MAGIC_WIND_WARP);
        }
    } else {
        player->skelAnime.curFrame = HOLD_FRAME;
        sSweep += 0x10000 / sRewindFrames;
        rewind_step(play, player);
        return;
    }
    film(play, player);
}

static void work_out_look(void) {
    Look look = { 0 };
    f32 t;

    look.dialScale = 1.0f;
    if (sPhase == CAST_RAISE) {
        t = sPhaseFrame / (f32)RAISE_FRAMES;
        look.glow = 0.5f * ease(t);
        look.grade = 0.2f * ease(t);
    } else if (sPhase == CAST_TURN) {
        t = sPhaseFrame / (f32)TURN_FRAMES;
        look.turn = t;
        look.toss = 4.0f * t * (1.0f - t);
        look.glow = 0.5f + 0.5f * Math_SinS((s16)(t * 0x8000));
        look.grade = 0.2f + 0.8f * ease(t);
        look.road = ease(t);
        look.reach = ease(t);
        look.dial = ease(t);
    } else if (sPhase == CAST_REWIND) {
        look.turn = 1.0f;
        look.glow = 0.65f + 0.2f * Math_SinS((s16)(sClock * 0x1800));
        look.grade = 1.0f;
        look.road = 1.0f;
        look.reach = 1.0f;
        look.dial = 1.0f;
    } else if (sAfter > 0) {
        t = sAfter / (f32)AFTER_FRAMES;
        look.grade = sFadeFrom.grade * (1.0f - ease(t));
        look.turn = sFadeFrom.turn;
        look.road = sFadeFrom.road * (1.0f - ease(t * 3.0f));
        look.reach = sFadeFrom.reach;
        look.dial = sFadeFrom.dial * (1.0f - ease(t));
        if (sArrived) {
            look.dialScale = 1.0f + 0.5f * ease(t);
            look.flash = 1.0f - ease(t * 2.5f);
        }
    }
    sLook = look;
}

s32 Hourglass_IsRewinding(void) {
    return sPhase == CAST_REWIND;
}

// From Tml_HourglassFrame at the start of Link's update, with the input it's about to use. True while he's
// gliding back, which skips the rest of his update.
s32 Hourglass_Frame(PlayState* play, Input* input) {
    Player* player = GET_PLAYER(play);
    if (player == NULL) {
        return false;
    }

    if (play->state.frames < sLastFrames) {
        drop_world_state();
        sPhase = CAST_NONE;
        sHeld = false;
        sAfter = 0;
    }
    sLastFrames = play->state.frames;

    if (play->sceneId != sScene || play->roomCtx.curRoom.num != sRoom) {
        if (play->sceneId == sScene) {
            set_mono(0.0f);
            set_light(play, NULL, 0.0f);
        } else {
            drop_world_state();
        }
        sScene = play->sceneId;
        sRoom = play->roomCtx.curRoom.num;
        if (sPhase >= CAST_RAISE) {
            cancel(play, player);
        }
        restore_models(player);
        sPhase = CAST_NONE;
        sAfter = 0;
        forget();
    }
    // The new room becomes current while Link is still on the old side of the doorway. Keep resetting history until
    // the change finishes and the old room unloads, so a rewind can't go back through.
    if (play->roomCtx.prevRoom.num >= 0 && sPhase == CAST_NONE) {
        forget();
    }

    if (sPhase >= CAST_RAISE) {
        if ((uintptr_t)player->actionFunc != PLAYER_FUNC(PLAYER_ACTION_CAST)) {
            cancel(play, player);
        } else {
            cast_step(play, player, input);
        }
    } else if (sPhase == CAST_QUEUED) {
        if (can_cast(play, player)) {
            start_cast(play, player, input);
        } else {
            sPhase = CAST_NONE;
        }
    }

    if (sPhase == CAST_NONE) {
        keep_history(player);
        if (sAfter > 0) {
            sAfter = (sAfter >= AFTER_FRAMES) ? 0 : sAfter + 1;
            sSweep += (s32)(0x600 * (1.0f - sAfter / (f32)AFTER_FRAMES));
        }
        if (sHeld && ((sAfter == 0) || (sAfter > LOWER_FRAMES) || (player->actionFunc != sStanding))) {
            put_away(play, player);
        }
    }

    // it moves fast enough around bends that the recomp saw a cut every frame and snapped it, so never cut
    if (sCamId != CAM_ID_NONE) {
        recomp_camera_continuous();
    }

    work_out_look();
    set_mono(sLook.grade);
    Vec3f at = hourglass_pos(player);
    set_light(play, &at, sLook.glow);
    return sPhase == CAST_REWIND;
}

// for the final boss (patches/final_boss.c), which gets frozen by the cast
s32 Tml_HourglassCastState(void) {
    if (sPhase == CAST_REWIND) {
        return HOURGLASS_GLIDING;
    }
    return (sPhase >= CAST_RAISE) ? HOURGLASS_RAISING : HOURGLASS_IDLE;
}

u32 Tml_HourglassArrivals(void) {
    return sArrivals;
}

// Replaces Player_UseItem for the hourglass (ITEM_BOOMERANG), hooked in tml.toml. The cast starts at the top of
// Link's next update, where nothing else this frame can override his action.
void Tml_HourglassUse(PlayState* play, Player* player) {
    if ((sPhase != CAST_NONE) || (sAfter > 0) || !can_cast(play, player)) {
        return;
    }
    if (!take_path()) {
        Sfx_PlaySfxCentered(NA_SE_SY_ERROR);
        return;
    }
    sPhase = CAST_QUEUED;
}

static void put_vtx(Vtx* v, f32 x, f32 y, f32 z, s32 s, s32 t, u8 r, u8 g, u8 b, f32 alpha) {
    v->v.ob[0] = x;
    v->v.ob[1] = y;
    v->v.ob[2] = z;
    v->v.flag = 0;
    v->v.tc[0] = CLAMP(s, -0x8000, 0x7FFF);
    v->v.tc[1] = CLAMP(t, -0x8000, 0x7FFF);
    v->v.cn[0] = r;
    v->v.cn[1] = g;
    v->v.cn[2] = b;
    v->v.cn[3] = (u8)CLAMP(alpha * 255.0f, 0.0f, 255.0f);
}

// flat quad on the ground around (x, z) rotated by rot, showing a full w by h texture
static void put_flat_quad(Vtx* v, f32 x, f32 z, f32 half, s16 rot, s32 w, s32 h, u8 r, u8 g, u8 b, f32 alpha) {
    static const u8 cornerS[4] = { 0, 1, 1, 0 };
    static const u8 cornerT[4] = { 0, 0, 1, 1 };
    f32 reach = half * 1.4142f;
    for (s32 i = 0; i < 4; i++) {
        s16 angle = rot + 0x2000 + i * 0x4000;
        put_vtx(&v[i], x + Math_SinS(angle) * reach, 0.0f, z + Math_CosS(angle) * reach, (cornerS[i] * w) << 5,
                (cornerT[i] * h) << 5, r, g, b, alpha);
    }
}

static Gfx* use_texture(Gfx* gfx, void* texture, s32 size, s32 w, s32 h, s32 masks, s32 maskt) {
    gDPPipeSync(gfx++);
    if (size == G_IM_SIZ_4b) {
        gDPLoadTextureBlock_4b(gfx++, texture, G_IM_FMT_I, w, h, 0, G_TX_NOMIRROR | G_TX_CLAMP,
                               G_TX_NOMIRROR | G_TX_CLAMP, masks, maskt, G_TX_NOLOD, G_TX_NOLOD);
    } else {
        gDPLoadTextureBlock(gfx++, texture, G_IM_FMT_I, G_IM_SIZ_8b, w, h, 0, G_TX_NOMIRROR | G_TX_CLAMP,
                            G_TX_NOMIRROR | G_TX_CLAMP, masks, maskt, G_TX_NOLOD, G_TX_NOLOD);
    }
    return gfx;
}

static Gfx* flat_setup(Gfx* gfx) {
    gfx = Gfx_SetupDL(gfx, SETUPDL_25);
    gDPPipeSync(gfx++);
    gSPClearGeometryMode(gfx++, G_LIGHTING | G_FOG | G_CULL_BOTH | G_TEXTURE_GEN | G_TEXTURE_GEN_LINEAR);
    gSPSetGeometryMode(gfx++, G_ZBUFFER | G_SHADE | G_SHADING_SMOOTH);
    gSPTexture(gfx++, 0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_ON);
    gDPSetCycleType(gfx++, G_CYC_1CYCLE);
    gDPSetAlphaCompare(gfx++, G_AC_NONE);
    gDPSetRenderMode(gfx++, G_RM_ZB_XLU_SURF, G_RM_ZB_XLU_SURF2);
    gDPSetCombineLERP(gfx++, TEXEL0, 0, SHADE, 0, TEXEL0, 0, SHADE, 0, TEXEL0, 0, SHADE, 0, TEXEL0, 0, SHADE, 0);
    return gfx;
}

// Sand road running toward the clock, used up from Link's feet as he goes. Two gameplay noise textures scroll
// through each other at half each so the combiner doesn't clip, and that picks between light and dark gold.
static Gfx* draw_road(Gfx* gfx, GraphicsContext* gfxCtx) {
    static const f32 across[ROAD_ACROSS] = { -1.0f, -0.55f, 0.0f, 0.55f, 1.0f };
    static const f32 acrossAlpha[ROAD_ACROSS] = { 0.0f, 0.75f, 0.9f, 0.75f, 0.0f };
    Vtx* v = GRAPH_ALLOC(gfxCtx, sizeof(Vtx) * sRoadRows * ROAD_ACROSS);
    f32 reach = sLength * sLook.reach;

    for (s32 k = 0; k < sRoadRows; k++) {
        RoadRow* row = &sRoad[k];
        f32 fade = row->shown
                       ? ease((row->along - sTravelled) / 20.0f) * ease((reach - row->along) / 24.0f) * sLook.road
                       : 0.0f;
        s32 t = (s32)(row->along * 0.6f * 32.0f);
        for (s32 j = 0; j < ROAD_ACROSS; j++) {
            f32 a = across[j];
            put_vtx(&v[k * ROAD_ACROSS + j], row->pos.x + row->side.x * a, row->pos.y, row->pos.z + row->side.z * a,
                    (s32)((a + 1.0f) * 16.0f) << 5, t, 255, 255, 255, fade * acrossAlpha[j]);
        }
    }

    gEXMatrixGroupDecomposedNormal(gfx++, HOURGLASS_ROAD_TRANSFORM_ID, G_EX_PUSH, G_MTX_MODELVIEW, G_EX_EDIT_ALLOW);
    Matrix_Translate(sDial.x, sDial.y, sDial.z, MTXMODE_NEW);
    gSPMatrix(gfx++, MATRIX_FINALIZE(gfxCtx, "", 0), G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
    gfx = flat_setup(gfx);
    gDPSetCycleType(gfx++, G_CYC_2CYCLE);
    gDPSetRenderMode(gfx++, G_RM_PASS, G_RM_ZB_XLU_SURF2);
    gDPSetCombineLERP(gfx++, TEXEL1, TEXEL0, PRIM_LOD_FRAC, TEXEL0, 0, 0, 0, 1, PRIMITIVE, ENVIRONMENT, COMBINED,
                      ENVIRONMENT, 0, 0, 0, SHADE);
    gDPSetPrimColor(gfx++, 0, 0x80, sSandLight.r, sSandLight.g, sSandLight.b, 255);
    gDPSetEnvColor(gfx++, sSandDark.r, sSandDark.g, sSandDark.b, 255);
    gDPLoadTextureBlock(gfx++, TEX_SAND_STREAKS, G_IM_FMT_I, G_IM_SIZ_8b, 32, 32, 0, G_TX_NOMIRROR | G_TX_WRAP,
                        G_TX_NOMIRROR | G_TX_WRAP, 5, 5, G_TX_NOLOD, G_TX_NOLOD);
    gDPLoadMultiBlock(gfx++, TEX_SAND_CLOUD, 0x100, 1, G_IM_FMT_I, G_IM_SIZ_8b, 32, 32, 0, G_TX_NOMIRROR | G_TX_WRAP,
                      G_TX_NOMIRROR | G_TX_WRAP, 5, 5, G_TX_NOLOD, G_TX_NOLOD);
    gSPDisplayList(gfx++, Gfx_TwoTexScroll(gfxCtx, 0, 0, sClock * 12, 32, 32, 1, sClock * 3, sClock * 6, 32, 32));

    for (s32 first = 0; first < sRoadRows - 1; first += 5) {
        s32 rows = MIN(6, sRoadRows - first);
        gSPVertex(gfx++, &v[first * ROAD_ACROSS], rows * ROAD_ACROSS, 0);
        for (s32 r = 0; r < rows - 1; r++) {
            for (s32 j = 0; j < ROAD_ACROSS - 1; j++) {
                s32 a = r * ROAD_ACROSS + j;
                gSP2Triangles(gfx++, a, a + 1, a + ROAD_ACROSS + 1, 0, a, a + ROAD_ACROSS + 1, a + ROAD_ACROSS, 0);
            }
        }
    }
    gEXPopMatrixGroup(gfx++, G_MTX_MODELVIEW);
    return gfx;
}

// Sand grains hopping along the road to the clock, every fifth one a glint. Each keeps its vertex slot every frame,
// hidden ones too, so they interpolate without popping.
static Gfx* draw_grains(Gfx* gfx, PlayState* play, GraphicsContext* gfxCtx) {
    static const u8 cornerS[4] = { 0, 1, 1, 0 };
    static const u8 cornerT[4] = { 1, 1, 0, 0 };
    Vtx* v = GRAPH_ALLOC(gfxCtx, sizeof(Vtx) * SAND_GRAINS * 4);
    f32 spacing = sLength / (sRoadRows - 1);
    f32 reach = sLength * sLook.reach;
    f32 dx = play->view.at.x - play->view.eye.x;
    f32 dz = play->view.at.z - play->view.eye.z;
    f32 flat = sqrtf(SQ(dx) + SQ(dz));
    Vec3f right = (flat > 0.01f) ? (Vec3f){ dz / flat, 0.0f, -dx / flat } : (Vec3f){ 1.0f, 0.0f, 0.0f };

    for (s32 i = 0; i < SAND_GRAINS; i++) {
        u32 seed = (u32)(i + 1) * 2654435761u;
        f32 lane = ((seed >> 8) & 0xFF) / 255.0f * 1.5f - 0.75f;
        f32 speed = 1.5f + ((seed >> 16) & 0xFF) / 255.0f * 2.5f;
        f32 phase = ((seed >> 24) & 0xFF) / 255.0f;
        s32 glint = (i % 5 == 0);
        f32 along = phase * sLength + sClock * speed;
        along -= (s32)(along / sLength) * sLength;

        f32 f = along / spacing;
        s32 k = CLAMP((s32)f, 0, sRoadRows - 2);
        f32 frac = f - k;
        RoadRow* a = &sRoad[k];
        RoadRow* b = &sRoad[k + 1];
        f32 hop = 1.2f * fabsf(Math_SinS((s16)(sClock * 0xA00 + i * 0x2F31)));
        Vec3f p = {
            a->pos.x + (b->pos.x - a->pos.x) * frac + (a->side.x + (b->side.x - a->side.x) * frac) * lane,
            a->pos.y + (b->pos.y - a->pos.y) * frac + 1.0f + hop,
            a->pos.z + (b->pos.z - a->pos.z) * frac + (a->side.z + (b->side.z - a->side.z) * frac) * lane,
        };
        f32 alpha = (a->shown && b->shown) ? ease((along - sTravelled) / 16.0f) * ease((reach - along) / 16.0f) *
                                                 ease((sLength - along) / 12.0f) * sLook.road
                                           : 0.0f;
        f32 size = glint ? 2.2f : 0.9f + phase * 0.7f;
        if (glint) {
            alpha *= 0.55f + 0.45f * Math_SinS((s16)(sClock * 0x1C00 + i * 0x3000));
        }

        for (s32 c = 0; c < 4; c++) {
            f32 side = (cornerS[c] ? size : -size);
            f32 up = (cornerT[c] ? -size : size);
            put_vtx(&v[i * 4 + c], p.x + right.x * side, p.y + up, p.z + right.z * side, (cornerS[c] * 64) << 5,
                    (cornerT[c] * 64) << 5, 255, glint ? 250 : sSandLight.g, glint ? 225 : sSandLight.b, alpha);
        }
    }

    gEXMatrixGroupDecomposedVerts(gfx++, HOURGLASS_SAND_TRANSFORM_ID, G_EX_PUSH, G_MTX_MODELVIEW, G_EX_EDIT_ALLOW);
    Matrix_Translate(sDial.x, sDial.y, sDial.z, MTXMODE_NEW);
    gSPMatrix(gfx++, MATRIX_FINALIZE(gfxCtx, "", 0), G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
    gfx = flat_setup(gfx);
    gfx = use_texture(gfx, TEX_FLASH, G_IM_SIZ_8b, 64, 64, 6, 6);
    for (s32 first = 0; first < SAND_GRAINS; first += 8) {
        s32 grains = MIN(8, SAND_GRAINS - first);
        gSPVertex(gfx++, &v[first * 4], grains * 4, 0);
        for (s32 g = 0; g < grains; g++) {
            s32 q = g * 4;
            gSP2Triangles(gfx++, q, q + 1, q + 2, 0, q, q + 2, q + 3, 0);
        }
    }
    gEXPopMatrixGroup(gfx++, G_MTX_MODELVIEW);
    return gfx;
}

// Clock face on the target spot: rings, twelve ticks, and a comet hand running backwards around the rim that
// lights the ticks as it passes
static Gfx* draw_dial(Gfx* gfx, GraphicsContext* gfxCtx) {
    enum {
        RIPPLES = 0,
        RING = 4,
        TICKS = 8,
        COMET = TICKS + DIAL_TICKS * 4,
        FLASH = COMET + COMET_ROWS * 2,
        VERTS = FLASH + 4
    };
    Vtx* v = GRAPH_ALLOC(gfxCtx, sizeof(Vtx) * VERTS);
    f32 radius = DIAL_RADIUS * sLook.dialScale;
    f32 alpha = sLook.dial;
    s16 sweep = (s16)sSweep;

    put_flat_quad(&v[RIPPLES], 0.0f, 0.0f, radius * 1.1f, (s16)(sSweep / 6), 64, 64, 110, 160, 255, 0.8f * alpha);
    put_flat_quad(&v[RING], 0.0f, 0.0f, radius * 1.15f, 0, 64, 64, sTeal.r, sTeal.g, sTeal.b, alpha);
    for (s32 i = 0; i < DIAL_TICKS; i++) {
        s16 angle = i * (0x10000 / DIAL_TICKS);
        // how far the comet is past this tick, ticks light up as it passes and fade after
        u16 past = (u16)(sweep - angle);
        f32 lit = 1.0f - CLAMP(past / (f32)0x5000, 0.0f, 1.0f);
        f32 tick = (i % 3 == 0) ? 6.0f : 4.5f;
        put_flat_quad(&v[TICKS + i * 4], Math_SinS(angle) * radius * 0.8f, Math_CosS(angle) * radius * 0.8f,
                      tick * (1.0f + 0.4f * lit), angle, 16, 16, 200 + 55 * lit, 255, 245, (0.5f + 0.5f * lit) * alpha);
    }
    for (s32 j = 0; j < COMET_ROWS; j++) {
        f32 f = j / (f32)(COMET_ROWS - 1);
        s16 angle = sweep - (s16)(f * COMET_SPAN);
        f32 in = radius * 0.94f - 4.0f;
        f32 out = radius * 0.94f + 4.0f;
        put_vtx(&v[COMET + j * 2], Math_SinS(angle) * in, 0.5f, Math_CosS(angle) * in, (s32)(f * 64) << 5, 0, 230, 255,
                250, alpha);
        put_vtx(&v[COMET + j * 2 + 1], Math_SinS(angle) * out, 0.5f, Math_CosS(angle) * out, (s32)(f * 64) << 5,
                32 << 5, 230, 255, 250, alpha);
    }
    put_flat_quad(&v[FLASH], 0.0f, 0.0f, radius * 0.9f, sweep, 64, 64, 220, 255, 250, sLook.flash);

    gEXMatrixGroupDecomposedVerts(gfx++, HOURGLASS_DIAL_TRANSFORM_ID, G_EX_PUSH, G_MTX_MODELVIEW, G_EX_EDIT_ALLOW);
    Matrix_Translate(sDial.x, sDial.y + 2.0f, sDial.z, MTXMODE_NEW);
    gSPMatrix(gfx++, MATRIX_FINALIZE(gfxCtx, "", 0), G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
    gfx = flat_setup(gfx);

    gfx = use_texture(gfx, TEX_RIPPLES, G_IM_SIZ_8b, 64, 64, 6, 6);
    gSPVertex(gfx++, &v[RIPPLES], 4, 0);
    gSP2Triangles(gfx++, 0, 1, 2, 0, 0, 2, 3, 0);

    gfx = use_texture(gfx, TEX_RING, G_IM_SIZ_8b, 64, 64, 6, 6);
    gSPVertex(gfx++, &v[RING], 4, 0);
    gSP2Triangles(gfx++, 0, 1, 2, 0, 0, 2, 3, 0);

    gfx = use_texture(gfx, TEX_TWINKLE, G_IM_SIZ_4b, 16, 16, 4, 4);
    for (s32 i = 0; i < DIAL_TICKS; i += 6) {
        gSPVertex(gfx++, &v[TICKS + i * 4], 24, 0);
        for (s32 k = 0; k < 24; k += 4) {
            gSP2Triangles(gfx++, k, k + 1, k + 2, 0, k, k + 2, k + 3, 0);
        }
    }

    gfx = use_texture(gfx, TEX_COMET, G_IM_SIZ_8b, 64, 32, 6, 5);
    gSPVertex(gfx++, &v[COMET], COMET_ROWS * 2, 0);
    for (s32 j = 0; j < COMET_ROWS - 1; j++) {
        s32 a = j * 2;
        gSP2Triangles(gfx++, a, a + 1, a + 3, 0, a, a + 3, a + 2, 0);
    }

    gfx = use_texture(gfx, TEX_FLASH, G_IM_SIZ_8b, 64, 64, 6, 6);
    gSPVertex(gfx++, &v[FLASH], 4, 0);
    gSP2Triangles(gfx++, 0, 1, 2, 0, 0, 2, 3, 0);

    gEXPopMatrixGroup(gfx++, G_MTX_MODELVIEW);
    return gfx;
}

// start of Player_Draw, hooked in tml.toml
void Tml_HourglassDraw(Actor* thisx, PlayState* play) {
    GraphicsContext* gfxCtx = play->state.gfxCtx;

    if ((thisx != &GET_PLAYER(play)->actor) || ((sPhase < CAST_TURN) && (sAfter == 0))) {
        return;
    }
    if ((sLook.road <= 0.0f) && (sLook.dial <= 0.0f) && (sLook.flash <= 0.0f)) {
        return;
    }

    // Link's matrix is current and his skeleton draws from it right after. These go in the overlay list, after the
    // world goes gray (VisMono is at its start), and depth test against the world as usual.
    Matrix_Push();
    OPEN_DISPS(gfxCtx, "", 0);
    if (sLook.road > 0.0f) {
        OVERLAY_DISP = draw_road(OVERLAY_DISP, gfxCtx);
        OVERLAY_DISP = draw_grains(OVERLAY_DISP, play, gfxCtx);
    }
    if ((sLook.dial > 0.0f) || (sLook.flash > 0.0f)) {
        OVERLAY_DISP = draw_dial(OVERLAY_DISP, gfxCtx);
    }
    CLOSE_DISPS(gfxCtx, "", 0);
    Matrix_Pop();
}

// Start of Player_PostLimbDrawGameplay, hooked in tml.toml: the hourglass in Link's left hand, tossed and flipped.
// The hand matrix is current and gets restored after.
void Tml_HourglassHand(PlayState* play, s32 limbIndex, Gfx** dList, Vec3s* rot, void* thisx) {
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    Player* player = (Player*)thisx;

    if ((limbIndex != PLAYER_LIMB_L_HAND) || !sHeld || (player != GET_PLAYER(play)) || LINK_IS_ADULT) {
        return;
    }

    f32 toss = TOSS_HEIGHT * sLook.toss;
    Vec3f at = { sCenter.x + sTossUp.x * toss, sCenter.y + sTossUp.y * toss, sCenter.z + sTossUp.z * toss };

    OPEN_DISPS(gfxCtx, "", 0);
    Matrix_Push();
    Matrix_Translate(at.x, at.y, at.z, MTXMODE_APPLY);
    Matrix_RotateAxis(sLook.turn * 3.14159265f, &sFlipAxis, MTXMODE_APPLY);
    Matrix_Translate(-sCenter.x, -sCenter.y, -sCenter.z, MTXMODE_APPLY);
    gSPMatrix(POLY_OPA_DISP++, MATRIX_FINALIZE(gfxCtx, "", 0), G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
    gSPDisplayList(POLY_OPA_DISP++, HOURGLASS_DL);
    Matrix_Pop();

    gSPMatrix(POLY_OPA_DISP++, MATRIX_FINALIZE(gfxCtx, "", 0), G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
    CLOSE_DISPS(gfxCtx, "", 0);
}
