#include "patches.h"
#include "frontend.h"
#include "game_hooks.h"
#include "pause_menu.h"

#include "actor.h"
#include "audio.h"
#include "camera.h"
#include "file_select_state.h"
#include "play_state.h"
#include "save.h"
#include "seqcmd.h"
#include "sequence.h"
#include "sram.h"
#include "title_setup_state.h"
#include "transition.h"
#include "z_lib.h"

// The front end is the title screen and file select in one. The game's title scene runs behind it with its own camera
// (TML's in patches/title_scene.c), and files are read and written there with the game's save code. Loading goes
// through the file select state, which picks the file as soon as it's up and draws nothing.

// from the file select header: main menu open, select mode, and the select mode that loads the game
#define FS_MENU_MODE_CONFIG 1
#define FS_MENU_MODE_SELECT 2
#define SM_LOAD_GAME 7

#define NO_FILE -1

static struct {
    // saves as the file select keeps them, only the save fields are used
    FileSelectState files;
    u8 sram[SRAM_SIZE];
    // the title scene's own save while the save code borrows gSaveContext
    SaveContext held;
    u32 words[FE_WORD_COUNT];
    s32 started;
    s32 loadFile;
    s16 camId;
    u32 frame;
} sFront;

// Called at the start of TitleSetup_SetupTitleScreen, replacing it. Same as the game's (debug save in the title
// scene) but without the scene cutscene so the camera is free.
s32 Tml_TitleSetup(TitleSetupState* this) {
    this->state.running = false;
    gSaveContext.gameMode = GAMEMODE_TITLE_SCREEN;
    gSaveContext.save.linkAge = LINK_AGE_CHILD;
    Sram_InitDebugSave();
    gSaveContext.save.cutsceneIndex = 0;
    gSaveContext.sceneLayer = 0;
    Game_TitleSetup();
    SET_NEXT_GAMESTATE(&this->state, Play_Init, PlayState);
    sFront.started = false;
    sFront.loadFile = NO_FILE;
    return 1;
}

__attribute__((no_builtin("memcpy"))) static void copy_bytes(void* dst, void* src, u32 size) {
    u8* d = dst;
    u8* s = src;
    u32 i;

    for (i = 0; i < size; i++) {
        d[i] = s[i];
    }
}

// save code works in gSaveContext, which the title scene is still using
static void hold_save(void) {
    copy_bytes(&sFront.held, &gSaveContext, sizeof(SaveContext));
}

static void release_save(void) {
    copy_bytes(&gSaveContext, &sFront.held, sizeof(SaveContext));
}

static void read_files(void) {
    hold_save();
    bzero(&sFront.files, sizeof(sFront.files));
    sFront.files.sramCtx.readBuff = sFront.sram;
    Sram_VerifyAndLoadAllSaves(&sFront.files, &sFront.files.sramCtx);
    release_save();
}

static u32 slot_byte(s32 slot, u32 offset) {
    return sFront.sram[gSramSlotOffsets[slot] + offset];
}

static u32 slot_half(s32 slot, u32 offset) {
    return (slot_byte(slot, offset) << 8) | slot_byte(slot, offset + 1);
}

static u32 pack_name(u8* name) {
    return (name[0] << 24) | (name[1] << 16) | (name[2] << 8) | name[3];
}

static void fill_files(void) {
    FileSelectState* fs = &sFront.files;
    u32 slot;

    for (slot = 0; slot < 3; slot++) {
        u32* w = &sFront.words[FE_WORD_SLOT_BASE + slot * FE_SLOT_WORDS];

        w[FE_SLOT_OCCUPIED] = slot_byte(slot, offsetof(SaveContext, save.info.playerData.newf[0])) == 'Z' &&
                              slot_byte(slot, offsetof(SaveContext, save.info.playerData.newf[5])) == 'Z';
        w[FE_SLOT_NAME0] = pack_name(&fs->fileNames[slot][0]);
        w[FE_SLOT_NAME1] = pack_name(&fs->fileNames[slot][4]);
        w[FE_SLOT_HEALTH_CAP] = fs->healthCapacities[slot];
        w[FE_SLOT_HEALTH] = slot_half(slot, offsetof(SaveContext, save.info.playerData.health));
        w[FE_SLOT_DEATHS] = fs->deaths[slot];
        w[FE_SLOT_RUPEES] = slot_half(slot, offsetof(SaveContext, save.info.playerData.rupees));
        w[FE_SLOT_SCENE] = Game_FileScene(slot_half(slot, offsetof(SaveContext, save.info.playerData.savedSceneId)));
    }
}

static void send_state(u32 ready, u32 loading) {
    sFront.words[FE_WORD_READY] = ready;
    sFront.words[FE_WORD_LOADING] = loading;
    recomp_update_frontend(sFront.words);
}

// title scene during the front end, and while it fades out to load a file
static s32 in_title(PlayState* play) {
    return play->sceneId == Game_TitleScene() &&
           (gSaveContext.gameMode == GAMEMODE_TITLE_SCREEN || gSaveContext.gameMode == GAMEMODE_FILE_SELECT);
}

// The title music is a recording (src/game/title_music.cpp). The file select sequence, which plays the fountain theme,
// is pointed at a silent sequence appended to the ROM, and the recording plays while it does (patches/sound.c).
static void use_title_music(void) {
    static bool sDone;
    u32 music[2];
    AudioTableEntry* entry = &gAudioCtx.sequenceTable->entries[NA_BGM_FILE_SELECT];

    if (sDone) {
        return;
    }
    sDone = true;
    recomp_get_title_music(music);
    if (music[1] == 0) {
        return;
    }
    entry->romAddr = music[0];
    entry->size = music[1];
}

static void start_title(PlayState* play) {
    sFront.camId = Play_CreateSubCamera(play);
    Play_ChangeCameraStatus(play, CAM_ID_MAIN, CAM_STAT_WAIT);
    Play_ChangeCameraStatus(play, sFront.camId, CAM_STAT_ACTIVE);
    sFront.frame = 0;

    Game_TitleStart(play);
    read_files();
    // file select music like always behind the front end, but the title recording
    use_title_music();
    Audio_PlaySequenceWithSeqPlayerIO(SEQ_PLAYER_BGM_MAIN, NA_BGM_FILE_SELECT, 0, 7, 1);
    sFront.started = true;
}

// UI requests, using the game's save code. Loading fades the scene out into the file select state.
static void carry_out_requests(PlayState* play) {
    static u32 sLastSeq;
    FileSelectState* fs = &sFront.files;
    u32 req[FE_REQ_WORDS];
    u32 i;

    recomp_get_frontend_request(req);
    if (req[0] == sLastSeq || sFront.loadFile != NO_FILE) {
        return;
    }
    // can't load a file until the scene finishes fading in
    if (req[1] == FE_REQ_LOAD &&
        (play->transitionTrigger != TRANS_TRIGGER_OFF || play->transitionMode != TRANS_MODE_OFF)) {
        return;
    }
    sLastSeq = req[0];

    switch (req[1]) {
        case FE_REQ_NEW:
            hold_save();
            fs->buttonIndex = req[2];
            for (i = 0; i < 4; i++) {
                fs->fileNames[req[2]][i] = req[4] >> (24 - i * 8);
                fs->fileNames[req[2]][i + 4] = req[5] >> (24 - i * 8);
            }
            gSaveContext.fileNum = req[2];
            Sram_InitSave(fs, &fs->sramCtx);
            release_save();
            break;
        case FE_REQ_LOAD:
            sFront.loadFile = req[2];
            gSaveContext.gameMode = GAMEMODE_FILE_SELECT;
            play->transitionTrigger = TRANS_TRIGGER_START;
            play->transitionType = TRANS_TYPE_FADE_BLACK;
            SEQCMD_STOP_SEQUENCE(SEQ_PLAYER_BGM_MAIN, 20);
            break;
        case FE_REQ_COPY:
            hold_save();
            fs->selectedFileIndex = req[2];
            fs->copyDestFileIndex = req[3];
            Sram_CopySave(fs, &fs->sramCtx);
            release_save();
            break;
        case FE_REQ_ERASE:
            hold_save();
            fs->selectedFileIndex = req[2];
            Sram_EraseSave(fs, &fs->sramCtx);
            release_save();
            break;
    }
}

// Start of Play_Update, after the menus ran. Nothing in the title scene gets the controller, the UI has it.
void Tml_TitleFrame(PlayState* play) {
    // The music held behind a dialog like the quit prompt goes on with the first frame the game runs again. Every
    // frame, since the game's pause check skips frames with a textbox up, and in a cutscene the music would stay held
    // while the cutscene went on without it.
    Tml_DialogSound();
    if (!in_title(play)) {
        return;
    }
    bzero(play->state.input, sizeof(play->state.input));
    if (!sFront.started) {
        start_title(play);
    }
    Game_TitleUpdate(play, sFront.camId, sFront.frame++);
    carry_out_requests(play);
    // camera eye for the light the UI draws over the scene, last frame's to match what's drawn
    recomp_set_title_view((f32*)&play->viewProjectionMtxF);
    fill_files();
    send_state(true, sFront.loadFile != NO_FILE);
}

// start of FileSelect_Main, the file select gets no input
void Tml_FileSelectBegin(FileSelectState* this) {
    bzero(this->state.input, sizeof(this->state.input));
}

// Before FileSelect_Main runs the current mode's update: once its menu is up, load the file the title picked with
// the game's own code next frame (FileSelect_LoadGame can't be called from here).
void Tml_FileSelectFrame(FileSelectState* this) {
    if (this->menuMode == FS_MENU_MODE_CONFIG && sFront.loadFile != NO_FILE) {
        this->buttonIndex = sFront.loadFile;
        this->menuMode = FS_MENU_MODE_SELECT;
        this->selectMode = SM_LOAD_GAME;
        sFront.loadFile = NO_FILE;
    }
    send_state(false, true);
}
