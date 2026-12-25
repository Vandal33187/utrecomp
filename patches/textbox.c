#include "patches.h"
#include "game_hooks.h"
#include "textbox.h"
#include "transform_ids.h"

#include "gfx.h"
#include "gfxalloc.h"
#include "interface.h"
#include "item.h"
#include "message.h"
#include "message_data_fmt.h"
#include "ocarina.h"
#include "play_state.h"
#include "regs.h"
#include "save.h"
#include "sfx.h"
#include "z_math.h"

// Textboxes open by stretching a texture rectangle, which can't be interpolated. Draw them as a quad with a matrix
// instead. The covered texels stay the same as the box grows, so only the matrix changes between frames.

// parameter_static
#define OCARINA_TREBLE_CLEF_TEX 0x02002E40

// from message_data_static.h, which needs generated assets
#define TEXTBOX_TYPE_BLUE 2
#define TEXTBOX_TYPE_OCARINA 3
#define TEXTBOX_TYPE_NONE_NO_SHADOW 5

extern s16 sTextIsCredits;
extern u8 sOcarinaButtonIndexBuf[12];

#if DEBUG_FEATURES
void Message_DrawDebugVariableChanged(s16* var, GraphicsContext* gfxCtx);
void Message_DrawDebugText(PlayState* play, Gfx** p);
#endif
void Message_DrawMain(PlayState* play, Gfx** p);

// Set while the current textbox is drawn by src/ui/ui_textbox.cpp. The game still runs all its message code, the
// functions below just skip the graphics.
static s32 sTmlTextbox = false;
static s32 sTmlIconShown = false;
static s32 sTmlItemId = -1;
// box after playing a song
static s32 sTmlSongPlayed = false;
// box for playing, teaching and demonstrating songs, with the staff
static s32 sTmlOcarina = false;
// whether last frame showed a box
static s32 sTmlWasShown = false;

RECOMP_PATCH void Message_DrawTextBox(PlayState* play, Gfx** p) {
    MessageContext* msgCtx = &play->msgCtx;
    Gfx* gfx = *p;
    s32 texS;
    s32 texT;
    Vtx* vtx;
    Mtx* model;
    Mtx* ortho;

    if (sTmlTextbox) {
        return;
    }

    gDPPipeSync(gfx++);
    gDPSetPrimColor(gfx++, 0, 0, msgCtx->textboxColorRed, msgCtx->textboxColorGreen, msgCtx->textboxColorBlue,
                    msgCtx->textboxColorAlphaCurrent);

    if (!msgCtx->textBoxType || msgCtx->textBoxType == TEXTBOX_TYPE_BLUE) {
        gDPLoadTextureBlock_4b(gfx++, msgCtx->textboxSegment, G_IM_FMT_I, 128, 64, 0, G_TX_MIRROR, G_TX_NOMIRROR, 7, 0,
                               G_TX_NOLOD, G_TX_NOLOD);
    } else {
        if (msgCtx->textBoxType == TEXTBOX_TYPE_OCARINA) {
            gDPSetEnvColor(gfx++, 0, 0, 0, 255);
        } else {
            gDPSetEnvColor(gfx++, 50, 20, 0, 255);
        }

        gDPLoadTextureBlock_4b(gfx++, msgCtx->textboxSegment, G_IM_FMT_IA, 128, 64, 0, G_TX_MIRROR, G_TX_MIRROR, 7, 0,
                               G_TX_NOLOD, G_TX_NOLOD);
    }

    // texels the rectangle would have covered
    texS = (R_TEXTBOX_WIDTH * (R_TEXTBOX_TEXWIDTH << 1)) >> 10;
    texT = (R_TEXTBOX_HEIGHT * (R_TEXTBOX_TEXHEIGHT << 1)) >> 10;

    vtx = GRAPH_ALLOC(play->state.gfxCtx, sizeof(Vtx[4]));
    vtx[0] = (Vtx){ { { 0, 0, 0 }, 0, { 0, 0 }, { 0, 0, 0, 0xFF } } };
    vtx[1] = (Vtx){ { { 1, 0, 0 }, 0, { texS << 5, 0 }, { 0, 0, 0, 0xFF } } };
    vtx[2] = (Vtx){ { { 0, 1, 0 }, 0, { 0, texT << 5 }, { 0, 0, 0, 0xFF } } };
    vtx[3] = (Vtx){ { { 1, 1, 0 }, 0, { texS << 5, texT << 5 }, { 0, 0, 0, 0xFF } } };

    model = GRAPH_ALLOC(play->state.gfxCtx, sizeof(Mtx));
    {
        f32 mf[4][4] = {
            { R_TEXTBOX_WIDTH, 0.0f, 0.0f, 0.0f },
            { 0.0f, R_TEXTBOX_HEIGHT, 0.0f, 0.0f },
            { 0.0f, 0.0f, 1.0f, 0.0f },
            { R_TEXTBOX_X, R_TEXTBOX_Y, 0.0f, 1.0f },
        };
        guMtxF2L(mf, model);
    }
    ortho = GRAPH_ALLOC(play->state.gfxCtx, sizeof(Mtx));
    guOrtho(ortho, 0.0f, SCREEN_WIDTH, SCREEN_HEIGHT, 0.0f, -1.0f, 1.0f, 1.0f);

    gEXPushProjectionMatrix(gfx++);
    gEXPushGeometryMode(gfx++);
    gEXPushOtherMode(gfx++);
    gEXMatrixGroupSimple(gfx++, TEXTBOX_PROJECTION_ID, G_EX_PUSH, G_MTX_PROJECTION, G_EX_COMPONENT_INTERPOLATE,
                         G_EX_COMPONENT_INTERPOLATE, G_EX_COMPONENT_INTERPOLATE, G_EX_COMPONENT_INTERPOLATE,
                         G_EX_COMPONENT_INTERPOLATE, G_EX_ORDER_LINEAR, G_EX_EDIT_NONE);
    gEXMatrixGroupSimple(gfx++, TEXTBOX_TRANSFORM_ID, G_EX_PUSH, G_MTX_MODELVIEW, G_EX_COMPONENT_INTERPOLATE,
                         G_EX_COMPONENT_INTERPOLATE, G_EX_COMPONENT_INTERPOLATE, G_EX_COMPONENT_INTERPOLATE,
                         G_EX_COMPONENT_INTERPOLATE, G_EX_ORDER_LINEAR, G_EX_EDIT_NONE);

    gSPLoadGeometryMode(gfx++, 0);
    gSPTexture(gfx++, 0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_ON);
    gSPMatrix(gfx++, ortho, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_PROJECTION);
    gSPMatrix(gfx++, model, G_MTX_PUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
    gSPVertex(gfx++, vtx, 4, 0);

    // the texture doesn't look right with bilinear filtering on tris
    gDPSetTextureFilter(gfx++, G_TF_POINT);
    gDPSetTexturePersp(gfx++, G_TP_PERSP);
    gSP2Triangles(gfx++, 0, 1, 3, 0, 0, 3, 2, 0);

    gSPPopMatrix(gfx++, G_MTX_MODELVIEW);
    gEXPopMatrixGroup(gfx++, G_MTX_MODELVIEW);
    gEXPopMatrixGroup(gfx++, G_MTX_PROJECTION);
    gEXPopProjectionMatrix(gfx++);
    gEXPopGeometryMode(gfx++);
    gEXPopOtherMode(gfx++);

    if (msgCtx->textBoxType == TEXTBOX_TYPE_OCARINA) {
        gDPPipeSync(gfx++);
        gDPSetCombineLERP(gfx++, 1, 0, PRIMITIVE, 0, TEXEL0, 0, PRIMITIVE, 0, 1, 0, PRIMITIVE, 0, TEXEL0, 0, PRIMITIVE,
                          0);
        gDPSetPrimColor(gfx++, 0, 0, 255, 100, 0, 255);
        gDPLoadTextureBlock_4b(gfx++, OCARINA_TREBLE_CLEF_TEX, G_IM_FMT_I, 16, 32, 0, G_TX_MIRROR, G_TX_MIRROR,
                               G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);
        gSPTextureRectangle(gfx++, R_TEXTBOX_CLEF_XPOS << 2, R_TEXTBOX_CLEF_YPOS << 2, (R_TEXTBOX_CLEF_XPOS + 16) << 2,
                            (R_TEXTBOX_CLEF_YPOS + 32) << 2, G_TX_RENDERTILE, 0, 0, 1 << 10, 1 << 10);
    }

    *p = gfx;
}

RECOMP_PATCH void Message_DrawTextChar(PlayState* play, void* textureImage, Gfx** p) {
    MessageContext* msgCtx = &play->msgCtx;
    Gfx* gfx = *p;
    s16 x = msgCtx->textPosX;
    s16 y = msgCtx->textPosY;
    s32 charTexSize;
    s32 charTexScale;

    // The credits overlay has its own timing. Keep running the native message state machine.
    if (sTmlTextbox || sTextIsCredits) {
        return;
    }

    gDPPipeSync(gfx++);

    charTexSize = (R_TEXT_CHAR_SCALE / 100.0f) * 16.0f;
    charTexScale = 1024.0f / (R_TEXT_CHAR_SCALE / 100.0f);

    gDPLoadTextureBlock_4b(gfx++, textureImage, G_IM_FMT_I, FONT_CHAR_TEX_WIDTH, FONT_CHAR_TEX_HEIGHT, 0,
                           G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD,
                           G_TX_NOLOD);

    // drop shadow
    if (msgCtx->textBoxType != TEXTBOX_TYPE_NONE_NO_SHADOW) {
        gDPSetPrimColor(gfx++, 0, 0, 0, 0, 0, msgCtx->textColorAlpha);
        gSPTextureRectangle(gfx++, (x + R_TEXT_DROP_SHADOW_OFFSET) << 2, (y + R_TEXT_DROP_SHADOW_OFFSET) << 2,
                            (x + R_TEXT_DROP_SHADOW_OFFSET + charTexSize) << 2,
                            (y + R_TEXT_DROP_SHADOW_OFFSET + charTexSize) << 2, G_TX_RENDERTILE, 0, 0, charTexScale,
                            charTexScale);
    }

    gDPPipeSync(gfx++);
    gDPSetPrimColor(gfx++, 0, 0, msgCtx->textColorR, msgCtx->textColorG, msgCtx->textColorB, msgCtx->textColorAlpha);
    gSPTextureRectangle(gfx++, x << 2, y << 2, (x + charTexSize) << 2, (y + charTexSize) << 2, G_TX_RENDERTILE, 0, 0,
                        charTexScale, charTexScale);
    *p = gfx;
}

// blue on N64, green on GameCube
#if !PLATFORM_GC
#define OCARINA_ICON_PRIM_1_R 0
#define OCARINA_ICON_PRIM_1_G 80
#define OCARINA_ICON_PRIM_1_B 200
#define OCARINA_ICON_PRIM_2_R 50
#define OCARINA_ICON_PRIM_2_G 130
#define OCARINA_ICON_PRIM_2_B 255
#define OCARINA_ICON_ENV_1_R 0
#define OCARINA_ICON_ENV_1_G 0
#define OCARINA_ICON_ENV_1_B 0
#define OCARINA_ICON_ENV_2_R 0
#define OCARINA_ICON_ENV_2_G 130
#define OCARINA_ICON_ENV_2_B 255
#else
#define OCARINA_ICON_PRIM_1_R 0
#define OCARINA_ICON_PRIM_1_G 200
#define OCARINA_ICON_PRIM_1_B 80
#define OCARINA_ICON_PRIM_2_R 50
#define OCARINA_ICON_PRIM_2_G 255
#define OCARINA_ICON_PRIM_2_B 130
#define OCARINA_ICON_ENV_1_R 0
#define OCARINA_ICON_ENV_1_G 0
#define OCARINA_ICON_ENV_1_B 0
#define OCARINA_ICON_ENV_2_R 0
#define OCARINA_ICON_ENV_2_G 255
#define OCARINA_ICON_ENV_2_B 130
#endif

RECOMP_PATCH void Message_DrawTextboxIcon(PlayState* play, Gfx** p, s16 x, s16 y) {
    static s16 sIconPrimColors[][3] = {
        { OCARINA_ICON_PRIM_1_R, OCARINA_ICON_PRIM_1_G, OCARINA_ICON_PRIM_1_B },
        { OCARINA_ICON_PRIM_2_R, OCARINA_ICON_PRIM_2_G, OCARINA_ICON_PRIM_2_B },
    };
    static s16 sIconEnvColors[][3] = {
        { OCARINA_ICON_ENV_1_R, OCARINA_ICON_ENV_1_G, OCARINA_ICON_ENV_1_B },
        { OCARINA_ICON_ENV_2_R, OCARINA_ICON_ENV_2_G, OCARINA_ICON_ENV_2_B },
    };
    static s16 sIconPrimR = OCARINA_ICON_PRIM_1_R;
    static s16 sIconPrimG = OCARINA_ICON_PRIM_1_G;
    static s16 sIconPrimB = OCARINA_ICON_PRIM_1_B;
    static s16 sIconFlashTimer = 12;
    static s16 sIconFlashColorIdx = 0;
    static s16 sIconEnvR = 0;
    static s16 sIconEnvG = 0;
    static s16 sIconEnvB = 0;
    MessageContext* msgCtx = &play->msgCtx;
    Font* font = &msgCtx->font;
    Gfx* gfx = *p;
    s16 primR;
    s16 primG;
    s16 primB;
    s16 envR;
    s16 envG;
    s16 envB;
    u8* iconTexture = font->iconBuf;
    s32 charTexSize;
    s32 charTexScale;

    if (sTextIsCredits) {
        return;
    }

    if (sTmlTextbox) {
        sTmlIconShown = true;
        msgCtx->stateTimer++;
        return;
    }

    primR = (ABS(sIconPrimR - sIconPrimColors[sIconFlashColorIdx][0])) / sIconFlashTimer;
    primG = (ABS(sIconPrimG - sIconPrimColors[sIconFlashColorIdx][1])) / sIconFlashTimer;
    primB = (ABS(sIconPrimB - sIconPrimColors[sIconFlashColorIdx][2])) / sIconFlashTimer;

    if (sIconPrimR >= sIconPrimColors[sIconFlashColorIdx][0]) {
        sIconPrimR -= primR;
    } else {
        sIconPrimR += primR;
    }

    if (sIconPrimG >= sIconPrimColors[sIconFlashColorIdx][1]) {
        sIconPrimG -= primG;
    } else {
        sIconPrimG += primG;
    }

    if (sIconPrimB >= sIconPrimColors[sIconFlashColorIdx][2]) {
        sIconPrimB -= primB;
    } else {
        sIconPrimB += primB;
    }

    envR = (ABS(sIconEnvR - sIconEnvColors[sIconFlashColorIdx][0])) / sIconFlashTimer;
    envG = (ABS(sIconEnvG - sIconEnvColors[sIconFlashColorIdx][1])) / sIconFlashTimer;
    envB = (ABS(sIconEnvB - sIconEnvColors[sIconFlashColorIdx][2])) / sIconFlashTimer;

    if (sIconEnvR >= sIconEnvColors[sIconFlashColorIdx][0]) {
        sIconEnvR -= envR;
    } else {
        sIconEnvR += envR;
    }

    if (sIconEnvG >= sIconEnvColors[sIconFlashColorIdx][1]) {
        sIconEnvG -= envG;
    } else {
        sIconEnvG += envG;
    }

    if (sIconEnvB >= sIconEnvColors[sIconFlashColorIdx][2]) {
        sIconEnvB -= envB;
    } else {
        sIconEnvB += envB;
    }

    sIconFlashTimer--;

    if (sIconFlashTimer == 0) {
        sIconPrimR = sIconPrimColors[sIconFlashColorIdx][0];
        sIconPrimG = sIconPrimColors[sIconFlashColorIdx][1];
        sIconPrimB = sIconPrimColors[sIconFlashColorIdx][2];
        sIconEnvR = sIconEnvColors[sIconFlashColorIdx][0];
        sIconEnvG = sIconEnvColors[sIconFlashColorIdx][1];
        sIconEnvB = sIconEnvColors[sIconFlashColorIdx][2];
        sIconFlashTimer = 12;
        sIconFlashColorIdx ^= 1;
    }

    gDPPipeSync(gfx++);

    gDPSetCombineLERP(gfx++, PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0, PRIMITIVE,
                      ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0);

    gDPSetPrimColor(gfx++, 0, 0, sIconPrimR, sIconPrimG, sIconPrimB, 255);
    gDPSetEnvColor(gfx++, sIconEnvR, sIconEnvG, sIconEnvB, 255);

    gDPLoadTextureBlock_4b(gfx++, iconTexture, G_IM_FMT_I, FONT_CHAR_TEX_WIDTH, FONT_CHAR_TEX_HEIGHT, 0,
                           G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD,
                           G_TX_NOLOD);

    charTexSize = 16.0f * ((f32)R_TEXT_CHAR_SCALE / 100.0f);
    charTexScale = 1024.0f / ((f32)R_TEXT_CHAR_SCALE / 100.0f);

    gSPTextureRectangle(gfx++, x << 2, y << 2, (x + charTexSize) << 2, (y + charTexSize) << 2, G_TX_RENDERTILE, 0, 0,
                        charTexScale, charTexScale);

    msgCtx->stateTimer++;

    *p = gfx;
}

RECOMP_PATCH u16 Message_DrawItemIcon(PlayState* play, u16 itemId, Gfx** p, u16 i) {
    Gfx* gfx = *p;
    MessageContext* msgCtx = &play->msgCtx;

    if (msgCtx->msgMode == MSGMODE_TEXT_DISPLAYING) {
        SFX_PLAY_CENTERED(NA_SE_NONE);
    }

    if (!sTmlTextbox) {
        gDPPipeSync(gfx++);
        gDPSetCombineMode(gfx++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
        gDPSetPrimColor(gfx++, 0, 0, 255, 255, 255, msgCtx->textColorAlpha);

        if (itemId >= ITEM_MEDALLION_FOREST) {
            gDPLoadTextureBlock(gfx++, msgCtx->textboxSegment + MESSAGE_STATIC_TEX_SIZE, G_IM_FMT_RGBA, G_IM_SIZ_32b,
                                QUEST_ICON_WIDTH, QUEST_ICON_HEIGHT, 0, G_TX_NOMIRROR | G_TX_WRAP,
                                G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);
        } else {
            gDPLoadTextureBlock(gfx++, msgCtx->textboxSegment + MESSAGE_STATIC_TEX_SIZE, G_IM_FMT_RGBA, G_IM_SIZ_32b,
                                ITEM_ICON_WIDTH, ITEM_ICON_HEIGHT, 0, G_TX_NOMIRROR | G_TX_WRAP,
                                G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);
        }
        gSPTextureRectangle(gfx++, (msgCtx->textPosX + R_TEXTBOX_ICON_XPOS) << 2, R_TEXTBOX_ICON_YPOS << 2,
                            (msgCtx->textPosX + R_TEXTBOX_ICON_XPOS + R_TEXTBOX_ICON_DIMENSION) << 2,
                            (R_TEXTBOX_ICON_YPOS + R_TEXTBOX_ICON_DIMENSION) << 2, G_TX_RENDERTILE, 0, 0, 1 << 10,
                            1 << 10);
        gDPPipeSync(gfx++);
        gDPSetCombineLERP(gfx++, 0, 0, 0, PRIMITIVE, TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0, PRIMITIVE, TEXEL0, 0, PRIMITIVE,
                          0);
    }

    msgCtx->textPosX += 32;

    i++;
    *p = gfx;

    return i;
}

// Whether the new textbox can show the current page. Free play, the frogs and the unused background images are
// still drawn by the game.
static s32 textbox_handles(PlayState* play) {
    MessageContext* msgCtx = &play->msgCtx;
    s32 i;

    sTmlItemId = -1;
    sTmlSongPlayed = false;
    sTmlOcarina = false;
    if (msgCtx->msgLength == 0 || sTextIsCredits) {
        return false;
    }
    if (msgCtx->textBoxType == TEXTBOX_TYPE_OCARINA && msgCtx->msgMode >= MSGMODE_SONG_PLAYED &&
        msgCtx->msgMode <= MSGMODE_SONG_PLAYED_ACT) {
        sTmlSongPlayed = true;
        return true;
    }
    // from the song request message (which ends in the code that starts the ocarina) to the end of playing
    if (msgCtx->textBoxType == TEXTBOX_TYPE_OCARINA && msgCtx->msgMode >= MSGMODE_TEXT_START &&
        msgCtx->msgMode <= MSGMODE_FROGS_WAITING && msgCtx->ocarinaAction != OCARINA_ACTION_FROGS) {
        sTmlOcarina = true;
        return true;
    }
    if (msgCtx->textBoxType > TEXTBOX_TYPE_NONE_NO_SHADOW || msgCtx->textBoxType == TEXTBOX_TYPE_OCARINA) {
        return false;
    }
    if (msgCtx->msgMode >= MSGMODE_OCARINA_STARTING && msgCtx->msgMode < MSGMODE_TEXT_AWAIT_NEXT) {
        return false;
    }

    // no switch here, recomp doesn't pick up the jump table clang makes for it
    for (i = 0; i < msgCtx->decodedTextLen; i++) {
        u8 c = msgCtx->msgBufDecoded[i];

        if (c == MESSAGE_OCARINA || c == MESSAGE_BACKGROUND) {
            return false;
        } else if (c == MESSAGE_ITEM_ICON) {
            sTmlItemId = msgCtx->msgBufDecoded[i + 1];
            i++;
        } else if (c == MESSAGE_COLOR || c == MESSAGE_SHIFT || c == MESSAGE_TEXT_SPEED || c == MESSAGE_FADE ||
                   c == MESSAGE_BOX_BREAK_DELAYED) {
            i++;
        } else if (c == MESSAGE_FADE2 || c == MESSAGE_SFX || c == MESSAGE_TEXTID) {
            i += 2;
        }
    }
    return true;
}

// Staff state while playing, teaching and demonstrating songs: the notes, the song to play back and the note
// state, from the same state the game draws them with.
static void textbox_staff(PlayState* play, u32* words) {
    MessageContext* msgCtx = &play->msgCtx;
    u32 notes = 0xFFFFFFFF;
    u32 ghost = 0xFFFFFFFF;
    s32 mode = msgCtx->msgMode;
    s32 i;

    words[TEXTBOX_WORD_POSITION] = 2;
    // the game draws no notes for free play, or before the scarecrow's and memory game's first notes
    if (mode >= MSGMODE_OCARINA_PLAYING && mode < MSGMODE_TEXT_AWAIT_NEXT &&
        msgCtx->ocarinaAction != OCARINA_ACTION_FREE_PLAY && msgCtx->ocarinaAction != OCARINA_ACTION_CHECK_NOWARP &&
        mode != MSGMODE_SCARECROW_LONG_RECORDING_START && mode != MSGMODE_MEMORY_GAME_START) {
        for (i = 0; i < 8 && sOcarinaButtonIndexBuf[i] <= OCARINA_BTN_C_UP; i++) {
            notes &= ~(0xFu << (i * 4));
            notes |= (u32)sOcarinaButtonIndexBuf[i] << (i * 4);
        }
        if (mode == MSGMODE_SONG_PLAYBACK) {
            OcarinaSongButtons* song = &gOcarinaSongButtons[msgCtx->ocarinaAction - OCARINA_ACTION_PLAYBACK_MINUET];

            for (i = 0; i < 8 && i < song->numButtons; i++) {
                ghost &= ~(0xFu << (i * 4));
                ghost |= (u32)song->buttonsIndex[i] << (i * 4);
            }
        }
    }
    words[TEXTBOX_WORD_NOTES] = notes;
    words[TEXTBOX_WORD_GHOST] = ghost;

    if (mode == MSGMODE_OCARINA_CORRECT_PLAYBACK || mode == MSGMODE_SONG_PLAYBACK_SUCCESS ||
        mode == MSGMODE_SCARECROW_SPAWN_RECORDING_DONE) {
        words[TEXTBOX_WORD_STAFF] = TML_STAFF_SUCCESS;
    } else if (mode == MSGMODE_OCARINA_FAIL || mode == MSGMODE_SONG_PLAYBACK_FAIL) {
        words[TEXTBOX_WORD_STAFF] = TML_STAFF_FAIL;
    } else if (mode == MSGMODE_OCARINA_NOTES_DROP || mode == MSGMODE_SONG_PLAYBACK_NOTES_DROP) {
        words[TEXTBOX_WORD_STAFF] = TML_STAFF_DROP;
    }
}

RECOMP_PATCH void Message_Draw(PlayState* play) {
    static u32 sWords[TEXTBOX_WORD_COUNT];
    static u32 sNotes = 0xFFFFFFFF;
    MessageContext* msgCtx = &play->msgCtx;
    Gfx* plusOne;
    Gfx* mainStart;
    Gfx* polyOpaP;
#if DEBUG_FEATURES
    s16 watchVar;
#endif
    u16 drawPos;
    s32 shown;
    s32 i;

    Game_MessageDraw(play);

    OPEN_DISPS(play->state.gfxCtx, "../z_message_PAL.c", 3554);

#if DEBUG_FEATURES
    watchVar = gSaveContext.save.info.scarecrowLongSongSet;
    Message_DrawDebugVariableChanged(&watchVar, play->state.gfxCtx);
    if (BREG(0) != 0 && play->msgCtx.textId != 0) {
        plusOne = Gfx_Open(polyOpaP = POLY_OPA_DISP);
        gSPDisplayList(OVERLAY_DISP++, plusOne);
        Message_DrawDebugText(play, &plusOne);
        gSPEndDisplayList(plusOne++);
        Gfx_Close(polyOpaP, plusOne);
        POLY_OPA_DISP = plusOne;
    }
#endif

    sTmlTextbox = textbox_handles(play);
    sTmlIconShown = false;
    // what's drawn this frame, Message_DrawText advances it for the next one
    drawPos = msgCtx->textDrawPos;

    plusOne = Gfx_Open(polyOpaP = POLY_OPA_DISP);
    gSPDisplayList(OVERLAY_DISP++, plusOne);
    mainStart = plusOne;
    Message_DrawMain(play, &plusOne);
    if (sTmlSongPlayed || sTmlOcarina) {
        // staff notes are drawn in here too, not through a function that could skip them
        plusOne = mainStart;
    }
    gSPEndDisplayList(plusOne++);
    Gfx_Close(polyOpaP, plusOne);
    POLY_OPA_DISP = plusOne;
    CLOSE_DISPS(play->state.gfxCtx, "../z_message_PAL.c", 3582);

    shown = sTmlTextbox && msgCtx->msgLength != 0 && msgCtx->ocarinaAction != OCARINA_ACTION_FROGS &&
            msgCtx->msgMode != MSGMODE_SONG_PLAYED_ACT && msgCtx->msgMode >= MSGMODE_TEXT_BOX_GROWING &&
            msgCtx->msgMode < MSGMODE_TEXT_CLOSING;
    // While a new box is growing the buffers still contain the last message, it isn't decoded until the box is done.
    // Wait for that, or it would open at the size of the previous message. A box that's already open keeps going through
    // the next page.
    if (shown && !sTmlWasShown && msgCtx->msgMode < MSGMODE_TEXT_DISPLAYING) {
        shown = false;
    }
    sTmlWasShown = shown;
    sWords[TEXTBOX_WORD_SHOWN] = shown;
    if (shown) {
        u8 icon = TML_ICON_NONE;

        if (sTmlIconShown) {
            if (msgCtx->textboxEndType == TEXTBOX_ENDTYPE_2_CHOICE ||
                msgCtx->textboxEndType == TEXTBOX_ENDTYPE_3_CHOICE) {
                icon = TML_ICON_CHOICE;
            } else if (msgCtx->msgMode == MSGMODE_TEXT_DONE && msgCtx->textboxEndType == TEXTBOX_ENDTYPE_DEFAULT) {
                icon = TML_ICON_END;
            } else {
                icon = TML_ICON_NEXT;
            }
        }

        sWords[TEXTBOX_WORD_BOX_TYPE] = msgCtx->textBoxType;
        sWords[TEXTBOX_WORD_POSITION] = R_TEXTBOX_Y_TARGET < 64 ? 0 : R_TEXTBOX_Y_TARGET < 116 ? 1 : 2;
        sWords[TEXTBOX_WORD_MSG_MODE] = msgCtx->msgMode;
        sWords[TEXTBOX_WORD_BUF] = (u32)msgCtx->msgBufDecoded;
        sWords[TEXTBOX_WORD_LENGTH] = msgCtx->decodedTextLen;
        sWords[TEXTBOX_WORD_NOTES] = 0xFFFFFFFF;
        sWords[TEXTBOX_WORD_GHOST] = 0xFFFFFFFF;
        sWords[TEXTBOX_WORD_STAFF] = TML_STAFF_PLAYING;
        if (sTmlOcarina) {
            textbox_staff(play, sWords);
        }
        if (sTmlSongPlayed) {
            // before "You played..." the box contains an empty message, but the old one is still decoded
            if (msgCtx->textId < 0x893 || msgCtx->textId > 0x89F) {
                sWords[TEXTBOX_WORD_LENGTH] = 0;
            }
            sWords[TEXTBOX_WORD_POSITION] = 2;
            // same notes the game would show, kept while the box closes
            if (msgCtx->msgMode != MSGMODE_SONG_PLAYED_ACT_BEGIN) {
                sNotes = 0xFFFFFFFF;
                if (msgCtx->msgMode < MSGMODE_TEXT_AWAIT_NEXT && msgCtx->ocarinaAction != OCARINA_ACTION_FREE_PLAY &&
                    msgCtx->ocarinaAction != OCARINA_ACTION_CHECK_NOWARP) {
                    for (i = 0; i < 8 && sOcarinaButtonIndexBuf[i] <= OCARINA_BTN_C_UP; i++) {
                        sNotes &= ~(0xFu << (i * 4));
                        sNotes |= (u32)sOcarinaButtonIndexBuf[i] << (i * 4);
                    }
                }
            }
            sWords[TEXTBOX_WORD_NOTES] = sNotes;
        }
        sWords[TEXTBOX_WORD_DRAW_POS] = msgCtx->msgMode >= MSGMODE_TEXT_CONTINUING ? drawPos : 0;
        sWords[TEXTBOX_WORD_CHOICE_INDEX] = msgCtx->choiceIndex;
        sWords[TEXTBOX_WORD_ICON] = icon;
        sWords[TEXTBOX_WORD_TEXT_ALPHA] = CLAMP(msgCtx->textColorAlpha, 0, 255);
        if (sTmlItemId >= 0) {
            sWords[TEXTBOX_WORD_ITEM_TEX] = (u32)(msgCtx->textboxSegment + MESSAGE_STATIC_TEX_SIZE);
            sWords[TEXTBOX_WORD_ITEM_SIZE] = sTmlItemId >= ITEM_MEDALLION_FOREST ? QUEST_ICON_WIDTH : ITEM_ICON_WIDTH;
            sWords[TEXTBOX_WORD_ITEM_ID] = sTmlItemId;
        } else {
            sWords[TEXTBOX_WORD_ITEM_TEX] = 0;
            sWords[TEXTBOX_WORD_ITEM_SIZE] = 0;
        }
    }
    recomp_update_textbox(sWords);
}
