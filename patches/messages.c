#include "patches.h"
#include "game_hooks.h"
#include "scenes.h"
#include "textbox.h"

#include "array_count.h"
#include "message.h"
#include "play_state.h"
#include "player.h"
#include "save.h"

// TML's own message handling. The textboxes themselves are in textbox.c.

extern s16 sTextIsCredits;

// The credits start in their own copy of the woods, then go through the game's areas, each in its first cutscene layer
s32 Tml_InCredits(PlayState* play) {
    static s16 scenes[] = { SCENE_CLUCK_CLUCK_RANCH, SCENE_DEKU_ROAD,         SCENE_DEKU_GROVE, SCENE_MONKTOWN_VALLEY,
                            SCENE_KOKIRI_FOREST,     SCENE_DEEP_WOODS_GROTTO, SCENE_DEEP_WOODS };
    u32 i;

    if (play->sceneId == SCENE_CREDITS_WOODS) {
        return true;
    }
    if (gSaveContext.sceneLayer != SCENE_LAYER_CUTSCENE_FIRST) {
        return false;
    }
    for (i = 0; i < ARRAY_COUNT(scenes); i++) {
        if (play->sceneId == scenes[i]) {
            return true;
        }
    }
    return false;
}

// The credits are drawn by src/ui/ui_credits.cpp, timed by the cutscene frame of the credits scripts. Those are the
// first alternate header in each credits scene.
void Game_MessageDraw(PlayState* play) {
    const s32 creditsScript = gSaveContext.sceneLayer == SCENE_LAYER_CUTSCENE_FIRST &&
                              (play->csCtx.state == CS_STATE_RUN || play->csCtx.state == CS_STATE_RUN_UNSTOPPABLE);

    recomp_update_credits(creditsScript ? play->sceneId : -1, play->csCtx.curFrame, Tml_InCredits(play));
}

// Called in Message_OpenText once the message is loaded. Fixes TML's text colors and a typo, and puts the amount in
// the text of ammo Link holds up, see src/game/message_fixes.cpp.
void Tml_FixMessage(PlayState* play) {
    MessageContext* msgCtx = &play->msgCtx;
    Font* font = &msgCtx->font;
    Player* player = GET_PLAYER(play);

    if (sTextIsCredits) {
        return;
    }
    font->msgLength =
        recomp_fix_message(msgCtx->textId, player != NULL ? player->getItemId : GI_NONE, font->msgBuf, font->msgLength);
    msgCtx->msgLength = font->msgLength;
}
