#pragma once

#include "patch_helpers.h"

// words sent to the UI each frame while a textbox is drawn
enum TmlTextboxWord {
    TEXTBOX_WORD_SHOWN,
    TEXTBOX_WORD_BOX_TYPE,
    TEXTBOX_WORD_POSITION, // 0 top, 1 middle, 2 bottom
    TEXTBOX_WORD_MSG_MODE,
    TEXTBOX_WORD_BUF, // address of msgBufDecoded
    TEXTBOX_WORD_LENGTH,
    TEXTBOX_WORD_DRAW_POS,
    TEXTBOX_WORD_CHOICE_INDEX,
    TEXTBOX_WORD_ICON, // TmlTextboxIcon
    TEXTBOX_WORD_TEXT_ALPHA,
    TEXTBOX_WORD_ITEM_TEX, // address of the item icon, 0 if none
    TEXTBOX_WORD_ITEM_SIZE,
    TEXTBOX_WORD_ITEM_ID,
    TEXTBOX_WORD_NOTES, // up to 8 ocarina notes, 4 bits each from the bottom, 0xF for none
    TEXTBOX_WORD_GHOST, // notes of the song to play back, same layout
    TEXTBOX_WORD_STAFF, // TmlStaffState
    TEXTBOX_WORD_COUNT
};

enum TmlStaffState {
    TML_STAFF_PLAYING,
    TML_STAFF_SUCCESS, // the song was right
    TML_STAFF_FAIL,    // it wasn't, the notes are about to fall
    TML_STAFF_DROP     // falling
};

enum TmlTextboxIcon { TML_ICON_NONE, TML_ICON_NEXT, TML_ICON_END, TML_ICON_CHOICE };

DECLARE_FUNC(void, recomp_update_textbox, u32* words);
DECLARE_FUNC(void, recomp_update_credits, s32 scene, u32 frame, s32 playing);
// the size of Font's msgBuf, so the most a fixed message can grow to
#define TML_MESSAGE_CAPACITY 1280

DECLARE_FUNC(u32, recomp_fix_message, u16 textId, s8 getItemId, u8* buf, u32 length);
