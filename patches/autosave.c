#include "patches.h"
#include "pause_menu.h"

#include "audio.h"
#include "controller.h"
#include "letterbox.h"
#include "play_state.h"
#include "regs.h"
#include "save.h"
#include "sram.h"

// Autosave does exactly what saving from the pause menu does, whenever the game could be paused and some progress
// changed since the last save, so an autosave puts Link in the same place a manual save at that moment would.

s32 recomp_get_autosave_enabled(void);
void recomp_show_autosave_notice(void);

void Play_SaveSceneFlags(PlayState* play);

// how long the save data has to stay unchanged, and the game pausable, before saving
#define FRAMES_UNCHANGED 10
#define FRAMES_SAFE 20
// min time between autosaves, game frames
#define FRAMES_BETWEEN_SAVES 200

typedef struct {
    s32 entranceIndex;
    Inventory inventory;
    s16 healthCapacity;
    s16 rupees;
    u8 isMagicAcquired;
    SavedSceneFlags sceneFlags[124];
    s32 gsFlags[6];
    u16 eventChkInf[14];
    u16 itemGetInf[4];
    u16 infTable[30];
    // the current scene's flags only reach the save when leaving the scene or saving
    u32 swch;
    u32 chest;
    u32 clear;
    u32 collect;
} SaveProgress;

static SaveProgress sSaved;
static SaveProgress sCurrent;
static s32 sFileNum = -1;
static s32 sFramesUnchanged = 0;
static s32 sFramesSafe = 0;
static s32 sFramesSinceSave = 0;

// plain loop, a memcpy call doesn't link here
__attribute__((no_builtin("memcpy"))) static void copy_bytes(void* dst, void* src, u32 size) {
    u8* d = dst;
    u8* s = src;

    while (size-- != 0) {
        *d++ = *s++;
    }
}

static void get_progress(PlayState* play, SaveProgress* p) {
    p->entranceIndex = gSaveContext.save.entranceIndex;
    copy_bytes(&p->inventory, &gSaveContext.save.info.inventory, sizeof(p->inventory));
    p->healthCapacity = gSaveContext.save.info.playerData.healthCapacity;
    p->rupees = gSaveContext.save.info.playerData.rupees;
    p->isMagicAcquired = gSaveContext.save.info.playerData.isMagicAcquired;
    copy_bytes(p->sceneFlags, gSaveContext.save.info.sceneFlags, sizeof(p->sceneFlags));
    copy_bytes(p->gsFlags, gSaveContext.save.info.gsFlags, sizeof(p->gsFlags));
    copy_bytes(p->eventChkInf, gSaveContext.save.info.eventChkInf, sizeof(p->eventChkInf));
    copy_bytes(p->itemGetInf, gSaveContext.save.info.itemGetInf, sizeof(p->itemGetInf));
    copy_bytes(p->infTable, gSaveContext.save.info.infTable, sizeof(p->infTable));
    p->swch = play->actorCtx.flags.swch;
    p->chest = play->actorCtx.flags.chest;
    p->clear = play->actorCtx.flags.clear;
    p->collect = play->actorCtx.flags.collect;
}

static s32 progress_differs(SaveProgress* a, SaveProgress* b) {
    u8* pa = (u8*)a;
    u8* pb = (u8*)b;
    u32 i;

    for (i = 0; i < sizeof(SaveProgress); i++) {
        if (pa[i] != pb[i]) {
            return true;
        }
    }
    return false;
}

// The pause check calls this every frame with whether the game could be paused right now
void Tml_AutosaveUpdate(PlayState* play, s32 canPause) {
    static SaveProgress prev;

    // different file loaded, start over from its saved state
    if (gSaveContext.fileNum != sFileNum) {
        sFileNum = gSaveContext.fileNum;
        get_progress(play, &sSaved);
        copy_bytes(&prev, &sSaved, sizeof(prev));
        sFramesUnchanged = 0;
        sFramesSafe = 0;
        sFramesSinceSave = 0;
        return;
    }

    sFramesSinceSave++;

    if (!recomp_get_autosave_enabled()) {
        return;
    }

    get_progress(play, &sCurrent);
    if (progress_differs(&sCurrent, &prev)) {
        copy_bytes(&prev, &sCurrent, sizeof(prev));
        sFramesUnchanged = 0;
    } else {
        sFramesUnchanged++;
    }

    if (canPause && (play->msgCtx.msgMode == MSGMODE_NONE) && (gSaveContext.save.info.playerData.health > 0)) {
        sFramesSafe++;
    } else {
        sFramesSafe = 0;
    }

    if ((sFramesUnchanged >= FRAMES_UNCHANGED) && (sFramesSafe >= FRAMES_SAFE) &&
        (sFramesSinceSave >= FRAMES_BETWEEN_SAVES) && progress_differs(&sCurrent, &sSaved)) {
        // same as the pause menu save
        Play_SaveSceneFlags(play);
        gSaveContext.save.info.playerData.savedSceneId = play->sceneId;
        Sram_WriteSave(&play->sramCtx);
        recomp_show_autosave_notice();

        copy_bytes(&sSaved, &sCurrent, sizeof(sSaved));
        sFramesSinceSave = 0;
    }
}
