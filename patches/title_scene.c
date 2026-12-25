#include "patches.h"
#include "game_hooks.h"
#include "scenes.h"
#include "title_light.h"

#include "actor.h"
#include "camera.h"
#include "play_state.h"
#include "player.h"
#include "room.h"
#include "z_lib.h"

// TML's title scene behind the front end (patches/frontend.c): a clearing in the Deep Woods with a stump in the middle,
// graded and lit, and a camera swinging slowly around the stump.

// Stump in the middle of the clearing and the camera's view of it: from above, between the two big trees on the far
// side, stump centered
static Vec3f sStump = { -1060.0f, -335.0f, 100.0f };
static Vec3f sEyeOffset = { 299.0f, 150.0f, -251.0f };
static Vec3f sAtOffset = { 0.0f, 80.0f, 0.0f };

// Camera swing around the stump each way, and the full period in frames (20 a second). It always looks at the stump's
// middle so the stump stays centered.
#define SWING_ANGLE 0x05B0
#define SWING_STEP (0x10000 / (80 * 20))
#define BOB_HEIGHT 6.0f
#define BOB_STEP (0x10000 / (23 * 20))
#define TITLE_FOV 50.0f

static void around_stump(Vec3f* out, Vec3f* offset, s16 yaw) {
    f32 s = Math_SinS(yaw);
    f32 c = Math_CosS(yaw);

    out->x = sStump.x + offset->x * c + offset->z * s;
    out->y = sStump.y + offset->y;
    out->z = sStump.z - offset->x * s + offset->z * c;
}

static void move_camera(PlayState* play, s16 camId, u32 frame) {
    s16 yaw = SWING_ANGLE * Math_SinS(frame * SWING_STEP);
    Vec3f eye;
    Vec3f at;

    around_stump(&eye, &sEyeOffset, yaw);
    around_stump(&at, &sAtOffset, yaw);
    eye.y += BOB_HEIGHT * Math_SinS(frame * BOB_STEP);
    Play_SetCameraAtEye(play, camId, &at, &eye);
    Play_SetCameraFov(play, camId, TITLE_FOV);
}

// Link stands behind the camera and the clearing wall, out of the keese's way, and isn't drawn
static Vec3f sLinkSpot = { -1700.0f, -335.0f, -700.0f };

static void put_link_away(PlayState* play) {
    Player* player = GET_PLAYER(play);

    if (player == NULL) {
        return;
    }
    player->actor.world.pos.x = player->actor.prevPos.x = sLinkSpot.x;
    player->actor.world.pos.y = player->actor.prevPos.y = sLinkSpot.y;
    player->actor.world.pos.z = player->actor.prevPos.z = sLinkSpot.z;
    player->actor.draw = NULL;
}

// the keese flying around are too small to make out behind the menus
static void clear_enemies(PlayState* play) {
    Actor* actor;

    for (actor = play->actorCtx.actorLists[ACTORCAT_ENEMY].head; actor != NULL; actor = actor->next) {
        Actor_Kill(actor);
    }
}

// Title room color grade, the muted olive and brown of TML's promo shots: brighter overall, a bit warmer around the
// stump, trunks fading into olive haze higher up. The room's textures are shaded with vertex colors, so this grades
// the scene itself. The room loads fresh every time the title comes up.
#define GRADE_MAX_VERTICES 2048
#define GRADE_MARK 0x7A7A

enum TitleGrade {
    GRADE_GAIN,
    GRADE_LIFT_R,
    GRADE_LIFT_G,
    GRADE_LIFT_B,
    GRADE_POOL_RADIUS,
    GRADE_POOL_R,
    GRADE_POOL_G,
    GRADE_POOL_B,
    GRADE_MIST_R,
    GRADE_MIST_G,
    GRADE_MIST_B,
    GRADE_MIST_STRENGTH,
    GRADE_MIST_HEIGHT,
    GRADE_HUE, // degrees, shifted a little toward red
    GRADE_COUNT
};

static f32 sGrade[GRADE_COUNT] = {
    0.45f, 0.02f, 0.02f, 0.005f, 1500.0f, 1.2f, 1.0f, 0.75f, 0.32f, 0.3f, 0.15f, 0.4f, 850.0f, -16.0f,
};

static struct {
    Vtx_t* vtx[GRADE_MAX_VERTICES];
    u8 color[GRADE_MAX_VERTICES][3];
    // after the grade, before this frame's light (patches/title_light.c)
    u8 graded[GRADE_MAX_VERTICES][3];
    s32 count;
} sRoomColors;

static void collect_vertices(u8* segment, u32 addr, s32 count) {
    Vtx_t* v = (Vtx_t*)(segment + (addr & 0xFFFFFF));
    s32 i;

    if ((addr >> 24) != 3) {
        return;
    }
    for (i = 0; i < count && sRoomColors.count < GRADE_MAX_VERTICES; i++, v++) {
        if (v->flag == GRADE_MARK) {
            continue;
        }
        v->flag = GRADE_MARK;
        sRoomColors.vtx[sRoomColors.count] = v;
        sRoomColors.color[sRoomColors.count][0] = v->cn[0];
        sRoomColors.color[sRoomColors.count][1] = v->cn[1];
        sRoomColors.color[sRoomColors.count][2] = v->cn[2];
        sRoomColors.count++;
    }
}

static void collect_display_list(u8* segment, u32 addr, s32 depth) {
    u32* gfx;

    if ((addr >> 24) != 3 || depth > 8) {
        return;
    }
    for (gfx = (u32*)(segment + (addr & 0xFFFFFF));; gfx += 2) {
        u32 op = gfx[0] >> 24;

        if (op == G_VTX) {
            collect_vertices(segment, gfx[1], (gfx[0] >> 12) & 0xFF);
        } else if (op == G_DL) {
            collect_display_list(segment, gfx[1], depth + 1);
            if (((gfx[0] >> 16) & 0xFF) == G_DL_NOPUSH) {
                return;
            }
        } else if (op == G_ENDDL) {
            return;
        }
    }
}

static void collect_room_colors(PlayState* play) {
    Room* room = &play->roomCtx.curRoom;
    RoomShapeNormal* shape = (RoomShapeNormal*)room->roomShape;
    u8* segment = room->segment;
    RoomShapeDListsEntry* entry;
    s32 i;

    sRoomColors.count = 0;
    if (shape == NULL || segment == NULL || shape->base.type != ROOM_SHAPE_TYPE_NORMAL) {
        return;
    }
    entry = (RoomShapeDListsEntry*)(segment + ((u32)shape->entries & 0xFFFFFF));
    for (i = 0; i < shape->numEntries; i++, entry++) {
        collect_display_list(segment, (u32)entry->opa, 0);
        collect_display_list(segment, (u32)entry->xlu, 0);
    }
}

static f32 clamp01(f32 x) {
    return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x);
}

// brightness preserving hue rotation, like CSS hue-rotate
static void hue_matrix(f32 degrees, f32 m[3][3]) {
    f32 a = degrees * (3.14159265f / 180.0f);
    f32 c = cosf(a);
    f32 s = sinf(a);

    m[0][0] = 0.213f + c * 0.787f - s * 0.213f;
    m[0][1] = 0.715f - c * 0.715f - s * 0.715f;
    m[0][2] = 0.072f - c * 0.072f + s * 0.928f;
    m[1][0] = 0.213f - c * 0.213f + s * 0.143f;
    m[1][1] = 0.715f + c * 0.285f + s * 0.140f;
    m[1][2] = 0.072f - c * 0.072f - s * 0.283f;
    m[2][0] = 0.213f - c * 0.213f - s * 0.787f;
    m[2][1] = 0.715f - c * 0.715f + s * 0.715f;
    m[2][2] = 0.072f + c * 0.928f + s * 0.072f;
}

static void grade_room(void) {
    f32* g = sGrade;
    f32 hue[3][3];
    s32 i;
    s32 c;

    hue_matrix(g[GRADE_HUE], hue);

    for (i = 0; i < sRoomColors.count; i++) {
        Vtx_t* v = sRoomColors.vtx[i];
        f32 dx = v->ob[0] - sStump.x;
        f32 dz = v->ob[2] - sStump.z;
        f32 reach = clamp01(1.0f - sqrtf(dx * dx + dz * dz) / g[GRADE_POOL_RADIUS]);
        f32 pool = reach * reach;
        f32 mist = clamp01((v->ob[1] - sStump.y) / g[GRADE_MIST_HEIGHT]) * g[GRADE_MIST_STRENGTH];

        f32 rgb[3];

        for (c = 0; c < 3; c++) {
            f32 x = sRoomColors.color[i][c] / 255.0f * g[GRADE_GAIN] + g[GRADE_LIFT_R + c];
            x *= 1.0f + (g[GRADE_POOL_R + c] - 1.0f) * pool;
            rgb[c] = x + (g[GRADE_MIST_R + c] - x) * mist;
        }
        for (c = 0; c < 3; c++) {
            f32 x = hue[c][0] * rgb[0] + hue[c][1] * rgb[1] + hue[c][2] * rgb[2];
            v->cn[c] = sRoomColors.graded[i][c] = (u8)(clamp01(x) * 255.0f + 0.5f);
        }
    }
}

// Sunlight in the clearing and through the leaves on the graded room: brighter and warmer where it lands, so even
// the dark bark shows it
static const f32 sLitTint[3] = { 0.3f, 0.22f, 0.1f };

static void light_room(void) {
    s32 i;
    s32 c;

    for (i = 0; i < sRoomColors.count; i++) {
        Vtx_t* v = sRoomColors.vtx[i];
        f32 light = Tml_TitleLightAt(v->ob[0], v->ob[1], v->ob[2]);

        for (c = 0; c < 3; c++) {
            f32 base = sRoomColors.graded[i][c] / 255.0f;

            v->cn[c] = (u8)(clamp01(base + (base * 2.2f + sLitTint[c]) * light) * 255.0f + 0.5f);
        }
    }
}

// olive fog a little way off, lighter than the scene's near black, like TML's promo shots
static s16 sTitleFog[3] = { 50, 44, 22 };
#define TITLE_FOG_NEAR 982

static void light_title(PlayState* play) {
    EnvironmentContext* env = &play->envCtx;
    s32 i;

    for (i = 0; i < 3; i++) {
        env->adjFogColor[i] = sTitleFog[i] - env->lightSettings.fogColor[i];
    }
    env->adjFogNear = TITLE_FOG_NEAR - env->lightSettings.fogNear;
}

s32 Game_TitleScene(void) {
    return SCENE_TITLE;
}

s32 Game_FileScene(s32 savedScene) {
    return savedScene;
}

// the debug save already enters Hyrule Field's slot, which is TML's title scene
void Game_TitleSetup(void) {}

void Game_TitleStart(PlayState* play) {
    collect_room_colors(play);
    grade_room();
    light_room();
}

void Game_TitleUpdate(PlayState* play, s16 camId, u32 frame) {
    put_link_away(play);
    clear_enemies(play);
    move_camera(play, camId, frame);
    light_title(play);
}

// title logo actor update (En_Mag's slot). The logo is the UI's, so the actor is killed right away.
void Tml_TitleLogoUpdate(Actor* thisx) {
    Actor_Kill(thisx);
}
