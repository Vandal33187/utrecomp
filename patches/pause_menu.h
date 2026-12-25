#pragma once

#include "patch_helpers.h"

// The pause menu is drawn and run by the UI (src/ui/ui_pause.cpp), the game just stops updating while it's open.
// What the game sends it, as an array of words indexed by these.
enum TmlPauseWord {
    PAUSE_WORD_WORLD_MAP_POINTS, // WorldMapPointState, a byte each, 3 words
    // Dungeon Link is in, for its map. PAUSE_NO_DUNGEON outside one, and then the rest isn't set. Floors are the game's
    // 8 slots, 0 the highest.
    PAUSE_WORD_DUNGEON = PAUSE_WORD_WORLD_MAP_POINTS + 3, // dungeon scene, also in its boss room
    PAUSE_WORD_DUNGEON_ITEMS,                             // boss key, compass and map bits (DUNGEON_KEY_BOSS and on)
    PAUSE_WORD_LINK_FLOOR,
    PAUSE_WORD_LINK_ROOM,      // color of Link's room on the floor maps, PAUSE_NO_ROOM in the boss room
    PAUSE_WORD_BOSS_FLOOR,     // PAUSE_NO_FLOOR when the dungeon has no boss
    PAUSE_WORD_FLOORS_VISITED, // a bit each
    PAUSE_WORD_CHESTS_OPEN,    // scene chest flags, all set where no chests are shown
    PAUSE_WORD_FLOOR_IDS,      // FloorID, a byte each, 2 words, 0 where the dungeon has no floor
    PAUSE_WORD_FLOOR_ROOMS = PAUSE_WORD_FLOOR_IDS + 2, // visited room colors, 16 bits each, 4 words
    PAUSE_WORD_AMMO_STATES = PAUSE_WORD_FLOOR_ROOMS +
        4, // how each item slot's count is drawn (TmlAmmoState), 2 bits each
    PAUSE_WORD_COUNT
};

#define PAUSE_NO_DUNGEON 0xFFFFFFFF
#define PAUSE_NO_ROOM 0xFF
#define PAUSE_NO_FLOOR 0xFF

#define PAUSE_SAVE_CONTEXT_SIZE 0x1428

// menu commands for the game, one at a time in order: kind, then two arguments
#define PAUSE_COMMAND_WORDS 3
#define PAUSE_COMMAND_NONE 0
#define PAUSE_COMMAND_EQUIP 1 // an item slot onto C left, down or right (0 to 2)
#define PAUSE_COMMAND_SAVE 2
#define PAUSE_COMMAND_QUIT 3  // back to the title screen
#define PAUSE_COMMAND_CLOSE 4 // menu closed, world sound comes back

DECLARE_FUNC(void, recomp_update_pause, u32* words);
DECLARE_FUNC(void, recomp_get_pause_command, u32* words);
// requests the menu. The game stops updating if it opens, false if it's a bad moment.
DECLARE_FUNC(s32, recomp_open_pause_menu);
// whether a dialog (the quit prompt) or the settings opened in play are over the world, which keep its sound down
// like the menu does
DECLARE_FUNC(s32, recomp_dialog_open);

struct PlayState;
void Tml_PausePublish(struct PlayState* play);
// patches/hud.c, an item's ammo as its counter shows it (hud.h)
u32 Tml_AmmoCount(s32 item);
// The world behind the menu and dialogs is held still, see held_world.c. Whether it is this frame.
void Tml_HoldWorld(struct PlayState* play);
s32 Tml_WorldHeld(struct PlayState* play);
// Keeps the world quiet while a dialog is open. Runs every frame, frozen or not, since it has to see the dialog
// close.
void Tml_DialogSound(void);
// patches/autosave.c, from the pause check every frame
void Tml_AutosaveUpdate(struct PlayState* play, s32 canPause);
