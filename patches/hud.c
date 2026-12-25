#include "patches.h"
#include "hud.h"
#include "game_hooks.h"

#include "audio.h"
#include "controller.h"
#include "item.h"
#include "map.h"
#include "message.h"
#include "pause.h"
#include "play_state.h"
#include "player.h"
#include "regs.h"
#include "save.h"
#include "sfx.h"
#include "skin_matrix.h"
#include "math.h"
#include "z_math.h"

#define ACTION_HIDDEN 0xFF

// A action prompt shows next to Link instead of on the button
static void hud_action(PlayState* play, u32* words) {
    Player* player = GET_PLAYER(play);
    Vec3f pos;
    Vec3f right;
    Vec3f projected;
    f32 w;
    f32 len;
    union {
        f32 f;
        u32 u;
    } x, y;

    if (player == NULL) {
        words[HUD_WORD_ACTION] = ACTION_HIDDEN;
        return;
    }

    // Next to him at chest height, to the camera's right. Uses a fixed height and the camera's right instead of Link's
    // limbs so it doesn't bob with his stride or swing when he turns, and the gap shrinks with distance. Computed even
    // while hidden so it doesn't slide in from its old spot.
    right.x = play->view.eye.z - play->view.at.z;
    right.z = play->view.at.x - play->view.eye.x;
    len = sqrtf(right.x * right.x + right.z * right.z);
    if (len > 0.0f) {
        right.x /= len;
        right.z /= len;
    }
    pos.x = player->actor.world.pos.x + right.x * (LINK_IS_ADULT ? 26.0f : 20.0f);
    pos.y = player->actor.world.pos.y + (LINK_IS_ADULT ? 36.0f : 26.0f);
    pos.z = player->actor.world.pos.z + right.z * (LINK_IS_ADULT ? 26.0f : 20.0f);
    SkinMatrix_Vec3fMtxFMultXYZW(&play->viewProjectionMtxF, &pos, &projected, &w);
    if (w > 0.0f) {
        x.f = projected.x / w;
        y.f = projected.y / w;
        words[HUD_WORD_LINK_X] = x.u;
        words[HUD_WORD_LINK_Y] = y.u;
    }

    if (play->msgCtx.msgLength != 0 || IS_PAUSED(&play->pauseCtx) || w <= 0.0f) {
        words[HUD_WORD_ACTION] = ACTION_HIDDEN;
        return;
    }
    words[HUD_WORD_ACTION] = play->interfaceCtx.unk_1F0;
    words[HUD_WORD_ACTION_ALPHA] = play->interfaceCtx.aAlpha;
}

// same items and colors as Interface_DrawAmmoCount
u32 Tml_AmmoCount(s32 item) {
    s32 ammo;
    s32 full;

    if (item >= ITEM_BOW_FIRE && item <= ITEM_BOW_LIGHT) {
        item = ITEM_BOW;
    }
    if (item == ITEM_BOW) {
        ammo = AMMO(ITEM_BOW);
        full = ammo == CUR_CAPACITY(UPG_QUIVER);
    } else if (item == ITEM_BOMB) {
        ammo = AMMO(ITEM_BOMB);
        full = ammo == CUR_CAPACITY(UPG_BOMB_BAG);
    } else if (item == ITEM_SLINGSHOT) {
        ammo = AMMO(ITEM_SLINGSHOT);
        full = ammo == CUR_CAPACITY(UPG_BULLET_BAG);
    } else if (item == ITEM_DEKU_STICK) {
        ammo = AMMO(ITEM_DEKU_STICK);
        full = ammo == CUR_CAPACITY(UPG_DEKU_STICKS);
    } else if (item == ITEM_DEKU_NUT) {
        ammo = AMMO(ITEM_DEKU_NUT);
        full = ammo == CUR_CAPACITY(UPG_DEKU_NUTS);
    } else if (item == ITEM_BOMBCHU) {
        ammo = AMMO(ITEM_BOMBCHU);
        // green at 20, not vanilla's 50
        full = ammo == 20;
    } else if (item == ITEM_MAGIC_BEAN) {
        ammo = AMMO(ITEM_MAGIC_BEAN);
        full = ammo == 15;
    } else {
        return AMMO_NONE;
    }
    if (ammo < 0) {
        ammo = 0;
    }
    return ammo | ((ammo == 0 ? AMMO_STATE_EMPTY : full ? AMMO_STATE_FULL : AMMO_STATE_SOME) << AMMO_STATE_SHIFT);
}

static void hud_buttons(PlayState* play, u32* words) {
    InterfaceContext* interfaceCtx = &play->interfaceCtx;
    u8* items = gSaveContext.save.info.equips.buttonItems;

    words[HUD_WORD_C_ITEMS] = (items[1] << 16) | (items[2] << 8) | items[3];
    words[HUD_WORD_C_ALPHA_LEFT] = interfaceCtx->cLeftAlpha;
    words[HUD_WORD_C_ALPHA_DOWN] = interfaceCtx->cDownAlpha;
    words[HUD_WORD_C_ALPHA_RIGHT] = interfaceCtx->cRightAlpha;
    words[HUD_WORD_C_AMMO_LEFT] = Tml_AmmoCount(items[1]);
    words[HUD_WORD_C_AMMO_DOWN] = Tml_AmmoCount(items[2]);
    words[HUD_WORD_C_AMMO_RIGHT] = Tml_AmmoCount(items[3]);
    words[HUD_WORD_C_ICONS] = (u32)interfaceCtx->iconItemSegment;
}

#define ENEMY_TARGET_COLOR 0xFF0000
#define NPC_TARGET_COLOR 0x3FA9FF

// the game's attention color table has yellow for enemies and bosses, and a pale lavender for people
static u32 target_color(u32 color) {
    switch (color) {
        case 0xFFFF00: return ENEMY_TARGET_COLOR;
        case 0x9696FF: return NPC_TARGET_COLOR;
        default: return color;
    }
}

// Lock-on reticle, drawn by the UI. Attention_Draw still runs and moves it, this reads where it ended up, in screen
// units from the center with y up.
static void hud_reticle(PlayState* play, u32* words) {
    Attention* attention = &play->actorCtx.attention;
    Player* player = GET_PLAYER(play);
    LockOnReticle* reticle = &attention->lockOnReticles[attention->curReticle];
    Actor* actor = attention->reticleActor;
    Actor* focus = player != NULL ? player->focusActor : NULL;
    union {
        f32 f;
        u32 u;
    } x, y, radius;
    s32 alpha;
    u32 color;

    alpha = actor != NULL ? 255 : attention->reticleFadeAlphaControl;
    if (alpha > 255) {
        alpha = 255;
    }
    if (attention->reticleFadeAlphaControl == 0 || player == NULL || reticle->radius >= 500.0f ||
        ((player->stateFlags1 & PLAYER_STATE1_TALKING) && player->focusActor == actor)) {
        alpha = 0;
    }
    x.f = reticle->pos.x / 160.0f;
    y.f = reticle->pos.y / 120.0f;
    words[HUD_WORD_RETICLE_X] = x.u;
    words[HUD_WORD_RETICLE_Y] = y.u;
    radius.f = reticle->radius;
    words[HUD_WORD_RETICLE_ALPHA] = alpha;
    words[HUD_WORD_RETICLE_RADIUS] = radius.u;
    color = (reticle->color.r << 16) | (reticle->color.g << 8) | reticle->color.b;
    words[HUD_WORD_RETICLE_COLOR] = target_color(color);
    words[HUD_WORD_RETICLE_SPIN] = attention->reticleSpinCounter;

    // what C up does to the locked-on actor, like Player's own C up talk check
    words[HUD_WORD_TARGET_KIND] = TARGET_NONE;
    if (focus != NULL && focus == actor) {
        words[HUD_WORD_TARGET_KIND] = TARGET_LOCKED;
        if (ACTOR_FLAGS_CHECK_ALL(focus, ACTOR_FLAG_ATTENTION_ENABLED | ACTOR_FLAG_TALK_WITH_C_UP)) {
            words[HUD_WORD_TARGET_KIND] = TARGET_TALK;
        } else if (focus->naviEnemyId != NAVI_ENEMY_NONE) {
            words[HUD_WORD_TARGET_KIND] = TARGET_INFO;
        }
    }
    // frozen behind the pause menu
    if (IS_PAUSED(&play->pauseCtx)) {
        words[HUD_WORD_RETICLE_ALPHA] = 0;
        words[HUD_WORD_TARGET_KIND] = TARGET_NONE;
    }
}

// what the HUD gets each frame
static u32 sWords[HUD_WORD_COUNT];

// The target arrow is the UI's too. Attention_Draw is kept from drawing its own by hiding the actor it hovers over
// while it runs, and its position is sent instead.
#define ARROW_WORLD_HEIGHT 22.0f

static Attention* sArrowAttention;
static Actor* sArrowActor;

// target colors by actor type
static u32 arrow_color(Actor* actor) {
    switch (actor->category) {
        case ACTORCAT_PLAYER: return 0xFFFFFF;
        case ACTORCAT_NPC: return NPC_TARGET_COLOR;
        case ACTORCAT_ENEMY:
        case ACTORCAT_BOSS: return ENEMY_TARGET_COLOR;
        default: return 0x00FF00;
    }
}

// Link only turns to what he locked on to once the reticle has closed in on it, so it closes in faster than the game's
// own step.
#define RETICLE_EXTRA_STEP 100.0f
#define RETICLE_CLOSED 80.0f

// Start of Attention_Draw
void Tml_AttentionDrawBegin(Attention* attention, PlayState* play) {
    Actor* actor = attention->arrowHoverActor;
    Vec3f pos;
    Vec3f top;
    Vec3f projected;
    Vec3f projectedTop;
    f32 w;
    f32 wTop;
    union {
        f32 f;
        u32 u;
    } x, y, height;

    if ((attention->reticleActor != NULL) && (attention->reticleSpinCounter == 0) && !IS_PAUSED(&play->pauseCtx)) {
        attention->reticleRadius = MAX(attention->reticleRadius - RETICLE_EXTRA_STEP, RETICLE_CLOSED);
    }

    sArrowAttention = attention;
    sArrowActor = actor;
    sWords[HUD_WORD_ARROW_ALPHA] = 0;
    if (actor == NULL || (actor->flags & ACTOR_FLAG_LOCK_ON_DISABLED)) {
        return;
    }
    attention->arrowHoverActor = NULL;

    pos = actor->focus.pos;
    pos.y += actor->lockOnArrowOffset * actor->scale.y + 17.0f;
    top = pos;
    top.y += ARROW_WORLD_HEIGHT;
    SkinMatrix_Vec3fMtxFMultXYZW(&play->viewProjectionMtxF, &pos, &projected, &w);
    SkinMatrix_Vec3fMtxFMultXYZW(&play->viewProjectionMtxF, &top, &projectedTop, &wTop);
    if (w < 1.0f || wTop < 1.0f || IS_PAUSED(&play->pauseCtx)) {
        return;
    }
    x.f = projected.x / w;
    y.f = projected.y / w;
    height.f = projectedTop.y / wTop - y.f;
    sWords[HUD_WORD_ARROW_X] = x.u;
    sWords[HUD_WORD_ARROW_Y] = y.u;
    sWords[HUD_WORD_ARROW_HEIGHT] = height.u;
    sWords[HUD_WORD_ARROW_COLOR] = arrow_color(actor);
    sWords[HUD_WORD_ARROW_ALPHA] = 255;
}

// End of Attention_Draw
void Tml_AttentionDrawEnd(void) {
    if (sArrowAttention != NULL && sArrowActor != NULL) {
        sArrowAttention->arrowHoverActor = sArrowActor;
    }
    sArrowAttention = NULL;
}

// frame the shop last drew in, its words clear when it stops
static u32 sShopFrame;

void Hud_ShopCursor(PlayState* play, f32 cursorX, f32 cursorY, f32 cursorZ, s32 drawCursor) {
    union {
        f32 f;
        u32 u;
    } x, y, size;

    sShopFrame = play->state.frames;
    sWords[HUD_WORD_SHOP_CURSOR] = drawCursor != 0;
    x.f = (cursorX - 160.0f) / 160.0f;
    y.f = (120.0f - cursorY) / 120.0f;
    size.f = 16.0f * cursorZ / 120.0f;
    sWords[HUD_WORD_SHOP_CURSOR_X] = x.u;
    sWords[HUD_WORD_SHOP_CURSOR_Y] = y.u;
    sWords[HUD_WORD_SHOP_CURSOR_SIZE] = size.u;
}

void Hud_ShopPrompts(PlayState* play, s32 left, s32 right) {
    sShopFrame = play->state.frames;
    sWords[HUD_WORD_SHOP_PROMPTS] = (left ? 1 : 0) | (right ? 2 : 0);
}

static void hud_shop(PlayState* play, u32* words) {
    if (sShopFrame != play->state.frames || IS_PAUSED(&play->pauseCtx)) {
        words[HUD_WORD_SHOP_CURSOR] = 0;
        words[HUD_WORD_SHOP_PROMPTS] = 0;
    }
}

// from z_map_exp.c, where Link entered the room. The direction is in the units the game rotates its arrow by.
extern s16 sPlayerInitialPosX;
extern s16 sPlayerInitialPosZ;
extern s16 sPlayerInitialDirection;

static u32 pack_map_coord(f32 value) {
    union {
        f32 f;
        u32 u;
    } coord;
    coord.f = value;
    return coord.u;
}

// compass arrow positions relative to the minimap's top left on its 320x240 screen
static void minimap_point(f32 x, f32 z, u32* out_x, u32* out_y) {
    *out_x = pack_map_coord(160.0f + (R_COMPASS_OFFSET_X + x / R_COMPASS_SCALE_X) / 10.0f - R_DGN_MINIMAP_X);
    *out_y = pack_map_coord(120.0f - (R_COMPASS_OFFSET_Y - z / R_COMPASS_SCALE_Y) / 10.0f - R_DGN_MINIMAP_Y);
}

static s8 minimap_room(PlayState* play) {
    static s16 scene = -1;
    static s8 room = -1;
    RoomContext* rooms = &play->roomCtx;

    // The room loader can swap its two buffers while a doorway is still being crossed. The map follows the final room
    // once Room_FinishRoomChange clears the old one.
    if (rooms->prevRoom.num < 0) {
        room = rooms->curRoom.num;
    } else if (scene != play->sceneId || (room != rooms->curRoom.num && room != rooms->prevRoom.num)) {
        room = rooms->prevRoom.num;
    }
    scene = play->sceneId;
    return room;
}

static void hud_minimap(PlayState* play, u32* words) {
    InterfaceContext* interfaceCtx = &play->interfaceCtx;
    Player* player = GET_PLAYER(play);
    s32 dungeon = gSaveContext.mapIndex;
    enum TmlMinimapKind kind = Game_MinimapKind(play);
    s8 room = minimap_room(play);

    words[HUD_WORD_MAP_ROOM] = HUD_NO_MAP;
    if (kind == HUD_MINIMAP_NONE || R_MINIMAP_DISABLED || player == NULL || room < 0) {
        return;
    }
    words[HUD_WORD_MAP_ALPHA] = interfaceCtx->minimapAlpha;
    words[HUD_WORD_MAP_SCENE] = play->sceneId;
    words[HUD_WORD_MAP_LINK_YAW] = (u16)player->actor.shape.rot.y;
    words[HUD_WORD_MAP_KIND] = kind;
    if (kind != HUD_MINIMAP_DUNGEON) {
        words[HUD_WORD_MAP_ROOM] = room;
        words[HUD_WORD_MAP_LINK_X] = pack_map_coord(player->actor.world.pos.x);
        words[HUD_WORD_MAP_LINK_Y] = pack_map_coord(player->actor.world.pos.z);
        return;
    }
    if (!CHECK_DUNGEON_ITEM(DUNGEON_MAP, dungeon)) {
        return;
    }
    words[HUD_WORD_MAP_ROOM] = interfaceCtx->mapRoomNum;
    words[HUD_WORD_MAP_DUNGEON] = dungeon;
    words[HUD_WORD_MAP_COMPASS] = CHECK_DUNGEON_ITEM(DUNGEON_COMPASS, dungeon) != 0;
    minimap_point(player->actor.world.pos.x, player->actor.world.pos.z, &words[HUD_WORD_MAP_LINK_X],
                  &words[HUD_WORD_MAP_LINK_Y]);
    minimap_point(sPlayerInitialPosX, sPlayerInitialPosZ, &words[HUD_WORD_MAP_START_X], &words[HUD_WORD_MAP_START_Y]);
    // arrow rotation back to an angle like Link's
    words[HUD_WORD_MAP_START_YAW] = (u16)(0x7FFF - sPlayerInitialDirection * 0x400);
    words[HUD_WORD_MAP_CHESTS_OPEN] = play->actorCtx.flags.chest;
}

// L toggle in the areas with the new maps
s32 Tml_ToggleAreaMinimap(PlayState* play) {
    enum TmlMinimapKind kind = Game_MinimapKind(play);
    if (kind == HUD_MINIMAP_DUNGEON || kind == HUD_MINIMAP_NONE) {
        return false;
    }
    if (gSaveContext.gameMode == GAMEMODE_NORMAL && play->pauseCtx.state <= PAUSE_STATE_INIT &&
        CHECK_BTN_ALL(play->state.input[0].press.button, BTN_L) && !Play_InCsMode(play)) {
        SFX_PLAY_CENTERED(R_MINIMAP_DISABLED ? NA_SE_SY_CAMERA_ZOOM_DOWN : NA_SE_SY_CAMERA_ZOOM_UP);
        R_MINIMAP_DISABLED ^= 1;
    }
    return true;
}

// called at the start of Health_DrawMeter, sends what the HUD needs (src/ui/ui_hud.cpp)
void Tml_HudHearts(PlayState* play) {
    InterfaceContext* interfaceCtx = &play->interfaceCtx;

    // the title scene behind the front end has no HUD, and the front end closes when the HUD shows up
    if (gSaveContext.gameMode == GAMEMODE_TITLE_SCREEN || gSaveContext.gameMode == GAMEMODE_FILE_SELECT) {
        return;
    }
    sWords[HUD_WORD_HEALTH] = gSaveContext.save.info.playerData.health;
    sWords[HUD_WORD_HEALTH_CAPACITY] = gSaveContext.save.info.playerData.healthCapacity;
    sWords[HUD_WORD_HEALTH_ALPHA] = interfaceCtx->healthAlpha;
    sWords[HUD_WORD_RUPEES] = gSaveContext.save.info.playerData.rupees;
    sWords[HUD_WORD_RUPEE_CAPACITY] = CUR_CAPACITY(UPG_WALLET);
    // child's wallet holds 99
    sWords[HUD_WORD_RUPEE_DIGITS] = CUR_UPG_VALUE(UPG_WALLET) == 0 ? 2 : 3;
    sWords[HUD_WORD_COUNTER_ALPHA] = interfaceCtx->magicAlpha;
    sWords[HUD_WORD_KEYS] = Game_HudKeys(play);
    sWords[HUD_WORD_BOSS_KEY] =
        sWords[HUD_WORD_KEYS] != (u32)-1 && CHECK_DUNGEON_ITEM(DUNGEON_BOSS_KEY, gSaveContext.mapIndex) != 0;
    hud_action(play, sWords);
    hud_buttons(play, sWords);
    hud_reticle(play, sWords);
    hud_minimap(play, sWords);
    hud_shop(play, sWords);
    recomp_update_hud(sWords);
}
