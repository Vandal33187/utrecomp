#include "patches.h"
#include "final_boss.h"
#include "transform_ids.h"

#include "actor.h"
#include "animation.h"
#include "bgcheck.h"
#include "camera.h"
#include "collision_check.h"
#include "cutscene.h"
#include "effect.h"
#include "environment.h"
#include "gfx.h"
#include "input.h"
#include "gfx_setupdl.h"
#include "libc64/math64.h"
#include "libc64/qrand.h"
#include "object.h"
#include "play_state.h"
#include "player.h"
#include "rand.h"
#include "room.h"
#include "save.h"
#include "segmented_address.h"
#include "seqcmd.h"
#include "sequence.h"
#include "sfx.h"
#include "sfx_source.h"
#include "sys_math.h"
#include "sys_matrix.h"
#include "z_lib.h"

// TML's final boss, the Arborachnid (actor 0xBA in Barinade's slot, object_bv). The init hook in tml.toml hands the
// actor to this file, so none of TML's code for it runs.
//
// Same idea as TML: it turns to face Link and the weak spot is the knot on its back, so you rewind with the hourglass
// to come out behind it. Changes:
// - time stops for it while Link raises the hourglass, so it can't turn back before the rewind ends
// - after a rewind it loses track of Link and searches, longer after each rewind
// - the knot can always be hit like in TML, and a hit knocks it down
// - turning has weight, turn anims run at the turn speed, anims blend
// - intro is TML's scene cutscene with the same timing
// - own fight camera behind Link
// - at half health it eats the lantern fairies, then fires eye beams, leads its aim and spits webs three at a time
// - TML's death never worked (it tried to fade out, which the materials can't do). Now it burns, the legs break, it
//   bursts in a flash and the fairies fly out.

// one per limb except the root, 33
#define FIRE_POINTS 33

typedef struct BossActor {
    /* 0x000 */ Actor actor;
    // EffectSsEnFire's flames follow these (FireActorF)
    /* 0x14C */ Vec3f firePos[FIRE_POINTS];
} BossActor;

_Static_assert(sizeof(BossActor) <= 0x1154, "boss instance size");

typedef void (*BossFunc)(BossActor* this, PlayState* play);

// 34 limbs and the root's translation
#define LIMB_COUNT 35
#define LIMB_BODY 2
#define LIMB_TRUNK 3
#define LIMB_EYE_1 4
#define LIMB_EYE_2 5
#define LIMB_EYE_3 6
#define LIMB_LANTERN 7
#define LIMB_FACE 8
// eight legs of three limbs each, the foot last
#define LIMB_LEGS 11

#define SKEL_BOSS ((FlexSkeletonHeader*)0x06031D00)
#define ANIM_ABSORB ((AnimationHeader*)0x06018070)
#define ANIM_WALK_BACK ((AnimationHeader*)0x0601B5A4)
#define ANIM_WALK ((AnimationHeader*)0x060275D8)
#define ANIM_CLAP ((AnimationHeader*)0x060192D8)
#define ANIM_SPELL ((AnimationHeader*)0x0601A450)
#define ANIM_DAMAGED ((AnimationHeader*)0x06020D14)
#define ANIM_DEATH ((AnimationHeader*)0x06026484)
#define ANIM_IDLE ((AnimationHeader*)0x06028E5C)
#define ANIM_INTRO ((AnimationHeader*)0x0602DAE4)
#define ANIM_SWINGS ((AnimationHeader*)0x0602F2E8)
#define TEX_TITLE ((void*)0x06031D10)
#define DL_WEB ((Gfx*)0x06034200)
// object_vm, the Beamos, which the scene loads
#define OBJECT_VM 0x8B
#define TEX_BEAMOS_LASER 0x06003640
#define VTX_BEAMOS_LASER 0x06001D80
// gameplay_keep's gEffEnemyDeathFlameDL and its first frame; the Beamos burns this where its beam lands
#define DL_LASER_FLAME ((Gfx*)0x04031FE0)
#define TEX_LASER_FLAME 0x0402CFE0
#define LASER_FLAME_FRAME_SIZE 0x800

#define ACTOR_TML_FAIRY 0x01
#define FAIRY_KOKIRI 3
#define ACTOR_DOOR_WARP1 0x5D
// TML's warp sends only the adult kind from this scene to the ending, the child kind knows just the 3 child dungeons
#define WARP_DUNGEON_ADULT -1
// Barinade's sounds. TML only swapped voice samples in the banks, so vanilla's effect names still match.
#define SFX_CREAK 0x288E
#define SFX_SWING 0x39E0
#define SFX_CLAP 0x3952
#define SFX_SPIT 0x3994
#define SFX_SCREAM 0x398F
#define SFX_NOTICE 0x39E1
#define SFX_HURT 0x3956
#define SFX_ABSORB 0x390D
#define SFX_ABSORB_STRONG 0x381A
#define SFX_SATED 0x3813

// distance per walk cycle, as in TML
#define WALK_DIST 100.0f

// DAMAGED substates: falling, down, getting up
#define DOWN_FRAME 33.0f
#define DOWN_END 44.0f
#define GETUP_END 80.0f

#define HEALTH_PHASE_1 10
#define HEALTH_PHASE_2 12
// knot hits before it gets back up
#define DAMAGE_PER_FALL 3

#define WEB_MAX 6
#define CAGE_FAIRIES 4
#define FREED_FAIRIES 8

// the knot is mostly inside the body sphere and a hit only goes to the first sphere it touches, so the knot has to
// come first
enum {
    ELEM_KNOT,
    ELEM_BODY,
    ELEM_FACE,
    ELEM_FEET,
    ELEM_LEGS = ELEM_FEET + 8,
    ELEM_COUNT = ELEM_LEGS + 40,
};

// TML's spheres in limb space: limb, center, radius. With scale 10 the world radius is a tenth of these.
typedef struct SphereDef {
    u8 limb;
    s16 x, y, z, r;
} SphereDef;

static const SphereDef sSpheres[ELEM_COUNT] = {
    { 2, 0, 272, -756, 566 },
    { 2, 0, 555, -1, 929 },
    { 8, 0, -125, 244, 566 },
    // feet, the front four first
    { 13, 250, -118, 278, 400 },
    { 25, -259, -59, 288, 400 },
    { 16, 333, -102, 112, 402 },
    { 28, -343, -43, 122, 402 },
    { 19, 353, -54, -74, 403 },
    { 31, -363, 5, -64, 403 },
    { 22, 261, -63, -249, 401 },
    { 34, -270, -5, -238, 401 },
    // legs
    { 11, 191, -56, 171, 272 },
    { 11, 494, -48, 506, 272 },
    { 12, 8, -92, -18, 294 },
    { 12, 353, -69, 366, 294 },
    { 12, 651, -51, 699, 294 },
    { 14, 222, -40, 68, 273 },
    { 14, 657, -32, 191, 273 },
    { 15, -32, -76, -2, 296 },
    { 15, 465, -53, 139, 296 },
    { 15, 894, -35, 263, 296 },
    { 17, 225, 8, -103, 274 },
    { 17, 665, 16, -203, 274 },
    { 18, -26, -28, -22, 296 },
    { 18, 478, -5, -135, 296 },
    { 18, 914, 13, -231, 296 },
    { 20, 153, -2, -189, 273 },
    { 20, 482, 6, -498, 273 },
    { 21, -31, -38, -2, 295 },
    { 21, 346, -15, -355, 295 },
    { 21, 673, 3, -658, 295 },
    { 23, -201, 2, 181, 272 },
    { 23, -503, 10, 516, 272 },
    { 24, -17, -34, -8, 294 },
    { 24, -363, -11, 376, 294 },
    { 24, -660, 7, 709, 294 },
    { 26, -232, 18, 78, 273 },
    { 26, -666, 26, 201, 273 },
    { 27, 22, -18, 8, 296 },
    { 27, -475, 5, 150, 296 },
    { 27, -904, 23, 273, 296 },
    { 29, -235, 66, -93, 274 },
    { 29, -675, 74, -192, 274 },
    { 30, 17, 30, -12, 296 },
    { 30, -488, 53, -125, 296 },
    { 30, -923, 71, -221, 296 },
    { 32, -163, 56, -179, 273 },
    { 32, -492, 64, -488, 273 },
    { 33, 22, 20, 9, 295 },
    { 33, -356, 43, -344, 295 },
    { 33, -682, 61, -648, 295 },
};

// striking feet, one bit each from ELEM_FEET
#define FEET_FRONT 0x0F
#define FEET_LEFT 0x05
#define FEET_RIGHT 0x0A
#define FEET_ALL 0xFF

// Damage in 1/16 hearts. You can get here with 3 hearts, so legs and beam do a full heart and webs half, 3 big hits
// to die instead of 2.
#define DAMAGE_BIG 0x10
#define DAMAGE_SMALL 0x08

static ColliderJntSphElementInit sElementsInit[ELEM_COUNT];

static ColliderJntSphInit sBodyInit = {
    { COL_MATERIAL_WOOD, AT_TYPE_ENEMY, AC_ON | AC_TYPE_PLAYER, OC1_ON | OC1_TYPE_ALL, OC2_TYPE_1, COLSHAPE_JNTSPH },
    ELEM_COUNT,
    sElementsInit,
};

static ColliderCylinderInit sWebInit = {
    { COL_MATERIAL_NONE, AT_ON | AT_TYPE_ENEMY, AC_ON | AC_TYPE_PLAYER, OC1_NONE, OC2_NONE, COLSHAPE_CYLINDER },
    { ELEM_MATERIAL_UNK0,
      { 0xFFCFFFFF, HIT_SPECIAL_EFFECT_NONE, DAMAGE_SMALL },
      { 0xFFCFFFFF, HIT_BACKLASH_NONE, 0x00 },
      ATELEM_ON | ATELEM_SFX_NORMAL,
      ACELEM_ON,
      OCELEM_NONE },
    { 18, 30, -15, { 0, 0, 0 } },
};

// the Beamos's
static ColliderQuadInit sLaserInit = {
    { COL_MATERIAL_METAL, AT_ON | AT_TYPE_ENEMY, AC_NONE, OC1_NONE, OC2_NONE, COLSHAPE_QUAD },
    { ELEM_MATERIAL_UNK0,
      { 0xFFCFFFFF, HIT_SPECIAL_EFFECT_NONE, DAMAGE_BIG },
      { 0x00000000, HIT_BACKLASH_NONE, 0x00 },
      ATELEM_ON | ATELEM_SFX_NORMAL | ATELEM_UNK7,
      ACELEM_NONE,
      OCELEM_NONE },
    { { { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f } } },
};

// TML's rest rotation for the back eyes
static Vec3s sEyeRest[3] = {
    { 17 * 182, -47 * 182, 132 * 182 },
    { 4 * 182, -23 * 182, -2 * 182 },
    { 13 * 182, -64 * 182, -158 * 182 },
};
// pupil center in eye space (where the eye texture is centered)
static Vec3f sCornea[3] = {
    { 41.0f, -120.0f, 227.0f },
    { -117.0f, 11.0f, 268.0f },
    { 18.0f, 72.0f, 247.0f },
};

static Color_RGBA8 sGoldPrim = { 255, 244, 170, 255 };
static Color_RGBA8 sGoldEnv = { 255, 170, 0, 0 };
// eye and beam color
static Color_RGBA8 sSpoiltPrim = { 255, 225, 250, 255 };
static Color_RGBA8 sSpoiltEnv = { 200, 30, 190, 0 };
static Color_RGBA8 sAshPrim = { 70, 64, 58, 255 };
static Color_RGBA8 sAshEnv = { 30, 26, 22, 255 };
static Color_RGBA8 sWebPrim = { 230, 230, 220, 255 };
static Color_RGBA8 sWebEnv = { 150, 150, 140, 255 };

typedef struct Web {
    s16 life; // 0 when the slot's free
    s16 homing;
    s16 yaw;
    s16 pitch;
    s16 spin;
    u16 serial;
    f32 speed;
    Vec3f pos;
} Web;

typedef struct BossState {
    BossActor* boss;
    BossFunc action;
    s32 timer;
    s32 phase;
    // fight is on: takes hits, hourglass works on it, fight camera active
    s32 fighting;
    s32 frozen;
    u32 frames;

    SkelAnime skel;
    Vec3s jointTable[LIMB_COUNT];
    Vec3s morphTable[LIMB_COUNT];
    AnimationHeader* anim;
    s32 animDone;

    ColliderJntSph body;
    ColliderJntSphElement bodyElements[ELEM_COUNT];
    u32 strikeFeet;
    ColliderCylinder webColliders[WEB_MAX];
    Web webs[WEB_MAX];
    u16 webSerial;
    ColliderQuad laserCollider;

    s16 turnVel;
    s16 turnDir;
    s16 linkYawPrev;
    f32 linkOrbit; // Link's speed around it, binangs per frame
    s32 behindFrames;
    s32 attackTimer;
    s32 laserCooldown;
    s32 hitCooldown;
    s32 shake;
    s32 downTimer;
    s32 fallDamage;

    u32 arrivals;
    s32 rewinds;
    s32 lostFrames;
    s32 spotted;

    s32 lasering;
    Vec3f laserTarget;
    f32 laserWidth;
    u16 laserScroll;
    f32 eyeGlow;
    f32 golden;
    // per eye: look target, target rot, current rot, rot speed, pupil
    Vec3f eyeTarget[3];
    Vec3s eyeAim[3];
    Vec3s eyeRot[3];
    f32 eyeSpeed[3];
    Vec3f cornea[3];
    // eyes popping out on wake and springing back
    f32 eyePop;
    f32 eyePopVel;

    // positions from the last draw
    Vec3f limbPos[LIMB_COUNT];
    Vec3f mouthPos;
    Vec3f corePos;
    Vec3f knotPos;
    Vec3f cagePos;

    s16 subCamId;
    Vec3f camEye;
    Vec3f camAt;
    s16 camYaw;

    Actor* cage[CAGE_FAIRIES];
    Vec3f cageFrom[CAGE_FAIRIES];
    Actor* freed[FREED_FAIRIES];
    Vec3f freedPos[FREED_FAIRIES];
    f32 freedSpeed[FREED_FAIRIES];
    s16 freedYaw[FREED_FAIRIES];
    Vec3f burstPos;

    f32 charred;
    // burn amount, 0 to 1
    f32 burn;
    f32 lightUp;
    u8 gone[LIMB_COUNT];
    s32 hidden;
    s32 filling;
    void* introScript;
    // turn in place with the walk anim
    s32 stepping;
    f32 gait;
    // fairy eating: frame, fairies left, delay after the last
    s32 beat;
    s32 caged;
    s32 hold;
    // body drop as the legs break, and the max
    f32 sink;
    f32 sinkTo;
    f32 sinkVel;
    s32 landed;
    // lowest point of each foot and the body, last draw and the one before
    Vec3f footLow[8];
    Vec3f footWas[8];
    u8 footDown[8];
    f32 bodyWas;
    s32 bodyDown;
    s32 drawn;
    s32 contactsAt;
} BossState;

static BossState sB;

static struct {
    s32 on;
    // yaw from arena center through Link, and the stick offset from it
    s16 behind;
    s16 yaw;
    s16 pitch;
    s32 idle;
    f32 fov;
    Vec3f eye;
    Vec3f at;
    // smoothed Link and body positions so bobbing and sway don't shake the camera
    Vec3f link;
    Vec3f boss;
} sCam;

extern s32 sSceneInitLetterboxTimer;

static void Boss_Wait(BossActor* this, PlayState* play);
static void Boss_Intro(BossActor* this, PlayState* play);
static void Boss_Track(BossActor* this, PlayState* play);
static void Boss_Melee(BossActor* this, PlayState* play);
static void Boss_Spit(BossActor* this, PlayState* play);
static void Boss_Laser(BossActor* this, PlayState* play);
static void Boss_Lost(BossActor* this, PlayState* play);
static void Boss_Down(BossActor* this, PlayState* play);
static void Boss_GetUp(BossActor* this, PlayState* play);
static void Boss_Sweep(BossActor* this, PlayState* play);
static void sweep_start(BossActor* this);
static void contacts(BossActor* this, PlayState* play);
static void Boss_Absorb(BossActor* this, PlayState* play);
static void Boss_DeathBlow(BossActor* this, PlayState* play);
static void Boss_Death(BossActor* this, PlayState* play);

static f32 clampf(f32 x, f32 lo, f32 hi) {
    return (x < lo) ? lo : ((x > hi) ? hi : x);
}

static f32 ease(f32 t) {
    t = clampf(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static f32 lerpf(f32 a, f32 b, f32 t) {
    return a + (b - a) * t;
}

static Vec3f around(Vec3f* center, s16 yaw, f32 dist, f32 up) {
    Vec3f p;

    p.x = center->x + Math_SinS(yaw) * dist;
    p.y = center->y + up;
    p.z = center->z + Math_CosS(yaw) * dist;
    return p;
}

static Vec3f lerp3(Vec3f* a, Vec3f* b, f32 t) {
    Vec3f p;

    p.x = lerpf(a->x, b->x, t);
    p.y = lerpf(a->y, b->y, t);
    p.z = lerpf(a->z, b->z, t);
    return p;
}

static void glide(Vec3f* v, Vec3f* to, f32 frac) {
    v->x += (to->x - v->x) * frac;
    v->y += (to->y - v->y) * frac;
    v->z += (to->z - v->z) * frac;
}

static s32 abs_s(s16 v) {
    return (v < 0) ? -(s32)v : v;
}

static void set_action(BossFunc func) {
    sB.action = func;
    sB.timer = 0;
}

// end < 0 plays to the last frame
static void play_anim(AnimationHeader* anim, f32 speed, f32 start, f32 end, u8 mode, f32 morph) {
    if (end < 0.0f) {
        end = Animation_GetLastFrame(anim);
    }
    Animation_Change(&sB.skel, anim, speed, start, end, mode, morph);
    sB.anim = anim;
    sB.stepping = false;
    sB.animDone = false;
}

static s32 on_frame(f32 frame) {
    return Animation_OnFrame(&sB.skel, frame);
}

static s32 between(f32 from, f32 to) {
    return (sB.skel.curFrame >= from) && (sB.skel.curFrame < to);
}

static Vec3f* home_pos(void) {
    return &sB.boss->actor.home.pos;
}

static void kill_actor(Actor** actor) {
    if (*actor != NULL) {
        Actor_Kill(*actor);
        *actor = NULL;
    }
}

static void clear_webs(void) {
    s32 i;

    for (i = 0; i < WEB_MAX; i++) {
        sB.webs[i].life = 0;
    }
}

static void stop_attacks(void) {
    sB.strikeFeet = 0;
    sB.lasering = false;
    sB.laserWidth = 0.0f;
}

static void place_link(PlayState* play, Vec3f* pos, s16 yaw) {
    Player* player = GET_PLAYER(play);

    player->actor.world.pos = *pos;
    player->actor.prevPos = *pos;
    player->actor.shape.rot.y = yaw;
    player->actor.world.rot.y = yaw;
    player->yaw = yaw;
    player->speedXZ = 0.0f;
    player->actor.speed = 0.0f;
    player->actor.velocity.x = player->actor.velocity.y = player->actor.velocity.z = 0.0f;
}

// The thorn ring is two-sided so it shows from outside before Link drops in. During the fight the camera can be
// outside it, so it's drawn with backface culling then. Room geometry mode for it (fog), and the same plus culling.
#define THORN_SET_MODE 0x489C
#define THORN_TWO_SIDED 0x00010000
#define THORN_ONE_SIDED 0x00010400

__attribute__((noinline)) static void thorns_one_sided(PlayState* play, s32 on) {
    u32* mode;

    if (play->roomCtx.curRoom.segment == NULL) {
        return;
    }
    mode = (u32*)((u8*)play->roomCtx.curRoom.segment + THORN_SET_MODE);
    if ((*mode == THORN_TWO_SIDED) || (*mode == THORN_ONE_SIDED)) {
        *mode = on ? THORN_ONE_SIDED : THORN_TWO_SIDED;
    }
}

// Cutscene helpers: freeze Link, own camera

static void cs_start(BossActor* this, PlayState* play) {
    Camera* mainCam = Play_GetCamera(play, CAM_ID_MAIN);
    s32 letterboxTimer = sSceneInitLetterboxTimer;

    sB.fighting = false;
    sCam.on = false;
    Cutscene_StartManual(play, &play->csCtx);
    Player_SetCsActionWithHaltedActors(play, &this->actor, PLAYER_CSACTION_1);
    sB.subCamId = Play_CreateSubCamera(play);
    sSceneInitLetterboxTimer = letterboxTimer;
    sB.camEye = mainCam->eye;
    sB.camAt = mainCam->at;
    if (sB.subCamId == CAM_ID_NONE) {
        return;
    }
    Play_ChangeCameraStatus(play, CAM_ID_MAIN, CAM_STAT_WAIT);
    Play_ChangeCameraStatus(play, sB.subCamId, CAM_STAT_ACTIVE);
    Play_SetCameraFov(play, sB.subCamId, 60.0f);
    Play_SetCameraAtEye(play, sB.subCamId, &sB.camAt, &sB.camEye);
}

static void cs_camera(PlayState* play) {
    if (sB.subCamId != CAM_ID_NONE) {
        Play_SetCameraAtEye(play, sB.subCamId, &sB.camAt, &sB.camEye);
    }
}

// main camera starts from the cutscene's last shot
static void cs_end(BossActor* this, PlayState* play) {
    Camera* mainCam = Play_GetCamera(play, CAM_ID_MAIN);

    if (sB.subCamId != CAM_ID_NONE) {
        mainCam->eye = sB.camEye;
        mainCam->eyeNext = sB.camEye;
        mainCam->at = sB.camAt;
        Play_ReturnToMainCam(play, sB.subCamId, 0);
        sB.subCamId = CAM_ID_NONE;
    }
    Cutscene_StopManual(play, &play->csCtx);
    Player_SetCsActionWithHaltedActors(play, &this->actor, PLAYER_CSACTION_7);
    sCam.on = false;
}

// Turning

// Turn speed over the walk cycle so the body turns between footfalls and barely moves while a foot lands. Averages
// 1 over a stride. Feet land on frames 1, 7 and 12 of 24.
static f32 gait(void) {
    static const f32 sPlants[] = { 1.0f, 7.0f, 12.0f, 25.0f };
    f32 frame = sB.skel.curFrame;
    f32 s;
    s32 i;

    if (!sB.stepping || (sB.anim != ANIM_WALK)) {
        return 1.0f;
    }
    if (frame < sPlants[0]) {
        frame += 24.0f;
    }
    for (i = 0; i < 2; i++) {
        if (frame < sPlants[i + 1]) {
            break;
        }
    }
    s = Math_SinS((s16)((frame - sPlants[i]) / (sPlants[i + 1] - sPlants[i]) * 0x8000));
    return 0.2f + 1.6f * s * s;
}

static void turn_by_gait(BossActor* this) {
    sB.gait = gait();
    this->actor.shape.rot.y += (s16)(sB.turnVel * sB.gait);
}

static void turn_toward(BossActor* this, s16 target, s16 maxVel, s16 accel) {
    s16 diff = target - this->actor.shape.rot.y;
    s32 want = CLAMP(diff / 4, -maxVel, maxVel);

    Math_StepToS(&sB.turnVel, want, accel);
    turn_by_gait(this);
    if (sB.turnVel > 0x20) {
        sB.turnDir = 1;
    } else if (sB.turnVel < -0x20) {
        sB.turnDir = -1;
    }
}

static void spin(BossActor* this, s16 vel, s16 accel) {
    Math_StepToS(&sB.turnVel, vel, accel);
    turn_by_gait(this);
}

// Fairy squeal and gulp. The first one stops the inhale and each cuts off the last, so all of them play on the
// enemy bank's 1-2 channels.
__attribute__((noinline)) static void gulp_sound(Actor* actor, f32 pitch) {
    static Vec3f sPos;
    static f32 sPitch;

    Audio_StopSfxByPosAndId(&actor->projectedPos, SFX_ABSORB);
    Audio_StopSfxByPosAndId(&sPos, SFX_ABSORB_STRONG);
    Audio_StopSfxByPosAndId(&sPos, NA_SE_EN_DODO_M_EAT);
    sPos = actor->projectedPos;
    sPitch = pitch;
    Audio_PlaySfxGeneral(SFX_ABSORB_STRONG, &sPos, 4, &sPitch, &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
    Audio_PlaySfxGeneral(NA_SE_EN_DODO_M_EAT, &sPos, 4, &sPitch, &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
}

// Each plays from its own pos copy. The same sound from the same pos is dropped while the last one plays, so back
// to back gulps would merge.
__attribute__((noinline)) static void play_pitched(Actor* actor, u16 sfx, f32 pitch) {
    static f32 sPitch[8];
    static Vec3f sPos[8];
    static s32 sNext;
    s32 slot = sNext++ & 7;

    sPitch[slot] = pitch;
    sPos[slot] = actor->projectedPos;
    Audio_PlaySfxGeneral(sfx, &sPos[slot], 4, &sPitch[slot], &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
}

// footsteps on TML's frames: taps for the legs, a thud for the front feet
static void steps(BossActor* this) {
    s32 heavy;
    s32 step;

    if (sB.anim == ANIM_WALK) {
        heavy = on_frame(1.0f) || on_frame(12.0f);
        step = heavy || on_frame(7.0f);
    } else if (sB.anim == ANIM_WALK_BACK) {
        heavy = on_frame(1.0f) || on_frame(13.0f);
        step = heavy || on_frame(4.0f) || on_frame(16.0f);
    } else {
        return;
    }
    if (step) {
        play_pitched(&this->actor, NA_SE_EN_GOMA_WALK, 0.9f + Rand_CenteredFloat(0.2f));
    }
    if (heavy) {
        play_pitched(&this->actor, NA_SE_EN_DODO_K_WALK, 0.8f + Rand_CenteredFloat(0.1f));
    }
}

// Turning plays TML's walk at a speed matching the turn rate, idle otherwise. TML's turn anims waved the legs in
// the air and sank a front foot into the floor.
static void turn_anim(BossActor* this) {
    s32 speed = abs_s(sB.turnVel);
    s32 stepping = sB.stepping && (sB.anim == ANIM_WALK);

    if (speed > 0x60) {
        stepping = true;
    } else if (speed < 0x30) {
        stepping = false;
    }
    if (stepping && !(sB.stepping && (sB.anim == ANIM_WALK))) {
        play_anim(ANIM_WALK, 1.0f, 0.0f, -1.0f, ANIMMODE_LOOP_INTERP, -8.0f);
    } else if (!stepping && (sB.anim != ANIM_IDLE)) {
        play_anim(ANIM_IDLE, 1.0f, 0.0f, -1.0f, ANIMMODE_LOOP_INTERP, -8.0f);
    }
    sB.stepping = stepping;
    if (stepping) {
        sB.skel.playSpeed = clampf(speed / 320.0f, 0.6f, 1.8f);
    }
}

static void drift_home(BossActor* this, f32 speed) {
    Actor* actor = &this->actor;
    f32 dist = Math_Vec3f_DistXZ(&actor->world.pos, &actor->home.pos);

    if (dist > 1.0f) {
        f32 step = MIN(dist, speed) / dist;

        actor->world.pos.x += (actor->home.pos.x - actor->world.pos.x) * step;
        actor->world.pos.z += (actor->home.pos.z - actor->world.pos.z) * step;
    }
}

// where Link is relative to it
static s16 link_angle(BossActor* this) {
    return this->actor.yawTowardsPlayer - this->actor.shape.rot.y;
}

static s32 link_behind(BossActor* this) {
    return abs_s(link_angle(this)) > 0x5000;
}

// Webs

static void web_pop(PlayState* play, Web* web) {
    Vec3f vel = { 0.0f, 1.0f, 0.0f };
    Vec3f accel = { 0.0f, 0.0f, 0.0f };
    s32 i;

    for (i = 0; i < 3; i++) {
        vel.x = Rand_CenteredFloat(3.0f);
        vel.z = Rand_CenteredFloat(3.0f);
        EffectSsDust_Spawn(play, 0, &web->pos, &vel, &accel, &sWebPrim, &sWebEnv, 60, 12, 12, 0);
    }
    web->life = 0;
}

static void web_spawn(Vec3f* from, Vec3f* to, f32 speed, s16 homing) {
    s32 i;

    for (i = 0; i < WEB_MAX; i++) {
        Web* web = &sB.webs[i];

        if (web->life == 0) {
            web->life = 50;
            web->homing = homing;
            web->pos = *from;
            web->yaw = Math_Vec3f_Yaw(from, to);
            web->pitch = Math_Vec3f_Pitch(from, to);
            web->spin = Rand_ZeroOne() * 0xFFFF;
            web->speed = speed;
            web->serial = sB.webSerial++;
            return;
        }
    }
}

static void webs_update(BossActor* this, PlayState* play) {
    Player* player = GET_PLAYER(play);
    Vec3f chest = player->actor.world.pos;
    s32 i;

    chest.y += 25.0f;
    for (i = 0; i < WEB_MAX; i++) {
        Web* web = &sB.webs[i];
        ColliderCylinder* cyl = &sB.webColliders[i];
        f32 flat;

        if (web->life <= 0) {
            continue;
        }
        if (cyl->base.atFlags & AT_BOUNCED) {
            Actor_PlaySfx(&this->actor, NA_SE_IT_SHIELD_REFLECT_SW);
        }
        if (cyl->base.acFlags & AC_HIT) {
            SfxSource_PlaySfxAtFixedWorldPos(play, &web->pos, 20, NA_SE_EV_WEB_BROKEN);
        }
        if ((cyl->base.atFlags & (AT_HIT | AT_BOUNCED)) || (cyl->base.acFlags & AC_HIT)) {
            cyl->base.atFlags &= ~(AT_HIT | AT_BOUNCED);
            cyl->base.acFlags &= ~AC_HIT;
            web_pop(play, web);
            continue;
        }
        web->life--;
        web->spin += 0x1400;
        if (web->homing > 0) {
            web->homing--;
            Math_SmoothStepToS(&web->yaw, Math_Vec3f_Yaw(&web->pos, &chest), 4, 0xA0, 0x10);
            Math_SmoothStepToS(&web->pitch, Math_Vec3f_Pitch(&web->pos, &chest), 4, 0x80, 0x10);
        }
        flat = Math_CosS(web->pitch) * web->speed;
        web->pos.x += Math_SinS(web->yaw) * flat;
        web->pos.y -= Math_SinS(web->pitch) * web->speed;
        web->pos.z += Math_CosS(web->yaw) * flat;
        if ((web->life == 0) || (web->pos.y < home_pos()->y + 4.0f) ||
            (Math_Vec3f_DistXZ(&web->pos, home_pos()) > 620.0f)) {
            web_pop(play, web);
            continue;
        }
        cyl->dim.pos.x = web->pos.x;
        cyl->dim.pos.y = web->pos.y;
        cyl->dim.pos.z = web->pos.z;
        CollisionCheck_SetAT(play, &play->colChkCtx, &cyl->base);
        CollisionCheck_SetAC(play, &play->colChkCtx, &cyl->base);
    }
}

// Fairies

static void cage_update(void) {
    s32 i;

    for (i = 0; i < CAGE_FAIRIES; i++) {
        Actor* fairy = sB.cage[i];
        s16 angle;

        if (fairy == NULL) {
            continue;
        }
        angle = i * 0x4000 + sB.frames * 0x380;
        fairy->world.pos = around(&sB.cagePos, angle, 22.0f, Math_SinS(sB.frames * 0x900 + i * 0x2400) * 8.0f);
    }
}

static void freed_spawn(BossActor* this, PlayState* play) {
    s32 i;

    sB.burstPos = sB.corePos;
    for (i = 0; i < FREED_FAIRIES; i++) {
        sB.freed[i] = Actor_SpawnAsChild(&play->actorCtx, &this->actor, play, ACTOR_TML_FAIRY, sB.burstPos.x,
                                         sB.burstPos.y, sB.burstPos.z, 0, 0, 0, FAIRY_KOKIRI);
        sB.freedPos[i] = sB.burstPos;
        sB.freedSpeed[i] = 2.0f;
    }
}

// swirl up together, then scatter one at a time
static s32 freed_update(BossActor* this, PlayState* play, s32 t) {
    static Vec3f sTrailVel = { 0.0f, 0.4f, 0.0f };
    static Vec3f sTrailAccel = { 0.0f, -0.02f, 0.0f };
    s32 left = 0;
    s32 i;

    for (i = 0; i < FREED_FAIRIES; i++) {
        Actor* fairy = sB.freed[i];
        Vec3f* pos = &sB.freedPos[i];
        s32 flee = 54 + i * 4;
        s16 angle = i * 0x2000 + t * (0x500 + i * 0x30);

        if (fairy == NULL) {
            continue;
        }
        left++;
        if (t < flee) {
            f32 k = ease(t / 54.0f);

            *pos = around(&sB.burstPos, angle, 25.0f + 100.0f * k,
                          20.0f + 170.0f * k + Math_SinS(t * 0x1000 + i * 0x3000) * 10.0f);
            sB.freedYaw[i] = angle;
        } else {
            if (t == flee) {
                Actor_PlaySfx(fairy, NA_SE_EV_FAIRY_DASH);
            }
            sB.freedSpeed[i] = MIN(sB.freedSpeed[i] + 0.9f, 22.0f);
            pos->x += Math_SinS(sB.freedYaw[i]) * sB.freedSpeed[i];
            pos->y += sB.freedSpeed[i] * 0.6f + 1.0f;
            pos->z += Math_CosS(sB.freedYaw[i]) * sB.freedSpeed[i];
        }
        fairy->world.pos = *pos;
        Actor_PlaySfx(fairy, NA_SE_EV_FIATY_HEAL - SFX_FLAG);
        if ((t % 2) == (i % 2)) {
            EffectSsKiraKira_SpawnSmall(play, pos, &sTrailVel, &sTrailAccel, &sGoldPrim, &sGoldEnv);
        }
        if ((Math_Vec3f_DistXZ(pos, &sB.burstPos) > 1100.0f) || (pos->y > sB.burstPos.y + 1000.0f)) {
            kill_actor(&sB.freed[i]);
        }
    }
    return left;
}

// Effects

static void motes(PlayState* play, Vec3f* at, f32 spread, Color_RGBA8* prim, Color_RGBA8* env) {
    Vec3f pos;
    Vec3f vel;
    Vec3f accel = { 0.0f, 0.05f, 0.0f };

    pos.x = at->x + Rand_CenteredFloat(spread);
    pos.y = at->y + Rand_CenteredFloat(spread);
    pos.z = at->z + Rand_CenteredFloat(spread);
    vel.x = Rand_CenteredFloat(1.5f);
    vel.y = 0.6f + Rand_ZeroOne();
    vel.z = Rand_CenteredFloat(1.5f);
    EffectSsKiraKira_SpawnSmall(play, &pos, &vel, &accel, prim, env);
}

static void ash(PlayState* play, Vec3f* at, s32 count, s16 scale) {
    Vec3f vel;
    Vec3f accel = { 0.0f, 0.1f, 0.0f };
    s32 i;

    for (i = 0; i < count; i++) {
        vel.x = Rand_CenteredFloat(4.0f);
        vel.y = 1.0f + Rand_ZeroOne() * 2.0f;
        vel.z = Rand_CenteredFloat(4.0f);
        EffectSsDust_Spawn(play, 0, at, &vel, &accel, &sAshPrim, &sAshEnv, scale, 20, 20, 0);
    }
}

// heavy floor hit, sound and rumble. Dirt spawns where the feet or body actually touch the floor.
static void thud(BossActor* this, PlayState* play) {
    Actor_RequestQuakeAndRumble(&this->actor, play, 2, 6);
    Actor_PlaySfx(&this->actor, NA_SE_EN_GOLON_LAND_BIG);
}

// ring of dirt where something landed, bigger for harder hits
__attribute__((noinline)) static void dirt(BossActor* this, PlayState* play, Vec3f* at, f32 fall, s32 body) {
    f32 hard = clampf(fall / 8.0f, 0.0f, 1.0f);

    if (body) {
        Actor_SpawnFloorDustRing(play, &this->actor, at, 16.0f + 14.0f * hard, 5, 5.0f, (s16)(200 + 160 * hard), 15,
                                 true);
    } else {
        Actor_SpawnFloorDustRing(play, &this->actor, at, 6.0f + 8.0f * hard, 3, 3.0f, (s16)(90 + 130 * hard), 12, true);
    }
}

// dust behind a dragging foot
__attribute__((noinline)) static void kick(BossActor* this, PlayState* play, Vec3f* now, Vec3f* was) {
    Vec3f pos = { now->x, this->actor.floorHeight, now->z };
    Vec3f vel = { (now->x - was->x) * 0.2f, 0.8f, (now->z - was->z) * 0.2f };
    Vec3f accel = { 0.0f, 0.2f, 0.0f };

    func_800286CC(play, &pos, &vel, &accel, 110, 12);
}

// spark burst
static void sparks(PlayState* play, Vec3f* at, s32 count, f32 speed, Color_RGBA8* prim, Color_RGBA8* env) {
    Vec3f vel;
    Vec3f accel = { 0.0f, -0.15f, 0.0f };
    s32 i;

    for (i = 0; i < count; i++) {
        vel.x = Rand_CenteredFloat(speed);
        vel.y = Rand_ZeroOne() * speed * 0.6f;
        vel.z = Rand_CenteredFloat(speed);
        EffectSsKiraKira_SpawnDispersed(play, at, &vel, &accel, prim, env, 3000, 20);
    }
}

static void screen_fill(PlayState* play, s32 r, s32 g, s32 b, f32 alpha) {
    if (alpha <= 0.0f) {
        if (sB.filling) {
            play->envCtx.fillScreen = false;
            sB.filling = false;
        }
        return;
    }
    play->envCtx.fillScreen = true;
    play->envCtx.screenFillColor[0] = r;
    play->envCtx.screenFillColor[1] = g;
    play->envCtx.screenFillColor[2] = b;
    play->envCtx.screenFillColor[3] = 255.0f * clampf(alpha, 0.0f, 1.0f);
    sB.filling = true;
}

// Fight start and end

__attribute__((noinline)) static void fight_begin(BossActor* this) {
    sB.fighting = true;
    this->actor.flags |= ACTOR_FLAG_ATTENTION_ENABLED;
    set_action(Boss_Track);
    sB.attackTimer = 30;
    play_anim(ANIM_IDLE, 1.0f, 0.0f, -1.0f, ANIMMODE_LOOP_INTERP, -8.0f);
}

static void track_start(BossActor* this, s32 wait) {
    set_action(Boss_Track);
    sB.strikeFeet = 0;
    sB.attackTimer = wait;
}

static s32 next_attack_wait(void) {
    if (sB.phase == 1) {
        return 26 + (s32)(Rand_ZeroOne() * 18.0f);
    }
    return 16 + (s32)(Rand_ZeroOne() * 14.0f);
}

static void lost_start(BossActor* this, PlayState* play) {
    s32 length = ((sB.phase == 1) ? 90 : 75) + sB.rewinds * 15;

    set_action(Boss_Lost);
    sB.lostFrames = MIN(length, 140);
    sB.rewinds++;
    sB.spotted = false;
    stop_attacks();
    Actor_PlaySfx(&this->actor, NA_SE_EN_GOMA_FAINT);
    if (sB.turnDir == 0) {
        sB.turnDir = 1;
    }
}

static void down_start(BossActor* this, PlayState* play) {
    set_action(Boss_Down);
    sB.downTimer = 55;
    sB.fallDamage = 0;
    stop_attacks();
    play_anim(ANIM_DAMAGED, 1.0f, 0.0f, DOWN_FRAME, ANIMMODE_ONCE_INTERP, -4.0f);
    Actor_PlaySfx(&this->actor, NA_SE_EN_GOMA_DAM1);
}

static void getup_start(BossActor* this) {
    set_action(Boss_GetUp);
    Actor_PlaySfx(&this->actor, SFX_CREAK);
    play_anim(ANIM_DAMAGED, 1.0f, DOWN_END, GETUP_END, ANIMMODE_ONCE_INTERP, -4.0f);
}

static void absorb_start(BossActor* this, PlayState* play) {
    s32 down = (sB.action == Boss_Down);
    s32 i;

    set_action(Boss_Absorb);
    stop_attacks();
    clear_webs();
    cs_start(this, play);
    sB.beat = 0;
    sB.hold = 0;
    sB.caged = 0;
    sB.camYaw = this->actor.shape.rot.y - 0x3000;
    // get up first if down
    if (down) {
        play_anim(ANIM_DAMAGED, 1.0f, DOWN_END, GETUP_END, ANIMMODE_ONCE_INTERP, -4.0f);
    } else {
        play_anim(ANIM_ABSORB, 1.0f, 0.0f, -1.0f, ANIMMODE_ONCE_INTERP, -6.0f);
    }
    for (i = 0; i < CAGE_FAIRIES; i++) {
        if (sB.cage[i] != NULL) {
            sB.cageFrom[i] = sB.cage[i]->world.pos;
            sB.caged++;
        }
    }
}

// killing blow: freeze in place, cutscene waits for Link's swing to finish
static void death_start(BossActor* this, PlayState* play) {
    Actor* actor = &this->actor;

    Enemy_StartFinishingBlow(play, actor);
    SEQCMD_STOP_SEQUENCE(SEQ_PLAYER_BGM_MAIN, 1);
    set_action(Boss_DeathBlow);
    stop_attacks();
    clear_webs();
    actor->flags &= ~ACTOR_FLAG_ATTENTION_ENABLED;
    sB.skel.playSpeed = 0.0f;
    sB.shake = 16;
    Actor_SetColorFilter(actor, COLORFILTER_COLORFLAG_RED, 255, COLORFILTER_BUFFLAG_OPA, 24);
}

static void death_cutscene(BossActor* this, PlayState* play) {
    Player* player = GET_PLAYER(play);
    Actor* actor = &this->actor;
    EffectBlure* trail = Effect_GetByIndex(player->meleeWeaponEffectIndex);
    f32 dist = Math_Vec3f_DistXZ(&player->actor.world.pos, &actor->home.pos);

    set_action(Boss_Death);
    // or the sword trail stretches to Link's new spot
    if (trail != NULL) {
        EffectBlure_AddSpace(trail);
    }
    cs_start(this, play);
    sB.camYaw = Math_Vec3f_Yaw(&actor->home.pos, &player->actor.world.pos) + 0x1800;
    // move Link out from under it, the warp spawns there
    if (dist < 260.0f) {
        s16 yaw = Math_Vec3f_Yaw(&actor->home.pos, &player->actor.world.pos);
        Vec3f pos = around(&actor->home.pos, yaw, 280.0f, 0.0f);

        place_link(play, &pos, yaw + 0x8000);
    }
    play_anim(ANIM_DEATH, 0.8f, 0.0f, -1.0f, ANIMMODE_ONCE_INTERP, -6.0f);
    sB.sink = sB.sinkTo = sB.sinkVel = 0.0f;
    sB.landed = false;
}

// Hits

static void hurt(BossActor* this, PlayState* play, s32 damage) {
    Actor* actor = &this->actor;

    sB.hitCooldown = 6;
    sB.shake = 8;
    Actor_SetColorFilter(actor, COLORFILTER_COLORFLAG_RED, 255, COLORFILTER_BUFFLAG_OPA, 12);
    Actor_PlaySfx(actor, SFX_HURT);
    actor->colChkInfo.health = (actor->colChkInfo.health > damage) ? (actor->colChkInfo.health - damage) : 0;

    if (actor->colChkInfo.health == 0) {
        if (sB.phase == 1) {
            absorb_start(this, play);
        } else {
            death_start(this, play);
        }
        return;
    }
    // Only knocked down when caught off guard (lost after a rewind, or already down). Hit while alert it takes the
    // damage and does a leg sweep, so just running behind it doesn't pay off.
    if (sB.action == Boss_Down) {
        sB.downTimer = MAX(sB.downTimer, 30);
    } else if (sB.action == Boss_Lost) {
        down_start(this, play);
    } else {
        sB.hitCooldown = 20;
        sweep_start(this);
        return;
    }
    // the knockdown hit counts too
    sB.fallDamage += damage;
}

static void flinch(BossActor* this, PlayState* play) {
    sB.hitCooldown = 10;
    sB.shake = 10;
    Actor_SetColorFilter(&this->actor, COLORFILTER_COLORFLAG_RED, 200, COLORFILTER_BUFFLAG_OPA, 8);
    Actor_PlaySfx(&this->actor, SFX_HURT);
    if ((sB.action == Boss_Melee) || (sB.action == Boss_Spit) || (sB.action == Boss_Laser)) {
        stop_attacks();
        track_start(this, 20);
    }
}

static s32 open_to_hits(void) {
    return (sB.action == Boss_Lost) || (sB.action == Boss_Down);
}

static s32 alert(void) {
    return (sB.action == Boss_Track) || (sB.action == Boss_Melee) || (sB.action == Boss_Spit) ||
           (sB.action == Boss_Laser) || (sB.action == Boss_Sweep);
}

static s32 dying(void) {
    return (sB.action == Boss_DeathBlow) || (sB.action == Boss_Death);
}

// knot is always hittable like in TML, the hourglass is how you get behind it
static s32 knot_open(void) {
    return (sB.action != Boss_GetUp) && (sB.action != Boss_Absorb) && !dying();
}

static void take_hits(BossActor* this, PlayState* play) {
    ColliderJntSph* col = &sB.body;
    u32 knot = 0;
    u32 other = 0;
    s32 i;

    if (!(col->base.acFlags & AC_HIT)) {
        return;
    }
    col->base.acFlags &= ~AC_HIT;
    for (i = 0; i < col->count; i++) {
        ColliderElement* elem = &col->elements[i].base;
        u32 flags;

        if (!(elem->acElemFlags & ACELEM_HIT)) {
            continue;
        }
        elem->acElemFlags &= ~ACELEM_HIT;
        flags = (elem->acHitElem != NULL) ? elem->acHitElem->atDmgInfo.dmgFlags : 0;
        if (i == ELEM_KNOT) {
            knot |= flags;
        } else {
            other |= flags;
        }
    }
    if (sB.hitCooldown > 0) {
        return;
    }
    if ((knot != 0) && knot_open()) {
        s32 damage = 1;

        if (knot & DMG_SWORD) {
            damage = MAX(CollisionCheck_GetSwordDamage(knot), 1);
        } else if (knot & DMG_EXPLOSIVE) {
            damage = 2;
        }
        hurt(this, play, damage);
    } else if ((knot | other) & DMG_EXPLOSIVE) {
        flinch(this, play);
    }
}

// Link came out of a rewind
static void on_rewind(BossActor* this, PlayState* play) {
    if (alert() || (sB.action == Boss_Lost)) {
        lost_start(this, play);
    }
}

// frozen while Link uses the hourglass
static void freeze(BossActor* this, PlayState* play) {
    if (!sB.frozen) {
        sB.frozen = true;
        if (sB.lasering) {
            sB.laserCooldown = 60;
        }
        stop_attacks();
        if ((sB.action == Boss_Melee) || (sB.action == Boss_Spit) || (sB.action == Boss_Laser)) {
            track_start(this, 20);
        }
    }
}

// The fight

static void sweep_start(BossActor* this) {
    set_action(Boss_Sweep);
    stop_attacks();
    Actor_PlaySfx(&this->actor, NA_SE_EN_GOMA_CRY1);
    sB.turnDir = (link_angle(this) > 0) ? 1 : -1;
    play_anim(ANIM_SWINGS, 1.3f, 0.0f, -1.0f, ANIMMODE_LOOP_INTERP, -4.0f);
}

static void melee_strike(void) {
    play_anim((sB.phase == 1) ? ANIM_CLAP : ANIM_SWINGS, 1.0f, 0.0f, -1.0f, ANIMMODE_ONCE_INTERP, -4.0f);
}

static void choose_attack(BossActor* this, PlayState* play) {
    f32 dist = this->actor.xzDistToPlayer;
    s32 front = abs_s(link_angle(this)) < 0x2000;

    // running behind it gets you swept, use the hourglass
    if ((sB.behindFrames > 25) && (dist < 230.0f)) {
        sweep_start(this);
    } else if (front && (dist < 230.0f)) {
        set_action(Boss_Melee);
        Actor_PlaySfx(&this->actor, SFX_NOTICE);
        if ((dist > 160.0f) && (Math_Vec3f_DistXZ(&this->actor.world.pos, &this->actor.home.pos) < 40.0f)) {
            play_anim(ANIM_WALK, 1.0f, 0.0f, -1.0f, ANIMMODE_ONCE_INTERP, -4.0f);
        } else {
            melee_strike();
        }
    } else if ((sB.phase == 2) && (sB.laserCooldown == 0) &&
               ((sB.behindFrames > 12) || ((dist > 320.0f) && (Rand_ZeroOne() < 0.5f)))) {
        set_action(Boss_Laser);
        Actor_PlaySfx(&this->actor, SFX_NOTICE);
    } else if (front && (dist > 200.0f)) {
        set_action(Boss_Spit);
        play_anim(ANIM_SPELL, 1.0f, 0.0f, -1.0f, ANIMMODE_ONCE_INTERP, -4.0f);
        Actor_PlaySfx(&this->actor, SFX_NOTICE);
    } else {
        sB.attackTimer = 8;
    }
}

static void Boss_Track(BossActor* this, PlayState* play) {
    s16 target = this->actor.yawTowardsPlayer;
    s16 maxVel = (sB.phase == 1) ? 0x180 : 0x240;
    s16 accel = (sB.phase == 1) ? 0x30 : 0x48;

    // lead the target
    if (sB.phase == 2) {
        target += (s16)clampf(sB.linkOrbit * 7.0f, -0x1400, 0x1400);
    }
    // can't face him right underneath, so stop
    if (this->actor.xzDistToPlayer < 90.0f) {
        target = this->actor.shape.rot.y;
    } else if (this->actor.xzDistToPlayer < 260.0f) {
        maxVel *= 2;
    }
    // walk back to center if pushed off
    if (Math_Vec3f_DistXZ(&this->actor.world.pos, &this->actor.home.pos) > 25.0f) {
        set_action(Boss_Melee);
        play_anim(ANIM_WALK_BACK, 1.0f, 0.0f, -1.0f, ANIMMODE_ONCE_INTERP, -6.0f);
        return;
    }
    turn_toward(this, target, maxVel, accel);
    turn_anim(this);
    drift_home(this, 1.5f);

    if (sB.attackTimer > 0) {
        sB.attackTimer--;
    } else {
        choose_attack(this, play);
    }
}

static void Boss_Melee(BossActor* this, PlayState* play) {
    Actor* actor = &this->actor;

    if (sB.anim == ANIM_WALK) {
        f32 speed = WALK_DIST / Animation_GetLastFrame(ANIM_WALK);

        turn_toward(this, actor->yawTowardsPlayer, 0xC0, 0x30);
        actor->world.pos.x += Math_SinS(actor->shape.rot.y) * speed;
        actor->world.pos.z += Math_CosS(actor->shape.rot.y) * speed;
        if (sB.animDone || (actor->xzDistToPlayer < 140.0f)) {
            melee_strike();
        }
        return;
    }
    if (sB.anim == ANIM_WALK_BACK) {
        f32 speed = WALK_DIST / Animation_GetLastFrame(ANIM_WALK_BACK);

        turn_toward(this, actor->yawTowardsPlayer, 0x80, 0x20);
        drift_home(this, speed);
        if (sB.animDone || (Math_Vec3f_DistXZ(&actor->world.pos, &actor->home.pos) < 2.0f)) {
            track_start(this, next_attack_wait());
        }
        return;
    }

    if (sB.skel.curFrame < 8.0f) {
        turn_toward(this, actor->yawTowardsPlayer, 0x100, 0x40);
    } else {
        spin(this, 0, 0x40);
    }

    if (sB.anim == ANIM_CLAP) {
        if (between(10.0f, 16.0f)) {
            sB.strikeFeet = FEET_FRONT;
        }
        if (on_frame(4.0f)) {
            Actor_PlaySfx(actor, SFX_SWING);
        }
        if (on_frame(14.0f)) {
            Actor_PlaySfx(actor, SFX_CLAP);
            thud(this, play);
        }
    } else {
        if (between(4.0f, 9.0f)) {
            sB.strikeFeet = FEET_LEFT;
        }
        if (between(12.0f, 17.0f)) {
            sB.strikeFeet = FEET_RIGHT;
        }
        if (on_frame(5.0f) || on_frame(14.0f)) {
            Actor_PlaySfx(actor, SFX_SWING);
        }
    }
    if (sB.animDone) {
        // walk back to center
        if (Math_Vec3f_DistXZ(&actor->world.pos, &actor->home.pos) > 20.0f) {
            play_anim(ANIM_WALK_BACK, 1.0f, 0.0f, -1.0f, ANIMMODE_ONCE_INTERP, -4.0f);
        } else {
            track_start(this, next_attack_wait());
        }
    }
}

static void Boss_Spit(BossActor* this, PlayState* play) {
    Player* player = GET_PLAYER(play);
    Actor* actor = &this->actor;

    turn_toward(this, actor->yawTowardsPlayer, 0x100, 0x40);
    if (on_frame(8.0f)) {
        Actor_PlaySfx(actor, SFX_SPIT);
    }
    if (on_frame(10.0f)) {
        Vec3f* from = &sB.mouthPos;
        f32 lead = clampf(Math_Vec3f_DistXYZ(from, &player->actor.world.pos) / 13.0f, 0.0f, 20.0f) *
                   ((sB.phase == 1) ? 0.5f : 1.0f);
        Vec3f to = player->actor.world.pos;

        to.x += player->actor.velocity.x * lead;
        to.y += 25.0f;
        to.z += player->actor.velocity.z * lead;
        if (sB.phase == 1) {
            web_spawn(from, &to, 13.0f, 20);
        } else {
            f32 dist = Math_Vec3f_DistXZ(from, &to);
            s16 yaw = Math_Vec3f_Yaw(from, &to);
            Vec3f side;

            web_spawn(from, &to, 14.0f, 12);
            side = around(from, yaw + 0x0E00, dist, to.y - from->y);
            web_spawn(from, &side, 14.0f, 0);
            side = around(from, yaw - 0x0E00, dist, to.y - from->y);
            web_spawn(from, &side, 14.0f, 0);
        }
    }
    if (sB.animDone) {
        track_start(this, next_attack_wait());
    }
}

#define LASER_CHARGE 18
#define LASER_FIRE 40
#define LASER_FADE 8

static void Boss_Laser(BossActor* this, PlayState* play) {
    Player* player = GET_PLAYER(play);
    Actor* actor = &this->actor;
    s32 t = sB.timer++;

    turn_toward(this, actor->yawTowardsPlayer, 0xC0, 0x30);
    turn_anim(this);

    if (t == 0) {
        Actor_PlaySfx(actor, NA_SE_EN_BIMOS_AIM);
    }
    if (t < LASER_CHARGE) {
        if (t % 2 == 0) {
            motes(play, &sB.cornea[(t / 2) % 3], 10.0f, &sSpoiltPrim, &sSpoiltEnv);
        }
        return;
    }
    if (t == LASER_CHARGE) {
        // lands in front of him and goes after him
        s16 yaw = Math_Vec3f_Yaw(&player->actor.world.pos, &actor->world.pos);

        sB.laserTarget = around(&player->actor.world.pos, yaw, 140.0f, 0.0f);
        sB.laserTarget.y = actor->home.pos.y;
        sB.lasering = true;
    }
    if (t < LASER_CHARGE + LASER_FIRE) {
        Vec3f to = player->actor.world.pos;
        f32 dist;

        to.y = actor->home.pos.y;
        dist = Math_Vec3f_DistXZ(&sB.laserTarget, &to);
        if (dist > 1.0f) {
            f32 step = MIN(dist, 4.5f + dist * 0.06f);

            step = MIN(step, 9.0f) / dist;
            sB.laserTarget.x += (to.x - sB.laserTarget.x) * step;
            sB.laserTarget.z += (to.z - sB.laserTarget.z) * step;
        }
        Math_StepToF(&sB.laserWidth, 1.0f, 0.34f);
        Actor_PlaySfx(actor, NA_SE_EN_BIMOS_LAZER - SFX_FLAG);
        if (t % 6 == 0) {
            SfxSource_PlaySfxAtFixedWorldPos(play, &sB.laserTarget, 10, NA_SE_EN_BIMOS_LAZER_GND);
        }
        if (t % 2 == 0) {
            EffectSsDeadDs_SpawnStationary(play, &sB.laserTarget, 20, -1, 255, 20);
            func_80033480(play, &sB.laserTarget, 6.0f, 1, 120, 20, 1);
        } else {
            sparks(play, &sB.laserTarget, 1, 4.0f, &sSpoiltPrim, &sSpoiltEnv);
        }
        return;
    }
    Math_StepToF(&sB.laserWidth, 0.0f, 0.15f);
    if (t >= LASER_CHARGE + LASER_FIRE + LASER_FADE) {
        sB.lasering = false;
        sB.laserWidth = 0.0f;
        sB.laserCooldown = 110;
        track_start(this, next_attack_wait());
    }
}

static void laser_collider(PlayState* play) {
    Vec3f* eye = &sB.cornea[1];
    Vec3f* end = &sB.laserTarget;
    s16 yaw = Math_Vec3f_Yaw(eye, end);
    f32 sideX = Math_CosS(yaw) * 14.0f;
    f32 sideZ = -Math_SinS(yaw) * 14.0f;
    Vec3f a = { end->x + sideX, end->y, end->z + sideZ };
    Vec3f b = { end->x - sideX, end->y, end->z - sideZ };
    Vec3f c = { eye->x + sideX, eye->y, eye->z + sideZ };
    Vec3f d = { eye->x - sideX, eye->y, eye->z - sideZ };

    Collider_SetQuadVertices(&sB.laserCollider, &a, &b, &c, &d);
    CollisionCheck_SetAT(play, &play->colChkCtx, &sB.laserCollider.base);
}

// After a rewind it lost Link, search by turning slowly the way it was going
static void Boss_Lost(BossActor* this, PlayState* play) {
    Actor* actor = &this->actor;
    s32 t = sB.timer++;

    if (sB.spotted) {
        turn_toward(this, actor->yawTowardsPlayer, 0x300, 0x60);
        turn_anim(this);
        if (t >= sB.spotted) {
            track_start(this, 6);
        }
        return;
    }
    spin(this, sB.turnDir * 0x70, 0x20);
    turn_anim(this);
    if (t % 40 == 20) {
        play_pitched(actor, SFX_CREAK, 0.85f + Rand_ZeroOne() * 0.3f);
    }
    if (t % 2 == 0) {
        motes(play, &sB.knotPos, 40.0f, &sGoldPrim, &sGoldEnv);
    }
    if ((t > 12) && (abs_s(link_angle(this)) < 0x1400) && (actor->xzDistToPlayer < 600.0f)) {
        Actor_PlaySfx(actor, SFX_NOTICE);
        sB.spotted = t + 8;
        return;
    }
    if (t >= sB.lostFrames) {
        track_start(this, 10);
    }
}

static void Boss_Down(BossActor* this, PlayState* play) {
    s32 t = sB.timer++;

    spin(this, 0, 0x40);
    if (t == 10) {
        Actor_RequestQuakeAndRumble(&this->actor, play, 2, 8);
        Actor_PlaySfx(&this->actor, NA_SE_EN_GOLON_LAND_BIG);
    }
    if (sB.animDone && (sB.anim == ANIM_DAMAGED)) {
        play_anim(ANIM_DAMAGED, 1.0f, DOWN_FRAME, DOWN_END, ANIMMODE_ONCE_INTERP, 0.0f);
    }
    if (t % 2 == 0) {
        motes(play, &sB.knotPos, 40.0f, &sGoldPrim, &sGoldEnv);
    }
    sB.downTimer--;
    if ((sB.downTimer <= 0) || (sB.fallDamage >= DAMAGE_PER_FALL)) {
        getup_start(this);
    }
}

static void Boss_GetUp(BossActor* this, PlayState* play) {
    if (sB.animDone) {
        sweep_start(this);
    }
}

// back up: one spin with legs out
static void Boss_Sweep(BossActor* this, PlayState* play) {
    s32 t = sB.timer++;

    if ((t >= 4) && (t < 20)) {
        spin(this, sB.turnDir * 0x1000, 0x400);
        sB.strikeFeet = FEET_ALL;
        // shake once at the start of the spin, feet kick up dirt
        if (t == 4) {
            thud(this, play);
        }
        if (t % 5 == 0) {
            Actor_PlaySfx(&this->actor, SFX_SWING);
        }
    } else {
        spin(this, 0, 0x300);
    }
    if (t >= 26) {
        track_start(this, 30);
    }
}

// Cutscenes

static void Boss_Wait(BossActor* this, PlayState* play) {
    Player* player = GET_PLAYER(play);

    // TML's intro. The scene cutscene controls the camera, Link, the music and the ending.
    if ((player->actor.world.pos.y < this->actor.home.pos.y + 11.0f) && (this->actor.xzDistToPlayer < 500.0f) &&
        (sB.introScript != NULL)) {
        play->csCtx.script = sB.introScript;
        gSaveContext.cutsceneTrigger = 1;
        set_action(Boss_Intro);
    }
}

// same timing as TML: wakes at 120, title card at 145
static void Boss_Intro(BossActor* this, PlayState* play) {
    Actor* actor = &this->actor;
    s32 t = sB.timer++;

    if (t == 120) {
        play_anim(ANIM_INTRO, 1.0f, 0.0f, -1.0f, ANIMMODE_ONCE_INTERP, 0.0f);
    }
    if (sB.anim == ANIM_INTRO) {
        if (on_frame(32.0f)) {
            Actor_PlaySfx(actor, SFX_CREAK);
        }
        // title card with the scream
        if (on_frame(64.0f)) {
            Actor_PlaySfx(actor, SFX_SCREAM);
            TitleCard_InitBossName(play, &play->actorCtx.titleCtx, SEGMENTED_TO_VIRTUAL(TEX_TITLE), 160, 180, 128, 40);
        }
        if (on_frame(102.0f)) {
            Actor_PlaySfx(actor, SFX_NOTICE);
        }
        if (sB.animDone) {
            play_anim(ANIM_IDLE, 1.0f, 0.0f, -1.0f, ANIMMODE_LOOP_INTERP, -8.0f);
        }
    }
    // title card goes when Link gets control back
    if ((t > 130) && (play->csCtx.state == CS_STATE_IDLE)) {
        TitleCard_Clear(play, &play->actorCtx.titleCtx);
        fight_begin(this);
    }
}

// back eyes light up: growl, roar, sparks from each eye
static void eyes_light(BossActor* this, PlayState* play) {
    Actor* actor = &this->actor;
    s32 i;

    sB.phase = 2;
    sB.shake = 14;
    Actor_PlaySfx(actor, SFX_SATED);
    Actor_RequestQuakeAndRumble(actor, play, 5, 20);
    for (i = 0; i < 3; i++) {
        sparks(play, &sB.cornea[i], 8, 7.0f, &sSpoiltPrim, &sSpoiltEnv);
        sparks(play, &sB.cornea[i], 4, 5.0f, &sGoldPrim, &sGoldEnv);
    }
}

// frame each fairy leaves the lantern, and frames to reach the mouth
#define ABSORB_LEAVE 10
#define ABSORB_GAP 12
#define ABSORB_FLIGHT 30
// delay between the last gulp and the eyes lighting
#define ABSORB_HOLD 14
#define ABSORB_EYES 55.0f

// At half health it walks to the center and eats the lantern fairies. They spiral in one at a time, speeding up,
// and get swallowed in front of its face where TML put them. The anim slows while they fly in, holds on the gulp
// until the last one, then a short pause before the eyes light.
static void Boss_Absorb(BossActor* this, PlayState* play) {
    Actor* actor = &this->actor;
    s32 t = sB.timer++;
    Vec3f eye;
    Vec3f at;
    Vec3f gulp;
    s32 i;

    drift_home(this, 4.0f);
    turn_toward(this, actor->yawTowardsPlayer, 0x100, 0x30);

    if ((sB.anim == ANIM_DAMAGED) && sB.animDone) {
        play_anim(ANIM_ABSORB, 1.0f, 0.0f, -1.0f, ANIMMODE_ONCE_INTERP, -6.0f);
    }
    if (sB.anim == ANIM_ABSORB) {
        f32 frame = sB.skel.curFrame;
        s32 u = sB.beat++;

        gulp = around(&actor->world.pos, actor->shape.rot.y, 160.0f, 50.0f);
        for (i = 0; i < CAGE_FAIRIES; i++) {
            Actor* fairy = sB.cage[i];
            s32 leave = ABSORB_LEAVE + i * ABSORB_GAP;
            f32 k = (u - leave) / (f32)ABSORB_FLIGHT;
            Vec3f pos;
            s32 j;

            if (fairy == NULL) {
                continue;
            }
            if (u == leave) {
                Actor_PlaySfx(fairy, NA_SE_EV_FAIRY_DASH);
            }
            if (k <= 0.0f) {
                sB.cageFrom[i] = fairy->world.pos;
                continue;
            }
            if (k >= 1.0f) {
                for (j = 0; j < 8; j++) {
                    motes(play, &gulp, 40.0f, &sGoldPrim, &sGoldEnv);
                }
                kill_actor(&sB.cage[i]);
                sB.caged--;
                sB.shake = 6;
                gulp_sound(actor, 0.8f + i * 0.08f);
                if (sB.caged == 0) {
                    Actor_RequestQuakeAndRumble(actor, play, 2, 10);
                    sB.hold = ABSORB_HOLD;
                    sB.shake = 12;
                }
                continue;
            }
            pos = lerp3(&sB.cageFrom[i], &gulp, k * k);
            pos = around(&pos, i * 0x4000 + t * 0x1400, 40.0f * (1.0f - k), 0.0f);
            fairy->world.pos = pos;
            Actor_PlaySfx(fairy, NA_SE_EV_FIATY_HEAL - SFX_FLAG);
            motes(play, &pos, 8.0f, &sGoldPrim, &sGoldEnv);
        }
        if ((sB.caged > 0) && (frame >= 13.0f) && (t % 2 == 0)) {
            motes(play, &gulp, 30.0f, &sGoldPrim, &sGoldEnv);
        }

        if (sB.caged > 0) {
            sB.skel.playSpeed = (frame < 12.0f) ? 1.0f : ((frame < 46.0f) ? 0.5f : 0.0f);
        } else if (sB.hold > 0) {
            sB.hold--;
            sB.skel.playSpeed = 0.0f;
        } else {
            sB.skel.playSpeed = 1.0f;
        }

        // TML's sounds: inhale here, a squeal per fairy in gulp_sound
        if (on_frame(13.0f)) {
            Actor_PlaySfx(actor, SFX_ABSORB);
        }
        if (on_frame(ABSORB_EYES)) {
            eyes_light(this, play);
        }
        if (on_frame(ABSORB_EYES + 6.0f)) {
            Actor_PlaySfx(actor, SFX_SCREAM);
        }
        if (frame >= ABSORB_EYES) {
            Math_StepToF(&sB.eyeGlow, 1.0f, 0.1f);
            if (t % 2 == 0) {
                motes(play, &sB.cornea[(t / 2) % 3], 10.0f, &sSpoiltPrim, &sSpoiltEnv);
            }
        }
        if (sB.animDone) {
            sB.phase = 2;
            sB.eyeGlow = 1.0f;
            actor->colChkInfo.health = HEALTH_PHASE_2;
            sB.rewinds = 0;
            cs_end(this, play);
            fight_begin(this);
            sB.attackTimer = 20;
            return;
        }
    }

    if (sB.anim != ANIM_ABSORB) {
        eye = around(&actor->home.pos, sB.camYaw, 440.0f, 150.0f);
        at = sB.corePos;
        at.y += 40.0f;
        glide(&sB.camEye, &eye, 0.12f);
        glide(&sB.camAt, &at, 0.12f);
    } else if ((sB.caged > 0) || (sB.hold > ABSORB_HOLD - 6)) {
        Vec3f mouth = around(&actor->world.pos, actor->shape.rot.y, 160.0f, 50.0f);
        Vec3f mid = lerp3(&sB.cagePos, &mouth, 0.5f);

        // side of its face, far enough back to see the lantern and mouth
        eye = around(&actor->home.pos, actor->shape.rot.y - 0x2800, 420.0f, 70.0f);
        glide(&sB.camEye, &eye, 0.08f);
        glide(&sB.camAt, &mid, 0.08f);
    } else {
        // behind and above, on the back eyes
        eye = around(&actor->home.pos, actor->shape.rot.y + 0x9800, 380.0f, 190.0f);
        at = sB.limbPos[LIMB_EYE_2];
        glide(&sB.camEye, &eye, 0.1f);
        glide(&sB.camAt, &at, 0.1f);
    }
    cs_camera(play);
}

// killing blow: freeze and scream while Link's swing finishes, then start the cutscene
static void Boss_DeathBlow(BossActor* this, PlayState* play) {
    Player* player = GET_PLAYER(play);
    s32 t = sB.timer++;

    spin(this, 0, 0x80);
    sB.skel.playSpeed = 0.0f;
    sB.shake = MAX(sB.shake, 6);
    if (t == 6) {
        Actor_PlaySfx(&this->actor, SFX_SCREAM);
    }
    if ((t >= 12) && ((player->meleeWeaponState == 0) || (t >= 30))) {
        death_cutscene(this, play);
    }
}

// Death: rears up roaring as fire spreads from the wound, slams down, legs break one by one and the body drops.
// Fire goes out, short pause, then the core pulses faster and brighter and bursts, freeing the fairies.
#define DEATH_SLAM 90
#define DEATH_CRUMBLE 104
#define DEATH_LEG_GAP 11
#define DEATH_QUIET 196
#define DEATH_GLOW 222
#define DEATH_BURST 278

static void death_burning(BossActor* this, PlayState* play, s32 t) {
    static const u8 sRoars[3] = { 2, 38, 70 };
    static const f32 sRoarPitch[3] = { 1.0f, 0.92f, 0.84f };
    Actor* actor = &this->actor;
    s32 i;

    sB.charred = ease(t / 170.0f);
    if (t < DEATH_SLAM) {
        sB.shake = MAX(sB.shake, 5);
    }
    for (i = 0; i < 3; i++) {
        if (t == sRoars[i]) {
            play_pitched(actor, SFX_SCREAM, sRoarPitch[i]);
        }
    }
    if (t == 20) {
        Actor_PlaySfx(actor, SFX_HURT);
    }
    if (t == 55) {
        Actor_PlaySfx(actor, NA_SE_EN_GOMA_DAM2);
    }
    // Fire spreads over the body first, then the legs, then dies down. firePos is ordered body, trunk, eyes, lantern,
    // face, legs.
    sB.burn = (t < DEATH_QUIET - 20) ? ease(t / 30.0f) : clampf((DEATH_QUIET - t) / 20.0f, 0.0f, 1.0f);
    if ((t >= 4) && (t < DEATH_QUIET)) {
        s32 reach = 9 + (s32)((FIRE_POINTS - 9) * ease((t - 10) / 60.0f));
        s32 count = (sB.burn > 0.66f) ? 3 : ((sB.burn > 0.33f) ? 2 : 1);
        s32 n;

        for (n = 0; n < count; n++) {
            i = (s32)(Rand_ZeroOne() * (reach - 0.01f));
            if (!sB.gone[i + 2]) {
                EffectSsEnFire_SpawnVec3f(play, actor, &this->firePos[i], (s16)(150 + Rand_ZeroOne() * 110.0f), 0, 0,
                                          i);
            }
        }
    }
    if ((t >= 4) && (t < DEATH_QUIET)) {
        Actor_PlaySfx(actor, NA_SE_EV_BURNING - SFX_FLAG);
    }
    if (t == DEATH_QUIET) {
        Actor_PlaySfx(actor, NA_SE_EV_BURN_OUT);
    }
    // smoke while it's quiet
    if ((t >= DEATH_QUIET) && (t < DEATH_GLOW + 20) && (t % 5 == 0)) {
        ash(play, &sB.corePos, 1, 220);
    }
}

static void death_legs(BossActor* this, PlayState* play, s32 t) {
    static const u8 sOrder[8] = { 0, 5, 2, 7, 4, 1, 6, 3 };
    Actor* actor = &this->actor;
    s32 gone = 0;
    s32 i;

    if (t == DEATH_CRUMBLE) {
        // max drop before the body hits the floor
        sB.sinkTo = clampf(sB.corePos.y - actor->home.pos.y - 95.0f, 0.0f, 60.0f);
    }
    for (i = 0; i < 8; i++) {
        s32 at0 = DEATH_CRUMBLE + i * DEATH_LEG_GAP;
        s32 part;

        for (part = 0; part < 3; part++) {
            s32 limb = LIMB_LEGS + sOrder[i] * 3 + (2 - part);

            if ((t == at0 + part * 3) && !sB.gone[limb]) {
                sB.gone[limb] = true;
                ash(play, &sB.limbPos[limb], 4, 150);
                if (part == 0) {
                    play_pitched(actor, (i % 2) ? NA_SE_EV_WOODBOX_BREAK : NA_SE_EV_TREE_CUT,
                                 0.75f + Rand_ZeroOne() * 0.2f);
                    sB.shake = MAX(sB.shake, 4);
                }
            }
        }
        if (sB.gone[LIMB_LEGS + sOrder[i] * 3]) {
            gone++;
        }
    }
    // sags as legs break, drops when the last one goes, bang on landing
    if ((gone < 8) && (t >= DEATH_CRUMBLE)) {
        Math_SmoothStepToF(&sB.sink, sB.sinkTo * 0.3f * gone / 8.0f, 0.3f, 2.0f, 0.1f);
    } else if ((gone == 8) && !sB.landed) {
        sB.sinkVel += 1.2f;
        sB.sink += sB.sinkVel;
        if (sB.sink >= sB.sinkTo) {
            sB.sink = sB.sinkTo;
            sB.landed = true;
            if (sB.sinkVel > 4.0f) {
                thud(this, play);
                Actor_RequestQuakeAndRumble(actor, play, 5, 14);
            }
            ash(play, &sB.corePos, 10, 300);
        }
    }
}

// core pulses faster and brighter
static void death_glow(BossActor* this, PlayState* play, s32 t) {
    static const u8 sBeats[6] = { 0, 18, 32, 42, 49, 54 };
    s32 g = t - DEATH_GLOW;
    f32 beat = 0.0f;
    s32 i;

    if (g < 0) {
        return;
    }
    for (i = 0; i < 6; i++) {
        if (g >= sBeats[i]) {
            beat = MAX(beat, 1.0f - (g - sBeats[i]) / 8.0f);
        }
        if (g == sBeats[i]) {
            Actor_RequestQuakeAndRumble(&this->actor, play, 1, 4);
            sparks(play, &sB.corePos, 3 + i, 4.0f, &sGoldPrim, &sGoldEnv);
        }
    }
    sB.lightUp = clampf(ease(g / 56.0f) * 0.75f + beat * 0.35f, 0.0f, 1.0f);
    if (g == 0) {
        Actor_PlaySfx(&this->actor, NA_SE_EV_LIGHT_GATHER);
    }
    if (g == 30) {
        Actor_PlaySfx(&this->actor, NA_SE_EV_GOD_LIGHTBALL_2);
    }
    motes(play, &sB.corePos, 120.0f * sB.lightUp, &sGoldPrim, &sGoldEnv);
    if (g > 20) {
        motes(play, &sB.corePos, 120.0f * sB.lightUp, &sGoldPrim, &sGoldEnv);
    }
}

static void Boss_Death(BossActor* this, PlayState* play) {
    Actor* actor = &this->actor;
    Vec3f* home = &actor->home.pos;
    s32 t = sB.timer++;
    Vec3f eye;
    Vec3f at;

    if (t < DEATH_BURST) {
        death_burning(this, play, t);
        if (t == DEATH_SLAM) {
            sB.skel.playSpeed = 1.0f;
        }
        // the slam
        if ((sB.anim == ANIM_DEATH) && on_frame(78.0f)) {
            thud(this, play);
            Actor_RequestQuakeAndRumble(actor, play, 6, 16);
            Actor_PlaySfx(actor, SFX_CREAK);
        }
        death_legs(this, play, t);
        death_glow(this, play, t);
    }

    // swell and shake before the burst
    if ((t >= DEATH_BURST - 12) && (t < DEATH_BURST)) {
        f32 swell = ease((t - (DEATH_BURST - 12)) / 12.0f);

        Actor_SetScale(actor, 0.1f * (1.0f + 0.12f * swell));
        sB.shake = 8;
    }
    // white flash, light enough to still see the burst
    if ((t >= DEATH_BURST - 2) && (t < DEATH_BURST + 24)) {
        f32 alpha = (t < DEATH_BURST) ? 0.3f : 0.65f * (1.0f - (t - DEATH_BURST) / 24.0f);

        screen_fill(play, 255, 250, 225, alpha);
    } else {
        screen_fill(play, 0, 0, 0, 0.0f);
    }

    if (t == DEATH_BURST) {
        Vec3f zero = { 0.0f, 0.0f, 0.0f };
        Vec3f up = { 0.0f, 0.4f, 0.0f };

        sB.hidden = true;
        freed_spawn(this, play);
        EffectSsBomb2_SpawnLayered(play, &sB.corePos, &zero, &up, 300, 18);
        sparks(play, &sB.corePos, 30, 12.0f, &sGoldPrim, &sGoldEnv);
        ash(play, &sB.corePos, 16, 450);
        EffectSsHahen_SpawnBurst(play, &sB.corePos, 16.0f, 0, 12, 8, 20, -1, 10, NULL);
        EffectSsHahen_SpawnBurst(play, &sB.corePos, 10.0f, 0, 7, 5, 14, -1, 10, NULL);
        Actor_RequestQuakeAndRumble(actor, play, 6, 14);
        // bomb explosion from the item bank, the fairy sounds use up the env bank's channels here
        Actor_PlaySfx(actor, NA_SE_IT_BOMB_EXPLOSION);
        Actor_PlaySfx(actor, NA_SE_EV_GREAT_FAIRY_APPEAR);
    }
    if (t >= DEATH_BURST) {
        s32 left = freed_update(this, play, t - DEATH_BURST);

        if (t == DEATH_BURST + 80) {
            SEQCMD_PLAY_SEQUENCE(SEQ_PLAYER_BGM_MAIN, 0, 0, NA_BGM_NATURE_AMBIENCE);
        }
        if (t == DEATH_BURST + 112) {
            Actor_Spawn(&play->actorCtx, play, ACTOR_DOOR_WARP1, home->x, home->y, home->z, 0, 0, 0,
                        WARP_DUNGEON_ADULT);
        }
        if (t == DEATH_BURST + 142) {
            cs_end(this, play);
        }
        if ((t > DEATH_BURST + 142) && (left == 0)) {
            Actor_Kill(actor);
            return;
        }
    }

    if (t < DEATH_SLAM + 10) {
        // low angle on it rearing up
        sB.camYaw += 0x30;
        eye = around(home, sB.camYaw, 430.0f - t * 0.6f, 30.0f + t * 0.2f);
        at = sB.corePos;
        at.y += 20.0f;
    } else if (t < DEATH_QUIET) {
        // wider and higher for the legs breaking
        sB.camYaw += 0x40;
        eye = around(home, sB.camYaw, 470.0f, 150.0f);
        at = sB.corePos;
        at.y -= 10.0f;
    } else if (t < DEATH_BURST + 112) {
        // close on the core, then up after the fairies
        f32 k = ease((t - DEATH_QUIET) / (f32)(DEATH_BURST - DEATH_QUIET));
        f32 rise = (t < DEATH_BURST + 56) ? 0.0f : ease((t - DEATH_BURST - 56) / 50.0f);

        if (t < DEATH_BURST) {
            sB.camYaw += 0x18;
            at = sB.corePos;
            eye = around(home, sB.camYaw, lerpf(470.0f, 320.0f, k), lerpf(150.0f, 60.0f, k));
        } else {
            at = sB.burstPos;
            at.y += lerpf(110.0f, 520.0f, rise);
            eye = around(home, sB.camYaw, lerpf(320.0f, 440.0f, ease((t - DEATH_BURST) / 40.0f)), 40.0f);
        }
    } else {
        // the warp, and Link
        Player* player = GET_PLAYER(play);
        s16 yaw = Math_Vec3f_Yaw(home, &player->actor.world.pos);

        eye = around(home, yaw + 0x1C00, 380.0f, 130.0f);
        at = *home;
        at.y += 40.0f;
        if (t == DEATH_BURST + 112) {
            sB.camEye = eye;
            sB.camAt = at;
        }
    }
    if (t == 0) {
        sB.camEye = eye;
        sB.camAt = at;
    }
    glide(&sB.camEye, &eye, (t < DEATH_BURST) ? 0.1f : 0.06f);
    glide(&sB.camAt, &at, (t < DEATH_BURST) ? 0.12f : 0.07f);
    cs_camera(play);
}

// Every frame

// Eyes look toward Link in parallel instead of all converging on him, each wobbling a bit out of phase. Now and
// then one does a slow full roll and comes back. They lock on while charging the beam and follow the hit point while
// firing.
#define EYE_ROLL 0.1f
#define EYE_ROLL_WIDE 0.45f

// Wake up (TML's anim doesn't move the eyes). Asleep they look at the floor, roll slowly as it gets up, pop out
// and spin when the legs fling out (frames 59 and 68), and lock on Link at the scream (64).
#define WAKE_STIR 18.0f
#define WAKE_FLING 59.0f
#define WAKE_FLING_2 68.0f
#define WAKE_SCREAM 64.0f

static void eye_look(s32 i, Vec3f* dir, Vec3f* right, Vec3f* up, f32 across, f32 lift, f32 speed) {
    sB.eyeTarget[i].x = sB.cornea[i].x + (dir->x + right->x * across + up->x * lift) * 600.0f;
    sB.eyeTarget[i].y = sB.cornea[i].y + (dir->y + right->y * across + up->y * lift) * 600.0f;
    sB.eyeTarget[i].z = sB.cornea[i].z + (dir->z + right->z * across + up->z * lift) * 600.0f;
    sB.eyeSpeed[i] = speed;
}

__attribute__((noinline)) static void eyes_wake(Vec3f dir, Vec3f right, Vec3f up) {
    f32 frame = (sB.anim == ANIM_INTRO) ? sB.skel.curFrame : 0.0f;
    s32 i;

    if ((sB.anim == ANIM_INTRO) && (on_frame(WAKE_FLING) || on_frame(WAKE_FLING_2))) {
        sB.eyePopVel += 0.55f;
    }
    for (i = 0; i < 3; i++) {
        // eye's outward direction from the trunk
        Vec3f away = { sB.cornea[i].x - sB.limbPos[LIMB_TRUNK].x, 0.0f, sB.cornea[i].z - sB.limbPos[LIMB_TRUNK].z };
        Vec3f down = { 0.0f, -1.0f, 0.0f };
        f32 len = sqrtf(SQ(away.x) + SQ(away.z));

        if (len > 0.01f) {
            away.x /= len;
            away.z /= len;
        }
        if (frame < WAKE_STIR) {
            Vec3f hang = { away.x * 0.4f, -1.0f, away.z * 0.4f };

            eye_look(i, &hang, &right, &up, 0.0f, 0.0f, 0.08f);
        } else if (frame < WAKE_FLING) {
            // from looking down, slowly up toward Link
            f32 k = (frame - WAKE_STIR) / (WAKE_FLING - WAKE_STIR);
            Vec3f look = lerp3(&down, &dir, k * 0.7f);
            s16 phase = sB.frames * 0x380 + i * 0x5555;

            eye_look(i, &look, &right, &up, Math_SinS(phase) * 0.6f, Math_CosS(phase) * 0.45f, 0.12f);
        } else if (frame < WAKE_SCREAM) {
            s16 phase = sB.frames * 0x2400 + i * 0x5555;
            Vec3f fling = { away.x, 0.3f, away.z };

            eye_look(i, &fling, &right, &up, Math_SinS(phase) * 0.9f, Math_CosS(phase) * 0.9f, 0.6f);
        } else {
            eye_look(i, &dir, &right, &up, 0.0f, 0.0f, 0.5f);
        }
    }
}

static void eyes_update(PlayState* play) {
    Vec3f head = GET_PLAYER(play)->actor.world.pos;
    Vec3f middle;
    Vec3f dir;
    Vec3f right;
    Vec3f up;
    f32 len;
    s32 i;

    // spring so the pop out overshoots and wobbles
    sB.eyePopVel -= sB.eyePop * 0.35f;
    sB.eyePopVel *= 0.75f;
    sB.eyePop += sB.eyePopVel;

    head.y += 40.0f;
    middle.x = (sB.cornea[0].x + sB.cornea[1].x + sB.cornea[2].x) / 3.0f;
    middle.y = (sB.cornea[0].y + sB.cornea[1].y + sB.cornea[2].y) / 3.0f;
    middle.z = (sB.cornea[0].z + sB.cornea[1].z + sB.cornea[2].z) / 3.0f;
    Math_Vec3f_Diff(&head, &middle, &dir);
    len = sqrtf(SQ(dir.x) + SQ(dir.y) + SQ(dir.z));
    if (len < 1.0f) {
        return;
    }
    dir.x /= len;
    dir.y /= len;
    dir.z /= len;
    // right and up in eye space
    len = sqrtf(SQ(dir.x) + SQ(dir.z));
    right.x = (len > 0.01f) ? -dir.z / len : 1.0f;
    right.y = 0.0f;
    right.z = (len > 0.01f) ? dir.x / len : 0.0f;
    up.x = right.y * dir.z - right.z * dir.y;
    up.y = right.z * dir.x - right.x * dir.z;
    up.z = right.x * dir.y - right.y * dir.x;

    if (sB.action == Boss_Intro) {
        eyes_wake(dir, right, up);
        return;
    }
    for (i = 0; i < 3; i++) {
        s16 phase = sB.frames * 0x2C0 + i * 0x5555;
        f32 wide = Math_SinS(sB.frames * 0x50 + i * 0x5555);
        f32 roll = EYE_ROLL + EYE_ROLL_WIDE * SQ(SQ(MAX(wide, 0.0f)));
        f32 across = Math_SinS(phase) * roll;
        f32 lift = Math_CosS(phase) * roll * 0.7f;

        if ((sB.action == Boss_Laser) && sB.lasering) {
            sB.eyeTarget[i] = sB.laserTarget;
            sB.eyeSpeed[i] = 0.5f;
        } else if (sB.action == Boss_Laser) {
            sB.eyeTarget[i] = head;
            sB.eyeSpeed[i] = 0.35f;
        } else {
            sB.eyeTarget[i].x = sB.cornea[i].x + (dir.x + right.x * across + up.x * lift) * 600.0f;
            sB.eyeTarget[i].y = sB.cornea[i].y + (dir.y + right.y * across + up.y * lift) * 600.0f;
            sB.eyeTarget[i].z = sB.cornea[i].z + (dir.z + right.z * across + up.z * lift) * 600.0f;
            sB.eyeSpeed[i] = 0.25f;
        }
    }
}

// cos of the angle between the pupil at rot and `to`. Matrix on top is the parent's.
static f32 eye_point(Vec3f* pos, Vec3s* rot, s32 i, Vec3f* to) {
    static Vec3f sZero = { 0.0f, 0.0f, 0.0f };
    Vec3f middle;
    Vec3f pupil;
    Vec3f a;
    Vec3f b;
    f32 len;

    Matrix_Push();
    Matrix_TranslateRotateZYX(pos, rot);
    Matrix_MultVec3f(&sZero, &middle);
    Matrix_MultVec3f(&sCornea[i], &pupil);
    Matrix_Pop();
    Math_Vec3f_Diff(&pupil, &middle, &a);
    Math_Vec3f_Diff(to, &middle, &b);
    len = sqrtf((a.x * a.x + a.y * a.y + a.z * a.z) * (b.x * b.x + b.y * b.y + b.z * b.z));
    return (len > 0.0f) ? (a.x * b.x + a.y * b.y + a.z * b.z) / len : 1.0f;
}

// search from last frame's rot for the one that aims the pupil at the target, clamped to the socket, then ease
// toward it
__attribute__((noinline)) static void eye_aim(Vec3f* pos, Vec3s* rot, s32 i) {
    Vec3s* aim = &sB.eyeAim[i];
    s16 step;

    aim->z = sEyeRest[i].z;
    for (step = 0x1000; step >= 0x40; step /= 2) {
        f32 best = eye_point(pos, aim, i, &sB.eyeTarget[i]);
        s32 k;

        for (k = 0; k < 4; k++) {
            Vec3s test = *aim;

            if (k < 2) {
                test.x += (k == 0) ? step : -step;
                test.x = CLAMP(test.x, sEyeRest[i].x - 0x3000, sEyeRest[i].x + 0x3000);
            } else {
                test.y += (k == 2) ? step : -step;
                test.y = CLAMP(test.y, sEyeRest[i].y - 0x3000, sEyeRest[i].y + 0x3000);
            }
            if (eye_point(pos, &test, i, &sB.eyeTarget[i]) > best) {
                best = eye_point(pos, &test, i, &sB.eyeTarget[i]);
                *aim = test;
            }
        }
    }
    sB.eyeRot[i].x += (s16)((s16)(aim->x - sB.eyeRot[i].x) * sB.eyeSpeed[i]);
    sB.eyeRot[i].y += (s16)((s16)(aim->y - sB.eyeRot[i].y) * sB.eyeSpeed[i]);
    rot->x = sB.eyeRot[i].x;
    rot->y = sB.eyeRot[i].y;
    rot->z = sEyeRest[i].z;
}

static void track_link(BossActor* this) {
    Actor* actor = &this->actor;
    s16 step = actor->yawTowardsPlayer - sB.linkYawPrev;

    sB.linkYawPrev = actor->yawTowardsPlayer;
    if (actor->xzDistToPlayer < 60.0f) {
        step = 0;
    }
    sB.linkOrbit += (step - sB.linkOrbit) * 0.25f;
    sB.behindFrames = link_behind(this) ? (sB.behindFrames + 1) : 0;
}

static void register_colliders(BossActor* this, PlayState* play) {
    ColliderJntSph* col = &sB.body;
    s32 i;

    if (sB.hidden) {
        return;
    }
    for (i = 0; i < 8; i++) {
        col->elements[ELEM_FEET + i].base.atElemFlags =
            (sB.strikeFeet & (1 << i)) ? (ATELEM_ON | ATELEM_SFX_NORMAL) : ATELEM_NONE;
    }
    if (sB.fighting) {
        CollisionCheck_SetAC(play, &play->colChkCtx, &col->base);
    }
    CollisionCheck_SetOC(play, &play->colChkCtx, &col->base);
    if (sB.strikeFeet != 0) {
        col->base.atFlags |= AT_ON;
        CollisionCheck_SetAT(play, &play->colChkCtx, &col->base);
    } else {
        col->base.atFlags &= ~AT_ON;
    }
    if (sB.lasering && (sB.laserWidth > 0.5f)) {
        laser_collider(play);
    }
}

static void BossUpdate(Actor* thisx, PlayState* play) {
    BossActor* this = (BossActor*)thisx;
    u32 arrivals = Tml_HourglassArrivals();
    s32 rewound = (arrivals != sB.arrivals);
    s32 i;

    sB.arrivals = arrivals;
    sB.frames++;
    track_link(this);
    thorns_one_sided(play, sB.fighting);
    contacts(this, play);

    if (sB.fighting && !dying() && (Tml_HourglassCastState() != HOURGLASS_IDLE)) {
        freeze(this, play);
        register_colliders(this, play);
        return;
    }
    sB.frozen = false;

    if (sB.hitCooldown > 0) {
        sB.hitCooldown--;
    }
    if (sB.shake > 0) {
        sB.shake--;
    }
    if (sB.laserCooldown > 0) {
        sB.laserCooldown--;
    }
    if (sB.fighting && !dying()) {
        take_hits(this, play);
    }
    if (sB.fighting && rewound) {
        on_rewind(this, play);
    }

    sB.animDone = SkelAnime_Update(&sB.skel);
    sB.strikeFeet = 0;
    sB.action(this, play);
    steps(this);
    if (thisx->update == NULL) {
        return;
    }

    webs_update(this, play);
    if (sB.phase == 1) {
        if (sB.action != Boss_Absorb) {
            cage_update();
        }
    }
    eyes_update(play);
    Math_StepToF(&sB.golden, open_to_hits() ? 1.0f : 0.0f, 0.08f);
    sB.laserScroll += 12;

    // limb midpoints: halfway to the next joint, or to the tip for feet
    for (i = 0; i < FIRE_POINTS; i++) {
        s32 limb = i + 2;

        if (limb < LIMB_LEGS) {
            this->firePos[i] = sB.limbPos[limb];
        } else if ((limb - LIMB_LEGS) % 3 < 2) {
            this->firePos[i] = lerp3(&sB.limbPos[limb], &sB.limbPos[limb + 1], 0.5f);
        } else if (sB.footLow[(limb - LIMB_LEGS) / 3].y < 50000.0f) {
            this->firePos[i] = lerp3(&sB.limbPos[limb], &sB.footLow[(limb - LIMB_LEGS) / 3], 0.5f);
        } else {
            this->firePos[i] = sB.limbPos[limb];
        }
    }
    thisx->world.pos.y = thisx->home.pos.y;
    thisx->world.rot.y = thisx->shape.rot.y;
    thisx->focus.pos = sB.limbPos[LIMB_FACE];
    Actor_UpdateBgCheckInfo(play, thisx, 0.0f, 0.0f, 0.0f, UPDBGCHECKINFO_FLAG_2);
    register_colliders(this, play);
}

// Drawing

static u8 to_u8(f32 v) {
    return (u8)clampf(v, 0.0f, 255.0f);
}

// Foot IK. TML's anims push the feet through the floor (front ones worst). If a foot's lowest point goes under
// the floor, rotate the hip just enough to lift it. Foot points come from its display list.
#define FOOT_POINTS 32
#define FOOT_FLOOR -8.5f

static Vec3s sFootPoints[8][FOOT_POINTS];
static s32 sFootCount[8];

static StandardLimb* limb_data(s32 limb) {
    FlexSkeletonHeader* skel = SEGMENTED_TO_VIRTUAL(SKEL_BOSS);
    void** limbs = SEGMENTED_TO_VIRTUAL(skel->sh.segment);

    return SEGMENTED_TO_VIRTUAL(limbs[limb - 1]);
}

// vertices loaded by a display list, following calls into the boss's own lists
__attribute__((noinline)) static void dl_points(u32* cmd, Vec3s* out, s32* count, s32 max, s32 depth) {
    s32 i;

    for (i = 0; i < 2000; i++, cmd += 2) {
        u32 op = cmd[0] >> 24;

        if (op == 0x01) {
            s32 n = (cmd[0] >> 12) & 0xFF;
            Vtx* vtx = SEGMENTED_TO_VIRTUAL(cmd[1]);
            s32 j;

            for (j = 0; (j < n) && (*count < max); j++) {
                out[*count].x = vtx[j].v.ob[0];
                out[*count].y = vtx[j].v.ob[1];
                out[*count].z = vtx[j].v.ob[2];
                (*count)++;
            }
        } else if (op == 0xDE) {
            if ((depth < 2) && ((cmd[1] >> 24) == 0x06)) {
                dl_points(SEGMENTED_TO_VIRTUAL(cmd[1]), out, count, max, depth + 1);
            }
            if (((cmd[0] >> 16) & 0xFF) == 1) {
                return;
            }
        } else if (op == 0xDF) {
            return;
        }
    }
}

// sample points on everything but the legs, for body/floor contact
#define BODY_POINTS_PER_LIMB 20
#define BODY_POINTS ((LIMB_LEGS - LIMB_BODY) * BODY_POINTS_PER_LIMB)

static Vec3s sBodyPoints[BODY_POINTS];
static u8 sBodyLimb[BODY_POINTS];
static s32 sBodyCount;
static Vec3f sBodyWorld[BODY_POINTS];

__attribute__((noinline)) static void body_points_load(void) {
    static Vec3s sAll[256];
    s32 limb;

    sBodyCount = 0;
    for (limb = LIMB_BODY; limb < LIMB_LEGS; limb++) {
        StandardLimb* data = limb_data(limb);
        s32 all = 0;
        s32 n;
        s32 k;

        if (data->dList == NULL) {
            continue;
        }
        dl_points(SEGMENTED_TO_VIRTUAL(data->dList), sAll, &all, 256, 0);
        n = MIN(all, BODY_POINTS_PER_LIMB);
        for (k = 0; k < n; k++) {
            sBodyPoints[sBodyCount] = sAll[k * all / n];
            sBodyLimb[sBodyCount] = limb;
            sBodyCount++;
        }
    }
}

// Dirt where feet or the body hit the floor, and behind dragged feet. Uses last draw's positions so it works with
// any anim and the IK. A foot has to lift off before it can spawn more.
#define FOOT_TOUCH 3.0f
#define FOOT_LIFT 12.0f
#define BODY_TOUCH 10.0f
#define BODY_LIFT 30.0f
#define BODY_DIRT_MAX 8

static void contacts(BossActor* this, PlayState* play) {
    f32 floor = this->actor.world.pos.y + FOOT_FLOOR;
    f32 bodyLow = 100000.0f;
    s32 first;
    s32 i;

    if (sB.drawn == sB.contactsAt) {
        return;
    }
    first = (sB.contactsAt == 0);
    sB.contactsAt = sB.drawn;

    for (i = 0; i < 8; i++) {
        Vec3f* now = &sB.footLow[i];
        Vec3f* was = &sB.footWas[i];
        f32 h = now->y - floor;

        if (first || (was->y > 50000.0f)) {
            sB.footDown[i] = (h <= FOOT_LIFT);
        } else if (h > FOOT_LIFT) {
            sB.footDown[i] = false;
        } else if (h <= FOOT_TOUCH) {
            if (!sB.footDown[i]) {
                sB.footDown[i] = true;
                if (was->y - now->y > 0.5f) {
                    dirt(this, play, now, was->y - now->y, false);
                }
            } else if ((Math_Vec3f_DistXZ(now, was) > 4.0f) && ((sB.frames + i) % 3 == 0)) {
                kick(this, play, now, was);
            }
        }
        *was = *now;
    }

    for (i = 0; i < sBodyCount; i++) {
        bodyLow = MIN(bodyLow, sBodyWorld[i].y);
    }
    if (first) {
        sB.bodyDown = (bodyLow - floor <= BODY_LIFT);
    } else if (bodyLow - floor > BODY_LIFT) {
        sB.bodyDown = false;
    } else if (!sB.bodyDown && (bodyLow - floor <= BODY_TOUCH)) {
        f32 fall = sB.bodyWas - bodyLow;
        Vec3f spots[BODY_DIRT_MAX];
        s32 count = 0;

        sB.bodyDown = true;
        // touching points, spaced out
        for (i = 0; (i < sBodyCount) && (count < BODY_DIRT_MAX) && (fall > 1.0f); i++) {
            s32 j;

            if (sBodyWorld[i].y > bodyLow + 6.0f) {
                continue;
            }
            for (j = 0; j < count; j++) {
                if (Math_Vec3f_DistXZ(&spots[j], &sBodyWorld[i]) < 25.0f) {
                    break;
                }
            }
            if (j == count) {
                spots[count++] = sBodyWorld[i];
                dirt(this, play, &sBodyWorld[i], fall, true);
            }
        }
    }
    sB.bodyWas = bodyLow;
}

static void foot_points_load(void) {
    s32 leg;

    for (leg = 0; leg < 8; leg++) {
        StandardLimb* foot = limb_data(LIMB_LEGS + leg * 3 + 2);

        sFootCount[leg] = 0;
        if (foot->dList != NULL) {
            dl_points(SEGMENTED_TO_VIRTUAL(foot->dList), sFootPoints[leg], &sFootCount[leg], FOOT_POINTS, 0);
        }
    }
    body_points_load();
}

// foot's lowest point with the hip at rot. Matrix on top is the body's.
static f32 foot_low(Vec3f* pos, Vec3s* rot, s32 hip) {
    s32 leg = (hip - LIMB_LEGS) / 3;
    f32 low = 100000.0f;
    s32 i;

    Matrix_Push();
    Matrix_TranslateRotateZYX(pos, rot);
    for (i = 1; i <= 2; i++) {
        StandardLimb* limb = limb_data(hip + i);
        Vec3f joint;

        joint.x = limb->jointPos.x;
        joint.y = limb->jointPos.y;
        joint.z = limb->jointPos.z;
        Matrix_TranslateRotateZYX(&joint, &sB.skel.jointTable[hip + i]);
    }
    for (i = 0; i < sFootCount[leg]; i++) {
        Vec3f local;
        Vec3f world;

        local.x = sFootPoints[leg][i].x;
        local.y = sFootPoints[leg][i].y;
        local.z = sFootPoints[leg][i].z;
        Matrix_MultVec3f(&local, &world);
        low = MIN(low, world.y);
    }
    Matrix_Pop();
    return low;
}

static void turned(Vec3s* out, Vec3s* rot, f32 dx, f32 dz, f32 angle) {
    Vec3s from = *rot;

    *out = from;
    out->x += (s16)(dx * angle);
    out->z += (s16)(dz * angle);
}

static void foot_ik(Vec3f* pos, Vec3s* rot, s32 hip) {
    f32 floor = sB.boss->actor.world.pos.y + FOOT_FLOOR;
    f32 low;
    f32 gx;
    f32 gz;
    f32 len;
    f32 lo = 0.0f;
    f32 hi = 0x3000;
    Vec3s test;
    s32 i;

    if (sB.gone[hip + 2] || (sFootCount[(hip - LIMB_LEGS) / 3] == 0)) {
        return;
    }
    low = foot_low(pos, rot, hip);
    if (low >= floor) {
        return;
    }
    // which way lifts it
    turned(&test, rot, 1.0f, 0.0f, 0x200);
    gx = foot_low(pos, &test, hip) - low;
    turned(&test, rot, 0.0f, 1.0f, 0x200);
    gz = foot_low(pos, &test, hip) - low;
    len = sqrtf(gx * gx + gz * gz);
    if (len < 0.01f) {
        return;
    }
    gx /= len;
    gz /= len;
    for (i = 0; i < 7; i++) {
        f32 mid = (lo + hi) * 0.5f;

        turned(&test, rot, gx, gz, mid);
        if (foot_low(pos, &test, hip) >= floor) {
            hi = mid;
        } else {
            lo = mid;
        }
    }
    turned(rot, rot, gx, gz, hi);
}

static s32 BossOverrideLimb(PlayState* play, s32 limb, Gfx** dList, Vec3f* pos, Vec3s* rot, void* thisx) {
    f32 r = 255.0f;
    f32 g = 255.0f;
    f32 b = 255.0f;
    f32 ember;

    if (sB.gone[limb]) {
        *dList = NULL;
    }
    // drops as the legs break
    if (limb == 1) {
        pos->y -= sB.sink * 10.0f;
    }
    if ((limb >= LIMB_LEGS) && ((limb - LIMB_LEGS) % 3 == 0)) {
        foot_ik(pos, rot, limb);
    }

    // the knot glows while it's open
    if ((limb == LIMB_BODY) && (sB.golden > 0.0f)) {
        f32 glow = sB.golden * (0.45f + 0.2f * Math_SinS(sB.frames * 0x1400));

        g = lerpf(g, 214.0f, glow);
        b = lerpf(b, 120.0f, glow);
    }
    if ((limb >= LIMB_EYE_1) && (limb <= LIMB_EYE_3) && (sB.eyeGlow > 0.0f)) {
        f32 glow = sB.eyeGlow * ((sB.action == Boss_Laser) ? 1.0f : (0.8f + 0.2f * Math_SinS(sB.frames * 0x1000)));

        g = lerpf(g, 110.0f, glow);
        b = lerpf(b, 225.0f, glow);
    }
    // charred, embers only while burning
    if (sB.charred > 0.0f) {
        ember = (0.6f + 0.4f * Math_SinS(sB.frames * 0xC00 + limb * 0x1800)) * sB.burn * 0.35f;
        r = lerpf(r, 60.0f, sB.charred) + 200.0f * ember;
        g = lerpf(g, 42.0f, sB.charred) + 70.0f * ember;
        b = lerpf(b, 32.0f, sB.charred);
    }
    if (sB.lightUp > 0.0f) {
        r = lerpf(r, 255.0f, sB.lightUp);
        g = lerpf(g, 236.0f, sB.lightUp);
        b = lerpf(b, 190.0f, sB.lightUp);
    }

    OPEN_DISPS(play->state.gfxCtx, "", 0);
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, to_u8(r), to_u8(g), to_u8(b), 255);
    CLOSE_DISPS(play->state.gfxCtx, "", 0);

    if ((limb == LIMB_BODY) && (sB.shake > 0)) {
        rot->z += (s16)(Math_SinS(sB.frames * 0x5000) * sB.shake * 0x60);
    }
    // lean into turns
    if ((limb == LIMB_BODY) && sB.stepping) {
        rot->z += (s16)clampf(sB.turnVel * sB.gait * 1.5f, -0x400, 0x400);
    }
    if ((limb >= LIMB_EYE_1) && (limb <= LIMB_EYE_3)) {
        s32 i = limb - LIMB_EYE_1;

        // popped out, away from the trunk
        if (sB.eyePop != 0.0f) {
            f32 out = sqrtf(SQ(pos->x) + SQ(pos->z));

            if (out > 0.01f) {
                pos->x += pos->x / out * 90.0f * sB.eyePop;
                pos->z += pos->z / out * 90.0f * sB.eyePop;
            }
        }
        eye_aim(pos, rot, i);
        // rolling around while lost
        if (sB.golden > 0.0f) {
            rot->x += (s16)(Math_SinS(sB.frames * 0x1C00 + i * 0x2000) * 0x1400 * sB.golden);
            rot->y += (s16)(Math_CosS(sB.frames * 0x1C00 + i * 0x2000) * 0x1400 * sB.golden);
        }
    }
    if ((limb == LIMB_FACE) && (sB.golden > 0.0f)) {
        rot->y += (s16)(Math_SinS(sB.frames * 0x900) * 0x700 * sB.golden);
    }
    return false;
}

// lowest point for a foot, sample points for the body. Matrix on top is the limb's.
__attribute__((noinline)) static void contact_points(s32 limb) {
    s32 i;

    if ((limb >= LIMB_LEGS) && ((limb - LIMB_LEGS) % 3 == 2)) {
        s32 leg = (limb - LIMB_LEGS) / 3;
        Vec3f low = { 0.0f, 100000.0f, 0.0f };

        for (i = 0; (i < sFootCount[leg]) && !sB.gone[limb]; i++) {
            Vec3f local = { sFootPoints[leg][i].x, sFootPoints[leg][i].y, sFootPoints[leg][i].z };
            Vec3f world;

            Matrix_MultVec3f(&local, &world);
            if (world.y < low.y) {
                low = world;
            }
        }
        sB.footLow[leg] = low;
    } else if ((limb >= LIMB_BODY) && (limb < LIMB_LEGS)) {
        for (i = 0; i < sBodyCount; i++) {
            if (sBodyLimb[i] == limb) {
                Vec3f local = { sBodyPoints[i].x, sBodyPoints[i].y, sBodyPoints[i].z };

                Matrix_MultVec3f(&local, &sBodyWorld[i]);
                if (sB.gone[limb]) {
                    sBodyWorld[i].y = 100000.0f;
                }
            }
        }
    }
}

static void BossPostLimb(PlayState* play, s32 limb, Gfx** dList, Vec3s* rot, void* thisx) {
    static Vec3f sZero = { 0.0f, 0.0f, 0.0f };
    static Vec3f sCore = { 0.0f, 555.0f, 0.0f };
    static Vec3f sKnot = { 0.0f, 272.0f, -756.0f };
    static Vec3f sMouth = { 0.0f, -150.0f, 380.0f };
    static Vec3f sCage = { 0.0f, -550.0f, 0.0f };

    Collider_UpdateSpheres(limb, &sB.body);
    Matrix_MultVec3f(&sZero, &sB.limbPos[limb]);
    contact_points(limb);
    if (limb == LIMB_BODY) {
        Matrix_MultVec3f(&sCore, &sB.corePos);
        Matrix_MultVec3f(&sKnot, &sB.knotPos);
    } else if (limb == LIMB_FACE) {
        Matrix_MultVec3f(&sMouth, &sB.mouthPos);
    } else if (limb == LIMB_LANTERN) {
        Matrix_MultVec3f(&sCage, &sB.cagePos);
    } else if ((limb >= LIMB_EYE_1) && (limb <= LIMB_EYE_3)) {
        Matrix_MultVec3f(&sCornea[limb - LIMB_EYE_1], &sB.cornea[limb - LIMB_EYE_1]);
    }
}

static void draw_webs(BossActor* this, PlayState* play) {
    s32 i;

    OPEN_DISPS(play->state.gfxCtx, "", 0);
    Gfx_SetupDL_25Xlu(play->state.gfxCtx);
    // web DL uses env alpha and prim color without setting them, so it picked up leftovers (sometimes red)
    gDPSetEnvColor(POLY_XLU_DISP++, 255, 255, 255, 255);
    gDPSetPrimColor(POLY_XLU_DISP++, 0, 0, 255, 255, 255, 255);
    for (i = 0; i < WEB_MAX; i++) {
        Web* web = &sB.webs[i];

        if (web->life <= 0) {
            continue;
        }
        POLY_XLU_DISP = actor_push_self_group(POLY_XLU_DISP, &this->actor, 0x40 + (web->serial & 0x3F), false);
        Matrix_Translate(web->pos.x, web->pos.y, web->pos.z, MTXMODE_NEW);
        Matrix_RotateZYX(web->spin, web->yaw, web->spin / 2, MTXMODE_APPLY);
        Matrix_Scale(0.022f, 0.022f, 0.022f, MTXMODE_APPLY);
        MATRIX_FINALIZE_AND_LOAD(POLY_XLU_DISP++, play->state.gfxCtx, "", 0);
        gSPDisplayList(POLY_XLU_DISP++, DL_WEB);
        gEXPopMatrixGroup(POLY_XLU_DISP++, G_MTX_MODELVIEW);
    }
    CLOSE_DISPS(play->state.gfxCtx, "", 0);
}

// Beamos beam from each back eye, pink-white core to violet edge. Beamos DL with color from texture brightness.
static Gfx sLaserDL[] = {
    gsDPPipeSync(),
    gsSPTexture(0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_ON),
    gsDPSetTextureLUT(G_TT_NONE),
    gsDPLoadTextureBlock(TEX_BEAMOS_LASER, G_IM_FMT_RGBA, G_IM_SIZ_16b, 8, 8, 0, G_TX_NOMIRROR | G_TX_WRAP,
                         G_TX_NOMIRROR | G_TX_WRAP, 3, 3, G_TX_NOLOD, G_TX_NOLOD),
    gsDPSetCombineLERP(PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT, 0, 0, 0, 1, 0, 0, 0, COMBINED, 0, 0, 0, COMBINED),
    gsDPSetRenderMode(G_RM_PASS, G_RM_AA_ZB_OPA_SURF2),
    gsSPClearGeometryMode(G_CULL_BOTH | G_FOG | G_LIGHTING | G_TEXTURE_GEN | G_TEXTURE_GEN_LINEAR),
    gsDPSetPrimColor(0, 0, 255, 236, 250, 255),
    gsDPSetEnvColor(120, 10, 140, 255),
    gsSPDisplayList(0x08000000),
    gsSPVertex(VTX_BEAMOS_LASER, 8, 0),
    gsSP2Triangles(0, 1, 2, 0, 0, 2, 3, 0),
    gsSP2Triangles(4, 5, 6, 0, 5, 7, 6, 0),
    gsSPEndDisplayList(),
};

static void draw_lasers(BossActor* this, PlayState* play) {
    s32 slot = Object_GetSlot(&play->objectCtx, OBJECT_VM);
    s32 i;

    if (!sB.lasering || (sB.laserWidth <= 0.0f) || (slot < 0) || !Object_IsLoaded(&play->objectCtx, slot)) {
        return;
    }
    OPEN_DISPS(play->state.gfxCtx, "", 0);
    gSPSegment(POLY_OPA_DISP++, 0x06, play->objectCtx.slots[slot].segment);
    Gfx_SetupDL_25Opa(play->state.gfxCtx);
    gSPSegment(POLY_OPA_DISP++, 0x08, func_80094E78(play->state.gfxCtx, 0, sB.laserScroll));
    for (i = 0; i < 3; i++) {
        Vec3f* eye = &sB.cornea[i];
        f32 width = sB.laserWidth * 0.012f;
        // all three converge on the hit point, beam model is 700 long
        Vec3f* end = &sB.laserTarget;

        POLY_OPA_DISP = actor_push_self_group(POLY_OPA_DISP, &this->actor, 1 + i, false);
        Matrix_Translate(eye->x, eye->y, eye->z, MTXMODE_NEW);
        Matrix_RotateZYX(Math_Vec3f_Pitch(eye, end), Math_Vec3f_Yaw(eye, end), 0, MTXMODE_APPLY);
        Matrix_Scale(width, width, Math_Vec3f_DistXYZ(eye, end) / 700.0f, MTXMODE_APPLY);
        MATRIX_FINALIZE_AND_LOAD(POLY_OPA_DISP++, play->state.gfxCtx, "", 0);
        gSPDisplayList(POLY_OPA_DISP++, sLaserDL);
        gEXPopMatrixGroup(POLY_OPA_DISP++, G_MTX_MODELVIEW);
    }

    // fire at the hit point drawn like the Beamos does, two flames back to back one frame apart
    if (sB.laserWidth > 0.3f) {
        f32 size = 0.8f * sB.laserWidth;

        POLY_XLU_DISP = actor_push_self_group(POLY_XLU_DISP, &this->actor, 4, false);
        Matrix_Translate(sB.laserTarget.x, sB.laserTarget.y + 10.0f, sB.laserTarget.z, MTXMODE_NEW);
        Matrix_Scale(size, size, size, MTXMODE_APPLY);
        MATRIX_FINALIZE_AND_LOAD(POLY_XLU_DISP++, play->state.gfxCtx, "", 0);
        Gfx_SetupDL_60NoCDXlu(play->state.gfxCtx);
        gDPSetPrimColor(POLY_XLU_DISP++, 0, 0, 255, 225, 250, 190);
        gDPSetEnvColor(POLY_XLU_DISP++, 210, 30, 190, 0);
        gSPSegment(POLY_XLU_DISP++, 0x08,
                   SEGMENTED_TO_VIRTUAL(TEX_LASER_FLAME + (play->gameplayFrames % 8) * LASER_FLAME_FRAME_SIZE));
        gSPDisplayList(POLY_XLU_DISP++, DL_LASER_FLAME);
        gEXPopMatrixGroup(POLY_XLU_DISP++, G_MTX_MODELVIEW);

        POLY_XLU_DISP = actor_push_self_group(POLY_XLU_DISP, &this->actor, 5, false);
        Matrix_RotateY(M_PI, MTXMODE_APPLY);
        MATRIX_FINALIZE_AND_LOAD(POLY_XLU_DISP++, play->state.gfxCtx, "", 0);
        gSPSegment(POLY_XLU_DISP++, 0x08,
                   SEGMENTED_TO_VIRTUAL(TEX_LASER_FLAME + ((play->gameplayFrames + 4) % 8) * LASER_FLAME_FRAME_SIZE));
        gSPDisplayList(POLY_XLU_DISP++, DL_LASER_FLAME);
        gEXPopMatrixGroup(POLY_XLU_DISP++, G_MTX_MODELVIEW);
    }
    gSPSegment(POLY_OPA_DISP++, 0x06, play->objectCtx.slots[this->actor.objectSlot].segment);
    CLOSE_DISPS(play->state.gfxCtx, "", 0);
}

static void BossDraw(Actor* thisx, PlayState* play) {
    BossActor* this = (BossActor*)thisx;

    if (!sB.hidden) {
        OPEN_DISPS(play->state.gfxCtx, "", 0);
        Gfx_SetupDL_25Opa(play->state.gfxCtx);
        gDPSetEnvColor(POLY_OPA_DISP++, 255, 255, 255, 255);
        CLOSE_DISPS(play->state.gfxCtx, "", 0);
        SkelAnime_DrawFlexOpa(play, sB.skel.skeleton, sB.skel.jointTable, sB.skel.dListCount, BossOverrideLimb,
                              BossPostLimb, this);
        sB.drawn++;
    }
    draw_webs(this, play);
    draw_lasers(this, play);
}

static void BossDestroy(Actor* thisx, PlayState* play) {
    s32 i;

    Collider_DestroyJntSph(play, &sB.body);
    for (i = 0; i < WEB_MAX; i++) {
        Collider_DestroyCylinder(play, &sB.webColliders[i]);
    }
    Collider_DestroyQuad(play, &sB.laserCollider);
    if (sB.filling) {
        play->envCtx.fillScreen = false;
    }
    sB.boss = NULL;
    sB.fighting = false;
    sCam.on = false;
}

static void build_spheres(void) {
    s32 i;

    for (i = 0; i < ELEM_COUNT; i++) {
        ColliderJntSphElementInit* elem = &sElementsInit[i];
        const SphereDef* def = &sSpheres[i];
        s32 foot = (i >= ELEM_FEET) && (i < ELEM_LEGS);

        elem->base.elemMaterial = ELEM_MATERIAL_UNK0;
        elem->base.atDmgInfo.dmgFlags = 0xFFCFFFFF;
        elem->base.atDmgInfo.hitSpecialEffect = HIT_SPECIAL_EFFECT_KNOCKBACK;
        elem->base.atDmgInfo.damage = DAMAGE_BIG;
        elem->base.acDmgInfo.dmgFlags = 0xFFCFFFFF;
        elem->base.acDmgInfo.hitBacklash = HIT_BACKLASH_NONE;
        elem->base.acDmgInfo.defense = 0;
        elem->base.atElemFlags = ATELEM_NONE;
        elem->base.acElemFlags = ACELEM_ON;
        elem->base.ocElemFlags = ((i == ELEM_BODY) || (i == ELEM_FACE) || foot) ? OCELEM_ON : OCELEM_NONE;
        elem->dim.limb = def->limb;
        elem->dim.modelSphere.center.x = def->x;
        elem->dim.modelSphere.center.y = def->y;
        elem->dim.modelSphere.center.z = def->z;
        elem->dim.modelSphere.radius = def->r;
        elem->dim.scale = 10;
    }
}

void Tml_BossInit(Actor* thisx, PlayState* play) {
    BossActor* this = (BossActor*)thisx;
    s32 i;

    bzero(&sB, sizeof(sB));
    bzero(&sCam, sizeof(sCam));
    sB.boss = this;
    sB.subCamId = CAM_ID_NONE;
    sB.phase = 1;
    sB.arrivals = Tml_HourglassArrivals();
    // scene cutscene, set on scene load
    sB.introScript = play->csCtx.script;

    thisx->update = BossUpdate;
    thisx->draw = BossDraw;
    thisx->destroy = BossDestroy;
    Actor_SetScale(thisx, 0.1f);
    thisx->flags |= ACTOR_FLAG_HOSTILE | ACTOR_FLAG_UPDATE_CULLING_DISABLED | ACTOR_FLAG_DRAW_CULLING_DISABLED;
    thisx->flags &= ~ACTOR_FLAG_ATTENTION_ENABLED;
    thisx->attentionRangeType = ATTENTION_RANGE_4;
    thisx->naviEnemyId = 0x14;
    thisx->colChkInfo.mass = MASS_IMMOVABLE;
    thisx->colChkInfo.health = HEALTH_PHASE_1;
    thisx->shape.rot.y = thisx->world.rot.y = thisx->home.rot.y;
    ActorShape_Init(&thisx->shape, 0.0f, ActorShadow_DrawCircle, 60.0f);
    sB.linkYawPrev = thisx->yawTowardsPlayer;

    SkelAnime_InitFlex(play, &sB.skel, SKEL_BOSS, ANIM_IDLE, sB.jointTable, sB.morphTable, LIMB_COUNT);
    // asleep until Link drops in
    play_anim(ANIM_INTRO, 0.0f, 0.0f, -1.0f, ANIMMODE_ONCE_INTERP, 0.0f);

    build_spheres();
    foot_points_load();
    Collider_InitJntSph(play, &sB.body);
    Collider_SetJntSph(play, &sB.body, thisx, &sBodyInit, sB.bodyElements);
    for (i = 0; i < WEB_MAX; i++) {
        Collider_InitCylinder(play, &sB.webColliders[i]);
        Collider_SetCylinder(play, &sB.webColliders[i], thisx, &sWebInit);
    }
    Collider_InitQuad(play, &sB.laserCollider);
    Collider_SetQuad(play, &sB.laserCollider, thisx, &sLaserInit);

    for (i = 0; i < LIMB_COUNT; i++) {
        sB.limbPos[i] = thisx->world.pos;
    }
    for (i = 0; i < 3; i++) {
        sB.eyeAim[i] = sB.eyeRot[i] = sEyeRest[i];
        sB.eyeSpeed[i] = 0.3f;
        sB.eyeTarget[i] = GET_PLAYER(play)->actor.world.pos;
        sB.cornea[i] = thisx->world.pos;
    }
    sB.corePos = sB.knotPos = sB.mouthPos = thisx->world.pos;
    sB.corePos.y += 60.0f;
    sB.cagePos = thisx->world.pos;
    sB.cagePos.y += 150.0f;
    for (i = 0; i < FIRE_POINTS; i++) {
        this->firePos[i] = thisx->world.pos;
    }

    // TML's fairies caged in its lantern
    for (i = 0; i < CAGE_FAIRIES; i++) {
        sB.cage[i] = Actor_SpawnAsChild(&play->actorCtx, thisx, play, ACTOR_TML_FAIRY, sB.cagePos.x, sB.cagePos.y,
                                        sB.cagePos.z, 0, 0, 0, FAIRY_KOKIRI);
    }
    set_action(Boss_Wait);
}

// Fight camera: behind Link on the line from the arena center through him, looking past him at the boss. Right
// stick orbits, and it eases back when released. Near the wall it moves in closer and higher instead of swinging
// around. Sits around shoulder height.
#define CAM_MODES                                                                                                      \
    ((1 << CAM_MODE_NORMAL) | (1 << CAM_MODE_Z_PARALLEL) | (1 << CAM_MODE_Z_TARGET_FRIENDLY) |                         \
     (1 << CAM_MODE_Z_TARGET_UNFRIENDLY) | (1 << CAM_MODE_JUMP) | (1 << CAM_MODE_FREE_FALL) | (1 << CAM_MODE_CHARGE) | \
     (1 << CAM_MODE_STILL))

#define CAM_DIST 220.0f
// clear of the cave wall, which is 630 out at its nearest
#define CAM_ROOM 600.0f
// shoulder height, looking up at the boss over him
#define CAM_HEIGHT 40.0f
// frames after releasing the stick before it returns
#define CAM_RETURN_WAIT 25
#define CAM_PITCH_MIN -0x0600
#define CAM_PITCH_MAX 0x1400
// look-at distance from Link toward the boss
#define CAM_LOOK 0.55f
// extra height when there's no room behind Link
#define CAM_SQUEEZE_RISE 55.0f

s32 Tml_BossCameraActive(PlayState* play) {
    return (sB.boss != NULL) && sB.fighting && sCam.on && (play->activeCamId == CAM_ID_MAIN);
}

// Max distance from Link toward yaw that stays within CAM_ROOM of the center. There's open pit between the thorns
// and the cave wall, so a fixed circle works and avoids snapping on walls.
__attribute__((noinline)) static f32 cam_room(Vec3f* home, Vec3f* link, s16 yaw) {
    f32 ux = Math_SinS(yaw);
    f32 uz = Math_CosS(yaw);
    f32 lx = link->x - home->x;
    f32 lz = link->z - home->z;
    f32 along = lx * ux + lz * uz;
    f32 left = SQ(CAM_ROOM) - (SQ(lx) + SQ(lz));

    return (left > 0.0f) ? -along + sqrtf(SQ(along) + left) : 0.0f;
}

// right stick, read like the game's analog camera
__attribute__((noinline)) static void cam_stick(void) {
    f32 x;
    f32 y;
    s32 invertX;
    s32 invertY;

    recomp_get_camera_inputs(&x, &y);
    if ((fabsf(x) < 0.1f) && (fabsf(y) < 0.1f)) {
        if (sCam.idle < CAM_RETURN_WAIT) {
            sCam.idle++;
        } else {
            sCam.yaw -= (s16)(sCam.yaw * 0.06f);
            sCam.pitch -= (s16)(sCam.pitch * 0.06f);
        }
        return;
    }
    recomp_get_analog_inverted_axes(&invertX, &invertY);
    if (invertX) {
        x = -x;
    }
    if (invertY) {
        y = -y;
    }
    sCam.idle = 0;
    sCam.yaw += (s16)(-x * 1500.0f);
    sCam.pitch = CLAMP(sCam.pitch + (s16)(y * 500.0f), CAM_PITCH_MIN, CAM_PITCH_MAX);
}

void Tml_BossCamera(Camera* camera) {
    PlayState* play = camera->play;
    Vec3f* home;
    Vec3f* link;
    Vec3f boss;
    Vec3f eye;
    Vec3f to;
    f32 flat;
    f32 out;
    f32 squeeze;
    s16 yaw;

    if ((sB.boss == NULL) || !sB.fighting || (camera->camId != CAM_ID_MAIN) || (camera->mode < 0) ||
        (camera->mode > 31) || !(CAM_MODES & (1 << camera->mode))) {
        sCam.on = false;
        return;
    }
    home = &sB.boss->actor.home.pos;
    link = &sCam.link;
    boss = sB.boss->actor.world.pos;
    boss.y += 120.0f;

    if (!sCam.on) {
        sCam.on = true;
        sCam.link = GET_PLAYER(play)->actor.world.pos;
        sCam.boss = boss;
        sCam.behind = Math_Vec3f_Yaw(link, &camera->eye);
        sCam.yaw = 0;
        sCam.pitch = 0;
        sCam.idle = CAM_RETURN_WAIT;
        sCam.eye = camera->eye;
        sCam.at = camera->at;
        sCam.fov = camera->fov;
    }
    // fast horizontally, slow vertically so jumps and knockback don't bounce it
    {
        Vec3f* real = &GET_PLAYER(play)->actor.world.pos;

        sCam.link.x += (real->x - sCam.link.x) * 0.35f;
        sCam.link.z += (real->z - sCam.link.z) * 0.35f;
        sCam.link.y += (real->y - sCam.link.y) * 0.1f;
    }
    glide(&sCam.boss, &boss, 0.06f);

    // Yaw from center through Link. Near the center small steps swing this a lot, so follow slower the closer he is
    // and hold still right under the boss. At the edge facing out (toward the pots and thorns) it moves to his inside to
    // look out past him.
    out = Math_Vec3f_DistXZ(home, link);
    if (out > 60.0f) {
        s16 radial = Math_Vec3f_Yaw(home, link);
        s16 facing = GET_PLAYER(play)->actor.shape.rot.y;
        f32 edge = clampf((out - 330.0f) / 120.0f, 0.0f, 1.0f) * clampf(Math_CosS(facing - radial) * 1.5f, 0.0f, 1.0f);
        s16 want = radial + (s16)((s16)(facing + 0x8000 - radial) * edge);

        Math_SmoothStepToS(&sCam.behind, want, 6, (s16)(0x80 + 0x300 * clampf((out - 60.0f) / 240.0f, 0.0f, 1.0f)),
                           0x10);
    }
    cam_stick();

    // no room behind him at the edge, so go up and look over his head
    yaw = sCam.behind + sCam.yaw;
    flat = MIN(Math_CosS(sCam.pitch) * CAM_DIST, cam_room(home, link, yaw));
    squeeze = 1.0f - flat / CAM_DIST;
    eye = around(link, yaw, flat, CAM_HEIGHT + CAM_SQUEEZE_RISE * squeeze + Math_SinS(sCam.pitch) * CAM_DIST);

    // look from Link's chest toward the body so both are in frame. If the boss is to the side or behind, look ahead
    // of Link instead.
    {
        Vec3f chest = *link;
        s16 ahead = yaw + 0x8000;
        f32 front = clampf(Math_CosS(Math_Vec3f_Yaw(link, &sCam.boss) - ahead), 0.0f, 1.0f);

        chest.y += 35.0f;
        to = lerp3(&chest, &sCam.boss, CAM_LOOK * front);
        to = around(&to, ahead, 80.0f * (1.0f - front), 0.0f);
    }

    glide(&sCam.eye, &eye, 0.25f);
    glide(&sCam.at, &to, 0.25f);
    eye = sCam.eye;
    Math_SmoothStepToF(&sCam.fov, 60.0f, 0.1f, 1.0f, 0.05f);

    camera->eye = eye;
    camera->eyeNext = eye;
    camera->at = sCam.at;
    camera->fov = sCam.fov;
    camera->dist = Math_Vec3f_DistXYZ(&sCam.at, &eye);
    Math_Vec3f_Diff(&sCam.at, &camera->playerPosRot.pos, &camera->playerToAtOffset);
    camera->inputDir.x = Math_Vec3f_Pitch(&eye, &sCam.at);
    camera->inputDir.y = Math_Vec3f_Yaw(&eye, &sCam.at);
    camera->inputDir.z = 0;
}
