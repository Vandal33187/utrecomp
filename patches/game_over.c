#include "patches.h"

#include "array_count.h"
#include "audio.h"
#include "game_over.h"
#include "play_state.h"
#include "rumble.h"
#include "save.h"
#include "scene.h"
#include "seqcmd.h"
#include "sequence.h"
#include "transition.h"

// Game over like Majora's Mask: no Continue or Save menu, Link starts again where he entered once his
// death and the Game Over jingle are done. GameOver_Update still does the cleanup before that and fairy revivals.
// Called at the start of GameOver_Update (tml.toml).

extern s16 sGameOverTimer;

s32 Tml_RespawnAfterDeath(PlayState* play) {
    // Keep this as table reads. The patch recompiler can't resolve the jump table clang emits otherwise.
    static const volatile s16 bossEntrances[][2] = {
        { ENTR_DEKU_TREE_BOSS_0, ENTR_DEKU_TREE_0 },         { ENTR_DODONGOS_CAVERN_BOSS_0, ENTR_DODONGOS_CAVERN_0 },
        { ENTR_JABU_JABU_BOSS_0, ENTR_JABU_JABU_0 },         { ENTR_FOREST_TEMPLE_BOSS_0, ENTR_FOREST_TEMPLE_0 },
        { ENTR_FIRE_TEMPLE_BOSS_0, ENTR_FIRE_TEMPLE_0 },     { ENTR_WATER_TEMPLE_BOSS_0, ENTR_WATER_TEMPLE_0 },
        { ENTR_SPIRIT_TEMPLE_BOSS_0, ENTR_SPIRIT_TEMPLE_0 }, { ENTR_SHADOW_TEMPLE_BOSS_0, ENTR_SHADOW_TEMPLE_0 },
        { ENTR_GANONDORF_BOSS_0, ENTR_GANONS_TOWER_0 },
    };
    s32 i;

    if (play->gameOverCtx.state != GAMEOVER_DEATH_DELAY_MENU || sGameOverTimer > 1) {
        return false;
    }
    // GameOver_Update is skipped while the jingle plays, the timer keeps counting past zero in case it never ends
    if (Audio_GetActiveSeqId(SEQ_PLAYER_FANFARE) == NA_BGM_GAME_OVER && sGameOverTimer > -200) {
        sGameOverTimer--;
        return true;
    }

    sGameOverTimer = 0;
    play->gameOverCtx.state = GAMEOVER_DEATH_MENU;
    Rumble_Reset();
    if (gSaveContext.save.info.playerData.deaths < 999) {
        gSaveContext.save.info.playerData.deaths++;
    }
    Play_SaveSceneFlags(play);
    for (i = 0; i < ARRAY_COUNT(bossEntrances); i++) {
        if (gSaveContext.save.entranceIndex == bossEntrances[i][0]) {
            gSaveContext.save.entranceIndex = bossEntrances[i][1];
            break;
        }
    }
    Play_TriggerRespawn(play);
    gSaveContext.respawnFlag = -2;
    gSaveContext.nextTransitionType = TRANS_TYPE_FADE_BLACK;
    gSaveContext.save.info.playerData.health = 0x30;
    SEQCMD_RESET_AUDIO_HEAP(0, 10);
    gSaveContext.healthAccumulator = 0;
    gSaveContext.magicState = MAGIC_STATE_IDLE;
    gSaveContext.prevMagicState = MAGIC_STATE_IDLE;
    gSaveContext.magicCapacity = 0;
    gSaveContext.magicFillTarget = gSaveContext.save.info.playerData.magic;
    gSaveContext.save.info.playerData.magicLevel = 0;
    gSaveContext.save.info.playerData.magic = 0;
    return true;
}
