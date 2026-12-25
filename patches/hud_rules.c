#include "patches.h"
#include "game_hooks.h"
#include "hud.h"
#include "scenes.h"

#include "play_state.h"
#include "save.h"
#include "skybox.h"

// TML's side of the HUD (patches/hud.c)

s32 Game_HudKeys(PlayState* play) {
    if (play->sceneId != SCENE_DEEP_WOODS_GROTTO && play->sceneId != SCENE_HOLLOW_ROOT_KEEP) {
        return -1;
    }
    return gSaveContext.save.info.inventory.dungeonKeys[gSaveContext.mapIndex];
}

s32 Game_MinimapKind(PlayState* play) {
    if (play->sceneId == SCENE_HOLLOW_ROOT_KEEP) {
        return HUD_MINIMAP_DUNGEON;
    }
    if (play->sceneId == SCENE_MONKTOWN_SANCTUARY) {
        return HUD_MINIMAP_ROOM;
    }
    if (play->skyboxId == SKYBOX_NORMAL_SKY || play->skyboxId == SKYBOX_OVERCAST_SUNSET ||
        play->sceneId == SCENE_DEEP_WOODS || play->sceneId == SCENE_DEEP_WOODS_GROTTO ||
        play->sceneId == SCENE_TML_LOST_WOODS) {
        return HUD_MINIMAP_TERRAIN;
    }
    return HUD_MINIMAP_NONE;
}

// The Bombchu Shop owner (TML's copy of En_Ossan, vanilla's minus 8 bytes) draws a cursor over the shelf item and
// stick arrows on the sides for looking along the shelves. tml.toml sends both draws here. EnOssan fields:
#define SHOP_CURSOR_X(shop) (*(f32*)((u8*)(shop) + 0x230))
#define SHOP_CURSOR_Y(shop) (*(f32*)((u8*)(shop) + 0x234))
#define SHOP_CURSOR_Z(shop) (*(f32*)((u8*)(shop) + 0x238))
#define SHOP_DRAW_CURSOR(shop) (*((u8*)(shop) + 0x251))
#define SHOP_LEFT_PROMPT(shop) (*(s32*)((u8*)(shop) + 0x288))
#define SHOP_RIGHT_PROMPT(shop) (*(s32*)((u8*)(shop) + 0x2C0))

// EnOssan_DrawCursor
void Tml_ShopDrawCursor(PlayState* play, Actor* shop) {
    Hud_ShopCursor(play, SHOP_CURSOR_X(shop), SHOP_CURSOR_Y(shop), SHOP_CURSOR_Z(shop), SHOP_DRAW_CURSOR(shop));
}

// EnOssan_DrawStickDirectionPrompts
void Tml_ShopDrawPrompts(PlayState* play, Actor* shop) {
    Hud_ShopPrompts(play, SHOP_LEFT_PROMPT(shop), SHOP_RIGHT_PROMPT(shop));
}
