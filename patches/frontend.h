#pragma once

#include "patch_helpers.h"

// words sent to the UI each frame during the title scene and file select
enum TmlFrontendWord {
    FE_WORD_READY,   // title scene is up and saves have been read
    FE_WORD_LOADING, // a file was picked and the game is starting
    FE_WORD_SLOT_BASE,
};

// words sent for each of the three save files
enum TmlFrontendSlotWord {
    FE_SLOT_OCCUPIED,
    FE_SLOT_NAME0, // the game's name characters, 4 per word
    FE_SLOT_NAME1,
    FE_SLOT_HEALTH_CAP, // 16 per heart
    FE_SLOT_HEALTH,
    FE_SLOT_DEATHS,
    FE_SLOT_RUPEES,
    FE_SLOT_SCENE, // save location
    FE_SLOT_WORDS,
};

#define FE_WORD_COUNT (FE_WORD_SLOT_BASE + 3 * FE_SLOT_WORDS)

// UI request, [sequence, kind, a, b, name0, name1]
enum TmlFrontendRequestKind {
    FE_REQ_NONE,
    FE_REQ_LOAD,  // a: file
    FE_REQ_NEW,   // a: file, the name in the last two words
    FE_REQ_COPY,  // a: from, b: to
    FE_REQ_ERASE, // a: file
    FE_REQ_WORDS = 6,
};

DECLARE_FUNC(void, recomp_update_frontend, u32* words);
// title scene view and projection as MtxF, for the light the UI draws over it
DECLARE_FUNC(void, recomp_set_title_view, f32* matrix);
// title music offset in the ROM and its size, 0 if it couldn't be built
DECLARE_FUNC(void, recomp_get_title_music, u32* out);
DECLARE_FUNC(void, recomp_get_frontend_request, u32* words);
