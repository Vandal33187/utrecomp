#include "patches.h"
#include "pause_menu.h"
#include "hud.h"

#include "array_count.h"
#include "audio.h"
#include "controller.h"
#include "inventory.h"
#include "interface.h"
#include "map.h"
#include "pause.h"
#include "play_state.h"
#include "regs.h"
#include "save.h"
#include "scenes.h"
#include "sfx.h"
#include "sram.h"
#include "title_setup_state.h"

// The pause menu (src/ui/ui_pause.cpp) replaces the game's own, which never runs. While it's open the game update is
// skipped (tml.toml, Play_Update) and Tml_PauseTick runs instead, sending the menu the game state and running its
// commands.

// the UI reads the inventory out of gSaveContext by offset (src/game/tml_ram.h)
_Static_assert(sizeof(SaveContext) == PAUSE_SAVE_CONTEXT_SIZE, "SaveContext size");
// map points as 3 words
_Static_assert(WORLD_MAP_POINT_MAX == 12, "world map points");

void Play_SaveSceneFlags(PlayState* play);
// patches/messages.c
s32 Tml_InCredits(PlayState* play);

// TitleSetup_Init, in the opening game state's overlay. Taking its address in a patch doesn't link.
#define TITLE_SETUP_INIT ((GameStateFunc)0x80803CAC)

// The six places TML uses on the world map: the flag its intro cutscene sets, which the game's own menu went by, and
// its worldMapArea, whose bit in worldMapAreaData is set on arrival by any way in.
typedef struct {
    u8 introFlag;
    u8 area;
} WorldMapPlace;

static const WorldMapPlace sWorldMapPlaces[WORLD_MAP_POINT_MAX] = {
    [2] = { EVENTCHKINF_A3, 9 },  // Kokiri Forest
    [4] = { EVENTCHKINF_A5, 6 },  // Deep Woods
    [5] = { EVENTCHKINF_A7, 14 }, // Cluck Cluck Ranch
    [8] = { EVENTCHKINF_A6, 1 },  // Deku Road
    [9] = { EVENTCHKINF_A9, 10 }, // Monktown Valley
    [10] = { EVENTCHKINF_A8, 4 }, // Deku Grove
};

// The place Link is in, the one outside for houses and dungeons. A few scenes don't set an area.
static s32 world_map_here(PlayState* play) {
    s32 i;

    if (play->sceneId == SCENE_HOLLOW_ROOT_KEEP_BOSS || play->sceneId == SCENE_DEKU_SHOP) {
        return 10;
    }
    if (play->sceneId == SCENE_MONKTOWN_PASSAGE) {
        return 9;
    }
    for (i = 0; i < WORLD_MAP_POINT_MAX; i++) {
        if (sWorldMapPlaces[i].introFlag != 0 && sWorldMapPlaces[i].area == gSaveContext.worldMapArea) {
            return i;
        }
    }
    return -1;
}

// places Link has been to are shown, the one he's in is highlighted
static void world_map_points(PlayState* play, u8* points) {
    s32 here = world_map_here(play);
    s32 i;

    for (i = 0; i < WORLD_MAP_POINT_MAX; i++) {
        const WorldMapPlace* place = &sWorldMapPlaces[i];

        points[i] = WORLD_MAP_POINT_STATE_HIDE;
        if (i == here) {
            points[i] = WORLD_MAP_POINT_STATE_HIGHLIGHT;
        } else if (place->introFlag != 0 && (GET_EVENTCHKINF(place->introFlag) ||
                                             (gSaveContext.save.info.worldMapAreaData & (1 << place->area)))) {
            points[i] = WORLD_MAP_POINT_STATE_SHOW;
        }
    }
}

// bytes into words, the first in the top byte
static void pack_bytes(u32* words, const u8* bytes, s32 count) {
    s32 i;

    for (i = 0; i < count; i++) {
        if (i % 4 == 0) {
            words[i / 4] = 0;
        }
        words[i / 4] |= (u32)bytes[i] << (24 - (i % 4) * 8);
    }
}

// Dungeon map, what the game's dungeon map page showed. TML only has one, Hollow Root Keep, and its pause menu showed
// the map there and in the boss room.
static void dungeon_map(PlayState* play, u32* words) {
    s32 dungeon = gSaveContext.mapIndex;
    s32 boss_room = play->sceneId == SCENE_HOLLOW_ROOT_KEEP_BOSS;
    u8 ids[8];
    s32 floor;
    s32 i;

    if (play->sceneId != SCENE_HOLLOW_ROOT_KEEP && !boss_room) {
        words[PAUSE_WORD_DUNGEON] = PAUSE_NO_DUNGEON;
        return;
    }
    words[PAUSE_WORD_DUNGEON] = SCENE_HOLLOW_ROOT_KEEP;
    words[PAUSE_WORD_DUNGEON_ITEMS] = gSaveContext.save.info.inventory.dungeonItems[dungeon];
    words[PAUSE_WORD_LINK_FLOOR] = VREG(30);
    words[PAUSE_WORD_LINK_ROOM] = boss_room ? PAUSE_NO_ROOM : play->interfaceCtx.mapPaletteIndex;
    words[PAUSE_WORD_BOSS_FLOOR] =
        gMapData->skullFloorIconY[dungeon] != -99 ? gMapData->bossFloor[dungeon] : PAUSE_NO_FLOOR;
    words[PAUSE_WORD_FLOORS_VISITED] = gSaveContext.save.info.sceneFlags[dungeon].floors;
    // no chests in the boss room
    words[PAUSE_WORD_CHESTS_OPEN] = boss_room ? 0xFFFFFFFF : play->actorCtx.flags.chest;

    for (floor = 0; floor < 8; floor++) {
        u32 rooms = 0;

        ids[floor] = gMapData->floorID[dungeon][floor];
        for (i = 0; i < gMapData->maxPaletteCount[dungeon]; i++) {
            s32 room = gMapData->paletteRoom[dungeon][floor][i];

            if (room != 0xFF && (gSaveContext.save.info.sceneFlags[dungeon].rooms & (1 << room))) {
                rooms |= 1 << gMapData->roomPalette[dungeon][room];
            }
        }
        if (floor % 2 == 0) {
            words[PAUSE_WORD_FLOOR_ROOMS + floor / 2] = 0;
        }
        words[PAUSE_WORD_FLOOR_ROOMS + floor / 2] |= (rooms & 0xFFFF) << (floor % 2 == 0 ? 16 : 0);
    }
    pack_bytes(&words[PAUSE_WORD_FLOOR_IDS], ids, 8);
}

// what the menu needs: save data (read from memory), map points and the dungeon
static u32 ammo_states(void) {
    u32 states = 0;
    s32 slot;

    for (slot = 0; slot < 16; slot++) {
        u32 count = Tml_AmmoCount(gSaveContext.save.info.inventory.items[slot]);

        if (count != AMMO_NONE) {
            states |= (count >> AMMO_STATE_SHIFT) << (slot * 2);
        }
    }
    return states;
}

void Tml_PausePublish(PlayState* play) {
    static u32 sWords[PAUSE_WORD_COUNT];
    u8 points[WORLD_MAP_POINT_MAX];

    world_map_points(play, points);
    pack_bytes(&sWords[PAUSE_WORD_WORLD_MAP_POINTS], points, WORLD_MAP_POINT_MAX);
    dungeon_map(play, sWords);
    sWords[PAUSE_WORD_AMMO_STATES] = ammo_states();
    recomp_update_pause(sWords);
}

// Item onto a C button. If it's already on another button it swaps with what was here.
static void equip_item(PlayState* play, u32 slot, u32 button) {
    ItemEquips* equips = &gSaveContext.save.info.equips;
    u8 item;
    s32 other;

    if ((slot >= ARRAY_COUNT(gSaveContext.save.info.inventory.items)) || (button >= 3)) {
        return;
    }
    item = gSaveContext.save.info.inventory.items[slot];
    if (item == ITEM_NONE) {
        return;
    }

    for (other = 0; other < 3; other++) {
        if ((other != button) && (equips->cButtonSlots[other] == slot)) {
            equips->buttonItems[other + 1] = equips->buttonItems[button + 1];
            equips->cButtonSlots[other] = equips->cButtonSlots[button];
            if (equips->buttonItems[other + 1] != ITEM_NONE) {
                Interface_LoadItemIcon2(play, other + 1);
            }
        }
    }

    equips->buttonItems[button + 1] = item;
    equips->cButtonSlots[button] = slot;
    Interface_LoadItemIcon1(play, button + 1);
}

// saves like the game's save prompt
static void save_game(PlayState* play) {
    Play_SaveSceneFlags(play);
    gSaveContext.save.info.playerData.savedSceneId = play->sceneId;
    Sram_WriteSave(&play->sramCtx);
}

// Back to the title screen the way the game over "no" does it. A loaded save's spawn can walk Link in at the speed he
// last left an area with, which a fresh boot has at zero, so it's cleared too.
static void quit_to_title(PlayState* play) {
    gSaveContext.entranceSpeed = 0.0f;
    func_800F64E0(0);
    Audio_StopBgmAndFanfare(0);
    play->state.running = false;
    play->state.init = TITLE_SETUP_INIT;
    play->state.size = sizeof(TitleSetupState);
}

// runs in place of the game update every frame the menu is open
void Tml_PauseTick(PlayState* play) {
    u32 command[PAUSE_COMMAND_WORDS];
    s32 count = 0;

    Tml_HoldWorld(play);
    Tml_DialogSound();

    // limit, in case the menu never stops sending
    while (count++ < 16) {
        recomp_get_pause_command(command);
        if (command[0] == PAUSE_COMMAND_NONE) {
            break;
        }
        if (command[0] == PAUSE_COMMAND_EQUIP) {
            equip_item(play, command[1], command[2]);
        } else if (command[0] == PAUSE_COMMAND_SAVE) {
            save_game(play);
        } else if (command[0] == PAUSE_COMMAND_QUIT) {
            quit_to_title(play);
        } else if (command[0] == PAUSE_COMMAND_CLOSE) {
            // close sound, and world sound back
            func_800F64E0(0);
        }
    }

    Tml_PausePublish(play);
}

// The game's check for opening its pause menu. The menu is the UI's, so this requests it and the game stops updating
// while it's open (src/game/ui_bridge.cpp).
RECOMP_PATCH void KaleidoSetup_Update(PlayState* play) {
    PauseContext* pauseCtx = &play->pauseCtx;
    Input* input = &play->state.input[0];
    s32 canPause = false;

    if (!IS_PAUSED(pauseCtx) && play->gameOverCtx.state == GAMEOVER_INACTIVE &&
        play->transitionTrigger == TRANS_TRIGGER_OFF && play->transitionMode == TRANS_MODE_OFF &&
        gSaveContext.save.cutsceneIndex < CS_INDEX_0 && gSaveContext.nextCutsceneIndex < CS_INDEX_0 &&
        !Play_InCsMode(play) && play->shootingGalleryStatus <= 1 &&
        gSaveContext.magicState != MAGIC_STATE_STEP_CAPACITY && gSaveContext.magicState != MAGIC_STATE_FILL &&
        (play->sceneId != SCENE_BOMBCHU_BOWLING_ALLEY || !Flags_GetSwitch(play, 0x38))) {

        canPause = true;

        if (CHECK_BTN_ALL(input->press.button, BTN_START)) {
            if (!Tml_InCredits(play)) {
                Tml_PausePublish(play);
                if (recomp_open_pause_menu()) {
                    // window open sound, and the world goes quiet like under the game's own menu
                    func_800F64E0(1);
                }
            } else if (play->sceneId == SCENE_DEEP_WOODS) {
                // "The End" stays up for good, so once its cutscene is over Start goes back to the title
                quit_to_title(play);
            }
        }
    }

    Tml_AutosaveUpdate(play, canPause);
}
