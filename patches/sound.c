#include "patches.h"
#include "sound.h"

#include "array_count.h"
#include "audio.h"
#include "audiothread_cmd.h"
#include "lifemeter.h"
#include "pause.h"
#include "play_state.h"
#include "player.h"
#include "save.h"
#include "seqcmd.h"
#include "sequence.h"
#include "sfx.h"
#include "z_lib.h"

// low health beep setting
RECOMP_PATCH void Health_UpdateBeatingHeart(PlayState* play) {
    InterfaceContext* interfaceCtx = &play->interfaceCtx;

    if (interfaceCtx->beatingHeartOscillatorDirection != 0) {
        interfaceCtx->beatingHeartOscillator--;
        if (interfaceCtx->beatingHeartOscillator <= 0) {
            interfaceCtx->beatingHeartOscillator = 0;
            interfaceCtx->beatingHeartOscillatorDirection = 0;
            if (recomp_get_low_health_beeps_enabled() && !Player_InCsMode(play) && !IS_PAUSED(&play->pauseCtx) &&
                Health_IsCritical() && !Play_InCsMode(play)) {
                Sfx_PlaySfxCentered(NA_SE_SY_HITPOINT_ALARM);
            }
        }
    } else {
        interfaceCtx->beatingHeartOscillator++;
        if (interfaceCtx->beatingHeartOscillator >= 10) {
            interfaceCtx->beatingHeartOscillator = 10;
            interfaceCtx->beatingHeartOscillatorDirection = 1;
        }
    }
}

static f32 sBgmVolume = -1.0f;

// Nature ambience like storm rain plays on the music player, and so does ocarina song playback. Neither is music to
// the player, so the music volume skips them.
static s32 IsMusic(u16 seqId) {
    static const u8 notMusic[] = {
        NA_BGM_NATURE_AMBIENCE, NA_BGM_OCA_LIGHT,    NA_BGM_OCA_BOLERO, NA_BGM_OCA_MINUET, NA_BGM_OCA_SERENADE,
        NA_BGM_OCA_REQUIEM,     NA_BGM_OCA_NOCTURNE, NA_BGM_OCA_SARIA,  NA_BGM_OCA_EPONA,  NA_BGM_OCA_ZELDA,
        NA_BGM_OCA_SUNS,        NA_BGM_OCA_TIME,     NA_BGM_OCA_STORM,
    };
    u32 i;

    for (i = 0; i < ARRAY_COUNT(notMusic); i++) {
        if ((seqId & 0xFF) == notMusic[i]) {
            return false;
        }
    }
    return true;
}

// The title music is a recording mixed in by src/game/title_music.cpp while the title's silent stand-in sequence is on
// the music player, at that player's volume, so it fades out on file load and follows the music volume. A dialog freezes
// the player, and the recording waits with it.
static void report_title_music(void) {
    SequencePlayer* player = &gAudioCtx.seqPlayers[SEQ_PLAYER_BGM_MAIN];
    s32 playing = player->enabled && player->seqId == NA_BGM_FILE_SELECT;
    s32 held = player->muted && (player->muteBehavior & MUTE_BEHAVIOR_STOP_SCRIPT);

    recomp_set_title_music(playing, playing ? player->fadeVolume * player->fadeVolumeScale : 0.0f, held);
}

// Called at the start of Audio_UpdateActiveSequences. Does that function's global volume update for the music
// players with the music volume setting applied, and clears fadeVolUpdate so it skips them. Moving the slider forces
// an update so playing music follows it right away.
void Tml_UpdateBgmVolume(void) {
    static const u8 players[] = { SEQ_PLAYER_BGM_MAIN, SEQ_PLAYER_FANFARE, SEQ_PLAYER_BGM_SUB };
    static s8 sWasMusic[ARRAY_COUNT(players)] = { -1, -1, -1 };
    f32 bgmVolume = recomp_get_bgm_volume();
    s32 changed = bgmVolume != sBgmVolume;
    u32 i;
    s32 j;

    sBgmVolume = bgmVolume;
    report_title_music();

    for (i = 0; i < ARRAY_COUNT(players); i++) {
        ActiveSequence* seq = &gActiveSeqs[players[i]];
        s32 music = IsMusic(seq->seqId);
        f32 volume;
        u8 fadeTimer;

        if (!seq->fadeVolUpdate && !changed && music == sWasMusic[i]) {
            continue;
        }

        volume = music ? bgmVolume : 1.0f;
        for (j = 0; j < VOL_SCALE_INDEX_MAX; j++) {
            volume *= seq->volScales[j] / 127.0f;
        }
        if (music != sWasMusic[i]) {
            // a sequence of the other kind started this frame at the last one's volume, set it now before the audio thread
            // plays any of it
            seq->volCur = seq->volTarget = volume;
            seq->volTimer = 0;
            AUDIOCMD_SEQPLAYER_FADE_VOLUME_SCALE(players[i], volume);
            sWasMusic[i] = music;
        } else {
            fadeTimer = seq->fadeVolUpdate ? seq->volFadeTimer : 0;
            SEQCMD_SET_SEQPLAYER_VOLUME(players[i], fadeTimer, (u8)(volume * 127.0f));
        }
        seq->fadeVolUpdate = false;
    }
}
