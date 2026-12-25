#include "patches.h"
#include "scenes.h"
#include "transform_ids.h"

#include "actor.h"
#include "array_count.h"
#include "camera.h"
#include "libu64/pad.h"
#include "play_state.h"
#include "player.h"
#include "z_lib.h"

// Deep Woods maze (room 5): a start clearing, one tunnel out of it, then three clearings in a row with three
// tunnels each. A black plane (TML's copy of En_Holl) closes each tunnel, and the wrong ones are the planes placed
// off the ground (y -11). A wrong tunnel brings Link back out of the start tunnel into the first of the three
// clearings, so the woods seem to go on forever.
//
// Entering any tunnel starts a short scripted walk: Link is steered down the middle and a walk camera settles in
// behind him.
//  - Right tunnel: he runs through into the next clearing.
//  - Wrong tunnel: the camera holds on the arch and the screen fades to black as he runs into the dark. Nothing near
//    the wrong tunnels matches the start well enough to move him in plain view. While it's black he's moved into
//    the start tunnel past its plane, and the screen fades back in with him running out.
// Then control goes back to the player and the game camera continues from the walk camera.
//
// TML did the move with Kaze's asm in the plane's draw (code1_80602080), which tml.toml turns off.

// The planes are spawned as actor 0x174, but they're TML's copy of En_Holl and Actor_Spawn takes the id from the
// profile, so they have En_Holl's id. The real Deep Woods room transitions are En_Holl too, near z 123 with other
// params.
#define ACTOR_MAZE_PLANE ACTOR_EN_HOLL
// En_Holl fields: plane opacity, and which side Link is on (it faces that side)
#define PLANE_ALPHA(actor) (*(s16*)((u8*)(actor) + 0x14C))
#define PLANE_SIDE(actor) (*(u8*)((u8*)(actor) + 0x14E))
// start plane, halfway along the tunnel from the start clearing to the first of the three
#define MAZE_START_X -317.0f
#define MAZE_START_Z 1832.0f
#define MAZE_YAW -0x4000
// the last clearing's exit has no plane but is walked as if it had one here
#define MAZE_EXIT_X 1699.0f
#define MAZE_EXIT_Y -11.0f
#define MAZE_EXIT_Z 1832.0f
// TML's check that Link is in the maze, the rest of Deep Woods is farther south
#define MAZE_MIN_Z 1400.0f

// All in plane space, +z pointing back out of the tunnel toward the clearing in front of it.
// takeover zone: inside the mouth, near the middle, heading in
#define WALK_START_Z 150.0f
#define WALK_HALF_WIDTH 60.0f
#define WALK_Y_MIN -50.0f
#define WALK_Y_MAX 200.0f
// how straight he has to be heading in, cos of the angle
#define WALK_HEADING 0.5f
// A walk ends once he's out of the tunnel (they exit around -170) and on the ground. There's a small step down out
// of them, and jumping off it with the game camera triggers its jump letterbox.
#define WALK_END_Z -190.0f
#define WALK_MAX_FRAMES 90
// where the fade to black starts in a wrong one, so it's black by the time he reaches the plane
#define FADE_START_Z 70.0f
// fade anyway if he gets stuck on the way into a wrong one
#define WALK_IN_MAX_FRAMES 45
// camera shot of a wrong tunnel's arch while he runs in, from the clearing behind him
#define ARCH_EYE_Z 270.0f
#define ARCH_EYE_HEIGHT 75.0f
#define ARCH_AT_Z -40.0f
#define ARCH_AT_HEIGHT 45.0f
// where he reappears, in the start tunnel past its plane (it exits around -170)
#define RETURN_Z -120.0f
// walk camera following him through a tunnel or out of the start
#define FOLLOW_BACK 110.0f
#define FOLLOW_HEIGHT 70.0f
#define FOLLOW_AHEAD 100.0f
#define FOLLOW_AT_HEIGHT 40.0f
// steering target, this far ahead of him down the middle
#define STEER_AHEAD 80.0f
#define STICK_RUN 70.0f
// frames for each part, in game frames
#define BLEND_FRAMES 10
#define FADE_OUT_FRAMES 6
#define BLACK_FRAMES 3
#define FADE_IN_FRAMES 10

typedef enum {
    MAZE_NONE,
    // right tunnel
    MAZE_THROUGH,
    // wrong tunnel
    MAZE_WALK_IN,
    MAZE_FADE_OUT,
    MAZE_BLACK,
    MAZE_FADE_IN
} MazeWalk;

typedef struct {
    Vec3f pos;
    s16 yaw;
} Frame;

static struct {
    MazeWalk walk;
    Frame frame;
    s16 camId;
    s32 timer;
    s32 partTimer;
    Vec3f eye0;
    Vec3f at0;
} sMaze;

static s32 is_maze_plane(Actor* actor) {
    return actor->id == ACTOR_MAZE_PLANE && actor->params == 0 && actor->home.pos.z >= MAZE_MIN_Z;
}

static s32 is_wrong_plane(Actor* actor) {
    return is_maze_plane(actor) && actor->home.pos.y != 0.0f;
}

// En_Holl space (Actor_WorldToActorCoords), height unchanged
static void to_local(Frame* frame, Vec3f* world, Vec3f* local) {
    f32 s = Math_SinS(frame->yaw);
    f32 c = Math_CosS(frame->yaw);
    f32 dx = world->x - frame->pos.x;
    f32 dz = world->z - frame->pos.z;

    local->x = dx * c - dz * s;
    local->y = world->y;
    local->z = dx * s + dz * c;
}

static void to_world(Frame* frame, Vec3f* local, Vec3f* world) {
    f32 s = Math_SinS(frame->yaw);
    f32 c = Math_CosS(frame->yaw);

    world->x = frame->pos.x + local->x * c + local->z * s;
    world->y = local->y;
    world->z = frame->pos.z - local->x * s + local->z * c;
}

static void at_local(Frame* frame, f32 x, f32 y, f32 z, Vec3f* world) {
    Vec3f local;

    local.x = x;
    local.y = y;
    local.z = z;
    to_world(frame, &local, world);
}

static void lerp(Vec3f* a, Vec3f* b, f32 t, Vec3f* out) {
    out->x = a->x + (b->x - a->x) * t;
    out->y = a->y + (b->y - a->y) * t;
    out->z = a->z + (b->z - a->z) * t;
}

static f32 ease(s32 frame, s32 frames) {
    f32 t = (f32)frame / frames;

    t = CLAMP(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static void set_black(PlayState* play, f32 amount) {
    play->envCtx.fillScreen = true;
    play->envCtx.screenFillColor[0] = 0;
    play->envCtx.screenFillColor[1] = 0;
    play->envCtx.screenFillColor[2] = 0;
    play->envCtx.screenFillColor[3] = (u8)(CLAMP(amount, 0.0f, 1.0f) * 255.0f);
}

// moves Link and all his world positions
static void move_player(Player* player, Vec3f* to) {
    Actor* actor = &player->actor;
    f32 dx = to->x - actor->world.pos.x;
    f32 dz = to->z - actor->world.pos.z;
    s32 i;

#define MOVE(p) ((p).x += dx, (p).z += dz)
    MOVE(actor->world.pos);
    MOVE(actor->prevPos);
    // Player_UpdateCommon starts by setting prevPos from home.pos, where he ended last frame. If that's left behind,
    // his collision sweeps from the old spot to the new one and the first wall in between stops him.
    MOVE(actor->home.pos);
    MOVE(actor->focus.pos);
    for (i = 0; i < ARRAY_COUNT(player->bodyPartsPos); i++) {
        MOVE(player->bodyPartsPos[i]);
    }
    MOVE(player->unk_A88);
    MOVE(player->leftHandPos);
    for (i = 0; i < ARRAY_COUNT(player->meleeWeaponInfo); i++) {
        MOVE(player->meleeWeaponInfo[i].posA);
        MOVE(player->meleeWeaponInfo[i].posB);
    }
#undef MOVE
}

// stick pointed at a point on the ground, relative to the active camera
static void steer(PlayState* play, Player* player, Input* input, Vec3f* toward) {
    s16 angle = Math_Vec3f_Yaw(&player->actor.world.pos, toward) - Camera_GetInputDirYaw(GET_ACTIVE_CAM(play));
    // Player reads the stick as Math_Atan2S(stick_y, -stick_x)
    s8 x = (s8)(-STICK_RUN * Math_SinS(angle));
    s8 y = (s8)(STICK_RUN * Math_CosS(angle));

    input->cur.stick_x = input->rel.stick_x = x;
    input->cur.stick_y = input->rel.stick_y = y;
    input->cur.button = input->press.button = input->rel.button = 0;
}

// On the ground and not falling off a ledge. Not inlined, N64Recomp crashes on the patches when it is.
__attribute__((noinline)) static s32 landed(Player* player) {
    return (player->actor.bgCheckFlags & BGCHECKFLAG_GROUND) &&
           !(player->stateFlags1 & (PLAYER_STATE1_18 | PLAYER_STATE1_19));
}

// whether Link is entering a plane's tunnel: inside the mouth, near the middle, heading in
static s32 going_in(Player* player, Frame* frame) {
    Vec3f link;
    f32 speed = player->actor.speed;

    to_local(frame, &player->actor.world.pos, &link);
    link.y -= frame->pos.y;
    if (link.y <= WALK_Y_MIN || link.y >= WALK_Y_MAX || fabsf(link.x) >= WALK_HALF_WIDTH || link.z <= 0.0f ||
        link.z >= WALK_START_Z) {
        return false;
    }
    // moving (forward or back) toward the plane, close to straight in
    return fabsf(speed) > 1.0f &&
           speed * Math_CosS(player->actor.world.rot.y - frame->yaw) < -WALK_HEADING * fabsf(speed);
}

// tunnel he's entering, if any, and whether it's a wrong one
static s32 tunnel_ahead(PlayState* play, Player* player, Frame* frame, s32* wrong) {
    Actor* actor;

    for (actor = play->actorCtx.actorLists[ACTORCAT_DOOR].head; actor != NULL; actor = actor->next) {
        if (!is_maze_plane(actor)) {
            continue;
        }
        frame->pos = actor->world.pos;
        frame->yaw = actor->shape.rot.y;
        if (going_in(player, frame)) {
            *wrong = is_wrong_plane(actor);
            return true;
        }
    }
    frame->pos.x = MAZE_EXIT_X;
    frame->pos.y = MAZE_EXIT_Y;
    frame->pos.z = MAZE_EXIT_Z;
    frame->yaw = MAZE_YAW;
    if (going_in(player, frame)) {
        *wrong = false;
        return true;
    }
    return false;
}

// Camera_Init sets this to show the letterbox for the first frames of a new scene. It only counts down while the
// game camera is active, so with the walk camera it was still pending when the game camera came back.
extern s32 sSceneInitLetterboxTimer;

static s32 start_walk(PlayState* play, Frame* frame, s32 wrong) {
    Camera* mainCam = play->cameraPtrs[CAM_ID_MAIN];
    s32 letterboxTimer = sSceneInitLetterboxTimer;
    s16 camId = Play_CreateSubCamera(play);

    sSceneInitLetterboxTimer = letterboxTimer;
    if (camId == CAM_ID_NONE) {
        return false;
    }
    sMaze.camId = camId;
    sMaze.frame = *frame;
    sMaze.eye0 = mainCam->eye;
    sMaze.at0 = mainCam->at;
    sMaze.timer = 0;
    sMaze.partTimer = 0;
    sMaze.walk = wrong ? MAZE_WALK_IN : MAZE_THROUGH;
    Play_ChangeCameraStatus(play, CAM_ID_MAIN, CAM_STAT_WAIT);
    Play_ChangeCameraStatus(play, camId, CAM_STAT_ACTIVE);
    Play_SetCameraFov(play, camId, mainCam->fov);
    return true;
}

// give Link and the camera back, the game camera starting where the walk camera ended
static void end_walk(PlayState* play) {
    Camera* walkCam = play->cameraPtrs[sMaze.camId];

    if (walkCam != NULL) {
        Vec3f eye = walkCam->eye;
        Vec3f at = walkCam->at;

        Play_SetCameraAtEye(play, CAM_ID_MAIN, &at, &eye);
        Play_ReturnToMainCam(play, sMaze.camId, 0);
    }
    play->envCtx.fillScreen = false;
    sMaze.walk = MAZE_NONE;
}

static void next_part(MazeWalk walk) {
    sMaze.walk = walk;
    sMaze.partTimer = 0;
}

// camera behind him down the middle
static void follow(Player* player, Vec3f* link, Vec3f* eye, Vec3f* at) {
    f32 floorY = player->actor.world.pos.y;

    at_local(&sMaze.frame, 0.0f, floorY + FOLLOW_HEIGHT, link->z + FOLLOW_BACK, eye);
    at_local(&sMaze.frame, 0.0f, floorY + FOLLOW_AT_HEIGHT, link->z - FOLLOW_AHEAD, at);
}

// easing in from where the game camera was
static void settle_in(Vec3f* eye, Vec3f* at) {
    if (sMaze.timer < BLEND_FRAMES) {
        f32 t = ease(sMaze.timer + 1, BLEND_FRAMES);

        lerp(&sMaze.eye0, eye, t, eye);
        lerp(&sMaze.at0, at, t, at);
    }
}

// start of Link's update, from Tml_HourglassFrame. The input is the copy his update is about to use.
void Tml_MazeWarp(PlayState* play, Input* input) {
    Player* player = GET_PLAYER(play);
    Vec3f link;
    Vec3f eye;
    Vec3f at;
    Vec3f toward;

    if (sMaze.walk == MAZE_NONE) {
        Frame frame;
        s32 wrong;

        if (play->sceneId != SCENE_DEEP_WOODS || play->csCtx.state != CS_STATE_IDLE || player == NULL ||
            play->cameraPtrs[CAM_ID_MAIN] == NULL || play->activeCamId != CAM_ID_MAIN ||
            player->actor.world.pos.z < MAZE_MIN_Z || !(player->actor.bgCheckFlags & BGCHECKFLAG_GROUND) ||
            (player->stateFlags1 & (PLAYER_STATE1_DEAD | PLAYER_STATE1_TALKING))) {
            return;
        }
        if (!tunnel_ahead(play, player, &frame, &wrong) || !start_walk(play, &frame, wrong)) {
            return;
        }
    }

    // anything else taking over ends the walk where it is
    if (play->sceneId != SCENE_DEEP_WOODS || play->csCtx.state != CS_STATE_IDLE || player == NULL ||
        play->cameraPtrs[sMaze.camId] == NULL || (player->stateFlags1 & PLAYER_STATE1_DEAD)) {
        end_walk(play);
        return;
    }

    to_local(&sMaze.frame, &player->actor.world.pos, &link);

    if (sMaze.walk == MAZE_THROUGH && ((link.z < WALK_END_Z && landed(player)) || sMaze.timer >= WALK_MAX_FRAMES)) {
        end_walk(play);
        return;
    } else if (sMaze.walk == MAZE_WALK_IN && (link.z < FADE_START_Z || sMaze.timer >= WALK_IN_MAX_FRAMES)) {
        next_part(MAZE_FADE_OUT);
    } else if (sMaze.walk == MAZE_FADE_OUT && sMaze.partTimer >= FADE_OUT_FRAMES) {
        next_part(MAZE_BLACK);
    } else if (sMaze.walk == MAZE_BLACK && sMaze.partTimer >= BLACK_FRAMES) {
        // while black: into the start tunnel past its plane, heading out
        Vec3f to;

        sMaze.frame.pos.x = MAZE_START_X;
        sMaze.frame.pos.y = 0.0f;
        sMaze.frame.pos.z = MAZE_START_Z;
        sMaze.frame.yaw = MAZE_YAW;
        at_local(&sMaze.frame, 0.0f, player->actor.world.pos.y, RETURN_Z, &to);
        move_player(player, &to);
        // facing down the start tunnel, whatever angle he entered the arch at
        player->actor.world.rot.y = player->actor.shape.rot.y = player->yaw = sMaze.frame.yaw + 0x8000;
        actors_skip_interpolation(play);
        to_local(&sMaze.frame, &player->actor.world.pos, &link);
        next_part(MAZE_FADE_IN);
    } else if (sMaze.walk == MAZE_FADE_IN && sMaze.partTimer >= FADE_IN_FRAMES &&
               ((link.z < WALK_END_Z && landed(player)) || sMaze.partTimer >= WALK_MAX_FRAMES)) {
        end_walk(play);
        return;
    }

    // keep running down the middle
    at_local(&sMaze.frame, 0.0f, player->actor.world.pos.y, link.z - STEER_AHEAD, &toward);
    steer(play, player, input, &toward);

    if (sMaze.walk == MAZE_THROUGH) {
        follow(player, &link, &eye, &at);
        settle_in(&eye, &at);
    } else if (sMaze.walk == MAZE_FADE_IN) {
        follow(player, &link, &eye, &at);
        set_black(play, 1.0f - ease(sMaze.partTimer, FADE_IN_FRAMES));
    } else {
        // wrong tunnel's arch with him running in
        at_local(&sMaze.frame, 0.0f, sMaze.frame.pos.y + ARCH_EYE_HEIGHT, ARCH_EYE_Z, &eye);
        at_local(&sMaze.frame, 0.0f, sMaze.frame.pos.y + ARCH_AT_HEIGHT, ARCH_AT_Z, &at);
        settle_in(&eye, &at);
        if (sMaze.walk == MAZE_FADE_OUT) {
            set_black(play, ease(sMaze.partTimer + 1, FADE_OUT_FRAMES));
        } else if (sMaze.walk == MAZE_BLACK) {
            set_black(play, 1.0f);
        }
    }
    Play_SetCameraAtEye(play, sMaze.camId, &at, &eye);
    sMaze.timer++;
    sMaze.partTimer++;
}

// Start of the plane's draw (TML's EnHoll_Draw). Wrong planes never fade and always face their clearing, where the
// camera is, so he disappears into the dark as he runs through.
void Tml_MazePlaneDraw(Actor* actor) {
    if (is_wrong_plane(actor)) {
        PLANE_ALPHA(actor) = 255;
        PLANE_SIDE(actor) = 1;
    }
}
