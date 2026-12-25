#pragma once

#include "patch_helpers.h"

// What patches/hud.c hands src/ui/ui_hud.cpp every frame, as an array of words indexed by these.
enum TmlHudWord {
    HUD_WORD_HEALTH,
    HUD_WORD_HEALTH_CAPACITY,
    HUD_WORD_HEALTH_ALPHA,
    HUD_WORD_RUPEES,
    HUD_WORD_RUPEE_CAPACITY,
    HUD_WORD_RUPEE_DIGITS,
    HUD_WORD_COUNTER_ALPHA, // rupees and keys
    HUD_WORD_KEYS,          // small keys, -1 outside dungeons
    HUD_WORD_BOSS_KEY,      // the dungeon's boss key is in the inventory
    HUD_WORD_ACTION,        // what A does, DO_ACTION_NONE if nothing, or 0xFF when it shouldn't be shown
    HUD_WORD_ACTION_ALPHA,
    HUD_WORD_LINK_X, // where Link is on screen, a float from -1 to 1 across the 4:3 picture
    HUD_WORD_LINK_Y,
    HUD_WORD_C_ITEMS,      // the C left, down and right items, a byte each, 0xFF for none
    HUD_WORD_C_ALPHA_LEFT, // the game dims buttons that can't be used
    HUD_WORD_C_ALPHA_DOWN,
    HUD_WORD_C_ALPHA_RIGHT,
    HUD_WORD_C_AMMO_LEFT, // ammo | (state << 16), state 0 normal, 1 full, 2 empty, 0xFFFFFFFF for none
    HUD_WORD_C_AMMO_DOWN,
    HUD_WORD_C_AMMO_RIGHT,
    HUD_WORD_C_ICONS,       // address of the C button icons, 32x32 RGBA32 each, 0x1000 apart
    HUD_WORD_RETICLE_ALPHA, // the lock-on reticle, 0 when there isn't one
    HUD_WORD_RETICLE_X,     // floats, -1 to 1 across the 4:3 picture
    HUD_WORD_RETICLE_Y,
    HUD_WORD_RETICLE_RADIUS, // float, shrinks while it zooms in on the target
    HUD_WORD_RETICLE_COLOR,  // 0xRRGGBB
    HUD_WORD_RETICLE_SPIN,
    HUD_WORD_TARGET_KIND, // what C up does to the locked-on actor, TargetKind
    // The dungeon's minimap, of the room Link is in. The game's rules: it needs the map and goes away with L.
    HUD_WORD_MAP_ROOM, // which room's minimap, HUD_NO_MAP when there's none
    HUD_WORD_MAP_KIND,
    HUD_WORD_MAP_SCENE,
    HUD_WORD_MAP_DUNGEON,
    HUD_WORD_MAP_ALPHA,
    HUD_WORD_MAP_COMPASS, // the compass shows where Link and the chests are
    HUD_WORD_MAP_LINK_X,  // floats, map pixels in Hollow Root Keep, world X/Z elsewhere
    HUD_WORD_MAP_LINK_Y,
    HUD_WORD_MAP_LINK_YAW, // which way he faces, the game's angle
    HUD_WORD_MAP_START_X,  // where he came into the room, and facing which way
    HUD_WORD_MAP_START_Y,
    HUD_WORD_MAP_START_YAW,
    HUD_WORD_MAP_CHESTS_OPEN, // the scene's chest flags
    HUD_WORD_ARROW_ALPHA,     // the marker over what can be targeted, 0 when there isn't one
    HUD_WORD_ARROW_X,         // floats, its point, -1 to 1 across the 4:3 picture
    HUD_WORD_ARROW_Y,
    HUD_WORD_ARROW_HEIGHT,  // float, how tall it is in the same units, smaller further off
    HUD_WORD_ARROW_COLOR,   // 0xRRGGBB
    HUD_WORD_SHOP_CURSOR,   // the shop's cursor on a shelf item, 0 when there isn't one
    HUD_WORD_SHOP_CURSOR_X, // floats, its middle, -1 to 1 across the 4:3 picture
    HUD_WORD_SHOP_CURSOR_Y,
    HUD_WORD_SHOP_CURSOR_SIZE, // float, half its height in the same units
    HUD_WORD_SHOP_PROMPTS,     // the shop's stick prompts for looking along the shelves, bit 0 left and bit 1 right
    HUD_WORD_COUNT
};

#define HUD_NO_MAP 0xFFFFFFFF

enum TmlMinimapKind {
    HUD_MINIMAP_DUNGEON,
    HUD_MINIMAP_ROOM,
    HUD_MINIMAP_TERRAIN,
    HUD_MINIMAP_NONE,
};

enum TmlTargetKind {
    TARGET_NONE,
    TARGET_LOCKED, // locked on, nothing on C up
    TARGET_TALK,
    TARGET_INFO
};

DECLARE_FUNC(void, recomp_update_hud, u32* words);

// An item's ammo as a counter shows it (Tml_AmmoCount in hud.c): the count, and in the top half how it's drawn, or
// AMMO_NONE for an item that has none. The same for the HUD's C buttons and the pause menu's items.
#define AMMO_NONE 0xFFFFFFFF
#define AMMO_STATE_SHIFT 16
enum TmlAmmoState {
    AMMO_STATE_SOME,
    AMMO_STATE_FULL, // green
    AMMO_STATE_EMPTY // gray
};

#ifdef MIPS
struct PlayState;
u32 Tml_AmmoCount(s32 item);

// A shop's cursor over the shelf item and its stick prompts for looking along the shelves, drawn by the UI. The cursor
// is a 32 pixel square at z 1 around a point on the 320x240 screen, like EnOssan_DrawCursor's.
void Hud_ShopCursor(struct PlayState* play, f32 cursorX, f32 cursorY, f32 cursorZ, s32 drawCursor);
void Hud_ShopPrompts(struct PlayState* play, s32 left, s32 right);
#endif
